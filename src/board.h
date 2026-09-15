#pragma once
// The I2C side of the board that painting depends on: the rail the panel runs from, and the
// temperature the guardian gates on.

#include <cstdint>

namespace inkwall::board {

// False: no known panel supply, and nothing may paint.
bool begin();

bool read_temperature(int16_t &celsius);

// PCF85063, UTC. read_clock is false when the chip lost power since it was last set, or holds
// nothing sane: that time is not one to trust.
bool read_clock(int64_t &unix_s);
bool write_clock(int64_t unix_s);

}  // namespace inkwall::board
