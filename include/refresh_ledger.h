#pragma once
// The panel's service record. Persisted in NVS; the only copy that exists.
//
// THE RULE: every counter here moves forward or not at all. Nothing in this repository may
// decrement one, reset one, or write a smaller value over a larger one. A ledger that can
// go backwards is a rate limiter that can be defeated by a reboot, and a refresh budget
// that can be spent twice. See "Two things that are not free to change" in CLAUDE.md.
//
// Erasing flash destroys this. There is no second copy and it cannot be reconstructed —
// which is why there is no `make erase` target.

#include <cstdint>

namespace inkwall {

// Wall-clock times before this are not real: the RTC is unset, NTP has not answered, or the
// value came back from a corrupt read. 2026-01-01T00:00:00Z.
constexpr int64_t kEpochSane = 1767225600;

struct RefreshLedger {
  uint32_t odometer = 0;            // total refreshes over the panel's life, monotonic
  int64_t last_refresh_unix = 0;    // 0 = never refreshed; only ever set to a trusted clock
  // Whether last_refresh_unix describes the most recent refresh. A refresh made without a
  // trusted clock leaves the stamp behind, and an old stamp overstates how long the panel
  // has been idle.
  bool last_refresh_trusted = false;
  int64_t day_window_start = 0;     // start of the current 24 h counting window
  uint16_t day_count = 0;           // refreshes inside that window
  bool locked_out = false;          // tripped by the daily cap; only a human clears it
  // Refreshes in a row made soon after a boot. A streak, not a counter: a refresh made after a
  // long uptime ends it, which is the evidence that the firmware is not looping.
  uint8_t early_refreshes = 0;

  // Written before the refresh command is sent: a crash mid-refresh must lose the image,
  // never the count.
  //
  // An untrusted clock (see kEpochSane) advances the odometer and disowns the stamp, and
  // nothing else: a window keyed on a wrong time is worse than no window.
  void record(int64_t now_unix, uint16_t day_cap, bool early) {
    odometer++;
    if (!early) {
      early_refreshes = 0;
    } else if (early_refreshes < UINT8_MAX) {
      early_refreshes++;
    }

    if (now_unix < kEpochSane) {
      last_refresh_trusted = false;
      return;
    }

    // A window that starts after now was opened by a wrong clock. Left alone it would never
    // roll, and the count would climb into a lockout for a frame refreshing normally.
    if (day_window_start == 0 || now_unix < day_window_start ||
        now_unix - day_window_start >= 86400) {
      day_window_start = now_unix;
      day_count = 0;
    }
    day_count++;
    if (day_count >= day_cap) locked_out = true;

    // Kept even when a wrong clock left it in the future; the guard stops trusting a stamp that
    // far ahead instead of anything here moving backwards.
    if (now_unix > last_refresh_unix) last_refresh_unix = now_unix;
    last_refresh_trusted = true;
  }
};

}  // namespace inkwall
