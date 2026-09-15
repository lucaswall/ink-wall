#pragma once
// A frame the server pushes (docs/protocol.md): `PUT /frame` with a bearer token and the IWF1
// file as the body. Checked here before the picture can change, because a wrong body is still
// bytes the panel would paint. Acceptance is an offer to the guard, never a refresh.

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "frame_file.h"

namespace inkwall {

enum class PushResult { Accepted, Unauthorized, TooLarge, BadFrame };

struct PushCheck {
  PushResult result;
  FrameCheck check;  // for BadFrame
  uint32_t crc;      // for Accepted
};

// Compares every byte whatever the first difference, so the time taken says nothing about how
// much of a guess was right. An empty expected token matches nothing.
inline bool token_matches(const char *authorization, const char *token) {
  static constexpr char kScheme[] = "Bearer ";
  if (authorization == nullptr || token == nullptr || token[0] == '\0') return false;
  if (strncmp(authorization, kScheme, sizeof kScheme - 1) != 0) return false;
  const char *got = authorization + sizeof kScheme - 1;
  const size_t n = strlen(token);
  if (strlen(got) != n) return false;
  unsigned char diff = 0;
  for (size_t i = 0; i < n; i++) diff |= static_cast<unsigned char>(got[i] ^ token[i]);
  return diff == 0;
}

// `overflowed` is set when the body ran past the buffer: its size alone rules it out, and the
// bytes that did fit are not a frame.
inline PushCheck check_push(const char *authorization, const char *token, const uint8_t *body,
                            size_t len, bool overflowed, uint16_t width, uint16_t height) {
  if (!token_matches(authorization, token)) return {PushResult::Unauthorized, FrameCheck::Ok, 0};
  if (overflowed) return {PushResult::TooLarge, FrameCheck::WrongSize, 0};
  const FrameView v = check_frame(body, len, width, height);
  if (v.check != FrameCheck::Ok) return {PushResult::BadFrame, v.check, 0};
  return {PushResult::Accepted, FrameCheck::Ok, v.crc};
}

inline const char *push_result_name(PushResult r) {
  switch (r) {
    case PushResult::Accepted:     return "accepted";
    case PushResult::Unauthorized: return "unauthorized";
    case PushResult::TooLarge:     return "too large";
    case PushResult::BadFrame:     return "bad frame";
  }
  return "?";
}

}  // namespace inkwall
