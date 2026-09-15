#pragma once
// The I2C side of the board: the rail the panel runs from, the sensor the guardian gates on and
// the room readings come from, and the real-time clock.

#include <cstdint>

namespace inkwall::board {

// False: no known panel supply, and nothing may paint.
bool begin();

// The SHTC3 as it reads, inside the frame: not the room's temperature (see climate.h).
bool read_climate(float &celsius, float &humidity);

// PCF85063, UTC. read_clock is false when the chip lost power since it was last set, or holds
// nothing sane: that time is not one to trust.
bool read_clock(int64_t &unix_s);
bool write_clock(int64_t unix_s);

}  // namespace inkwall::board
