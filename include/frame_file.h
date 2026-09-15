#pragma once
// A frame file as the server pushes it (docs/protocol.md): a 16-byte header, then the packed framebuffer. It is
// checked before it can reach the panel, because a truncated or misaligned buffer is still
// 192,000 bytes of valid-looking nibbles, and painting it costs a refresh.
//
//   offset 0  "IWF1"   4  width LE   6  height LE   8  crc32 of payload LE   12  reserved, zero

#include <cstddef>
#include <cstdint>
#include <cstring>

#include "crc.h"

namespace inkwall {

constexpr size_t kFrameHeaderBytes = 16;

enum class FrameCheck { Ok, WrongSize, BadMagic, WrongGeometry, BadReserved, BadCrc };

struct FrameView {
  FrameCheck check;
  const uint8_t *packed;  // the payload, when check is Ok
  uint32_t crc;           // of the payload, when check is Ok
};

inline uint32_t read_le32(const uint8_t *p) {
  return static_cast<uint32_t>(p[0]) | static_cast<uint32_t>(p[1]) << 8 |
         static_cast<uint32_t>(p[2]) << 16 | static_cast<uint32_t>(p[3]) << 24;
}

inline FrameView check_frame(const uint8_t *data, size_t len, uint16_t width, uint16_t height) {
  const size_t packed = static_cast<size_t>(width) * height / 2;
  if (data == nullptr || len != kFrameHeaderBytes + packed) return {FrameCheck::WrongSize, nullptr, 0};
  if (memcmp(data, "IWF1", 4) != 0) return {FrameCheck::BadMagic, nullptr, 0};
  const uint16_t w = static_cast<uint16_t>(data[4] | data[5] << 8);
  const uint16_t h = static_cast<uint16_t>(data[6] | data[7] << 8);
  if (w != width || h != height) return {FrameCheck::WrongGeometry, nullptr, 0};
  if (read_le32(data + 12) != 0) return {FrameCheck::BadReserved, nullptr, 0};
  const uint32_t crc = crc32(data + kFrameHeaderBytes, packed);
  if (crc != read_le32(data + 8)) return {FrameCheck::BadCrc, nullptr, 0};
  return {FrameCheck::Ok, data + kFrameHeaderBytes, crc};
}

inline const char *frame_check_name(FrameCheck c) {
  switch (c) {
    case FrameCheck::Ok:            return "ok";
    case FrameCheck::WrongSize:     return "wrong size";
    case FrameCheck::BadMagic:      return "not an IWF1 frame";
    case FrameCheck::WrongGeometry: return "frame is for another panel size";
    case FrameCheck::BadReserved:   return "reserved header field not zero";
    case FrameCheck::BadCrc:        return "payload CRC mismatch";
  }
  return "?";
}

}  // namespace inkwall
