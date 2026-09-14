#pragma once
// The I2C side of the board that painting depends on: the rail the panel runs from, and the
// temperature the guardian gates on.

#include <cstdint>

namespace inkwall::board {

// False: no known panel supply, and nothing may paint.
bool begin();

bool read_temperature(int16_t &celsius);

}  // namespace inkwall::board
