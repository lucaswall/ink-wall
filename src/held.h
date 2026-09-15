#pragma once
// The last painted frame, kept in its own flash partition so the keepalive can repaint with no
// network involved (docs/epaper.md). Stored as the IWF1 file the server sent, so it carries its own
// CRC and a torn or stale write is caught on load. Flash, not the TF card: the card is removable.

#include <cstddef>
#include <cstdint>

namespace inkwall::held {

// True when the partition holds a valid frame; file receives it (header + packed frame).
bool load(uint8_t *file, size_t len);

// Erase, write, and read back to verify. False leaves no claim that the frame is held.
bool save(const uint8_t *file, size_t len);

}  // namespace inkwall::held
