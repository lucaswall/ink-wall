#pragma once
// Checksums, bitwise rather than table-driven: 192 KB once a paint is not worth 1 KB of table.

#include <cstddef>
#include <cstdint>

namespace inkwall {

// CRC-32/ISO-HDLC, the zlib CRC — what docs/protocol.md specifies for the frame header, and
// what identifies the picture on the glass.
inline uint32_t crc32(const uint8_t *data, size_t n) {
  uint32_t crc = 0xFFFFFFFF;
  for (size_t i = 0; i < n; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) crc = (crc >> 1) ^ (0xEDB88320 & (0u - (crc & 1)));
  }
  return ~crc;
}

// Sensirion's CRC-8 (poly 0x31, init 0xFF), guarding each word the SHTC3 returns.
inline uint8_t crc8_sensirion(const uint8_t *data, size_t n) {
  uint8_t crc = 0xFF;
  for (size_t i = 0; i < n; i++) {
    crc ^= data[i];
    for (int b = 0; b < 8; b++) crc = (crc & 0x80) ? (crc << 1) ^ 0x31 : (crc << 1);
  }
  return crc;
}

}  // namespace inkwall
