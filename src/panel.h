#pragma once
// The Spectra 6 controller. Whether a refresh may happen is RefreshGuard's question and nothing
// here asks it: the caller must, every time.

#include <cstdint>

namespace inkwall::panel {

// Resets the controller into deep sleep, whatever the previous firmware left it in.
void begin();

// Loads a kFrameBytes framebuffer; the glass is unchanged. False: BUSY watchdog, call sleep().
bool load(const uint8_t *frame);

// The only call that changes the glass. Always returns with the controller asleep.
bool refresh();

void sleep();

}  // namespace inkwall::panel
