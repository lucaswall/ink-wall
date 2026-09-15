#pragma once
// GET /frame/current (docs/protocol.md): one bounded request, and the body checked before the
// caller keeps it. A new picture is only an offer: whether it reaches the glass is the guard's call.

#include <cstddef>
#include <cstdint>

#include "frame_file.h"

namespace inkwall::fetch {

enum class Result { NewFrame, NotModified, NetworkError, HttpError, BadFrame };

struct Outcome {
  Result result;
  int http_status;   // negative for a transport error
  FrameCheck check;  // for BadFrame
  uint32_t crc;      // for NewFrame
};

// buffer receives the whole file (header + packed frame) and must be buffer_len long. etag holds
// the ETag of the picture already held ("" for none); it is replaced on NewFrame.
Outcome pull(const char *url, uint8_t *buffer, size_t buffer_len, char *etag, size_t etag_len);

const char *result_name(Result r);

}  // namespace inkwall::fetch
