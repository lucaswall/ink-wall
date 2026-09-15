#pragma once
// The gate every panel refresh passes through. Pure logic, no hardware, no Arduino: the
// caller injects the clock, the uptime and the temperature, so `make test` covers every
// case in microseconds without consuming a real refresh.
//
// Why the limits are what they are: docs/epaper.md. Short version — the vendor requires at
// least 180 s between refreshes and at most 24 h on one image, and publishes no cycle-life
// figure at all, so the budget is finite and unknown.

#include <cstdint>

#include "refresh_ledger.h"

namespace inkwall {

// How long the panel has been holding one image. See RefreshGuard::hold_state.
enum class Hold {
  Fresh,      // inside the keepalive window; nothing owed
  Due,        // the firmware must repaint the held image itself, unprompted
  Critical,   // past the vendor's limit: the repaint did not happen — a liveness fault
};

enum class Verdict {
  Allow,
  TooSoon,          // inside the minimum interval, or unchanged content before the keepalive
  TooCold,
  TooHot,
  NoTemperature,    // the sensor did not answer — refuse rather than guess
  SettlingAfterBoot,
  BootLoopBrake,    // recent boots each refreshed early: this one waits out the long settle
  LockedOut,        // daily cap tripped; a human clears it
};

// Constants, not settings: no command, config file, server field or OTA parameter may widen
// one. Injectable only so `make test` can exercise a lockout in microseconds.
struct GuardLimits {
  // 300 s against a vendor minimum of 180 s. The operational cadence is hourly; this is the
  // wall, not the setting.
  int32_t min_interval_s = 300;
  // Insurance under an incomplete datasheet, not a defence against a demonstrated hazard —
  // see "How solid are these numbers" in docs/epaper.md. Four hours of slack under the
  // vendor's recommendation, so a stuck server can recover before the firmware acts alone.
  int32_t keepalive_s = 20 * 3600;
  // The vendor's recommended maximum. Crossing it means the repaint above did not happen: a
  // fault to report, never a threshold to act on for the first time.
  int32_t hard_limit_s = 24 * 3600;
  // Inside the panel's 0-50 C operating range with margin. The waveform is temperature
  // compensated; outside the range it is simply wrong. Applied to both readings in GuardInput.
  int16_t min_temp_c = 5;
  int16_t max_temp_c = 45;
  // The 300 s floor already caps a day at 288. This catches sustained nonsense, not bursts.
  uint16_t day_cap = 60;
  // Nothing refreshes in the first minute of a boot. A crash loop that reboots faster than
  // this can never reach the panel, whatever the clock says.
  int32_t boot_settle_s = 60;
  // The floor and the daily cap lean on the wall clock across reboots, and a clock racing ahead
  // on every boot of a crash loop would satisfy both. This does not: a refresh inside the first
  // half hour of uptime is early, and after a streak of them a boot waits out the half hour
  // before refreshing. A loop cannot survive that long; a healthy frame loses half an hour once.
  int32_t loop_settle_s = 30 * 60;
  uint8_t loop_streak = 6;
  // How far a trusted stamp may sit ahead of the clock before it is disbelieved. NTP correcting
  // a drifted RTC moves minutes; a stamp hours ahead was written by a wrong clock.
  int32_t clock_skew_s = 3600;
};

struct GuardInput {
  int64_t now_unix;        // wall clock; < kEpochSane means the clock is not yet trusted
  int64_t uptime_s;        // monotonic since boot
  // The panel sits between the two: the sensor inside the frame reads warm, the room estimate
  // cool. Refusing when either is out of range is never less cautious than gating on one.
  int16_t temp_c;          // the sensor inside the frame, uncorrected
  int16_t room_temp_c;     // the same reading corrected to the room (climate.h)
  bool temp_valid;
  bool content_changed;    // false = the panel already shows this; only the keepalive repaints
};

class RefreshGuard {
 public:
  RefreshGuard(RefreshLedger &ledger, GuardLimits limits = {})
      : ledger_(ledger), limits_(limits) {}

  // Whether a refresh may happen now, and if not, why. Pure — call it as often as you like.
  Verdict evaluate(const GuardInput &in) const {
    if (ledger_.locked_out) return Verdict::LockedOut;
    if (in.uptime_s < limits_.boot_settle_s) return Verdict::SettlingAfterBoot;
    if (ledger_.early_refreshes >= limits_.loop_streak && in.uptime_s < limits_.loop_settle_s) {
      return Verdict::BootLoopBrake;
    }
    if (!in.temp_valid) return Verdict::NoTemperature;
    if (in.temp_c < limits_.min_temp_c || in.room_temp_c < limits_.min_temp_c) return Verdict::TooCold;
    if (in.temp_c > limits_.max_temp_c || in.room_temp_c > limits_.max_temp_c) return Verdict::TooHot;
    if (ledger_.odometer == 0) return Verdict::Allow;

    // This boot's own refresh is timed by uptime alone, so no wall-clock jump can shorten it.
    if (refreshed_this_boot_ && in.uptime_s - last_uptime_s_ < limits_.min_interval_s) {
      return Verdict::TooSoon;
    }
    // Negative when the clock went backwards, which reads as too soon: the ledger is the
    // authority and it only moves forward.
    const int64_t since = since_last(in);
    if (since < limits_.min_interval_s) return Verdict::TooSoon;
    if (!in.content_changed && since < limits_.keepalive_s) return Verdict::TooSoon;
    return Verdict::Allow;
  }

  // Call once the refresh is committed to, before the refresh command is sent.
  void record(const GuardInput &in) {
    refreshed_this_boot_ = true;
    last_uptime_s_ = in.uptime_s;
    ledger_.record(in.now_unix, limits_.day_cap, in.uptime_s < limits_.loop_settle_s);
  }

  // `Due` is an instruction, not permission: the main loop repaints what the panel holds,
  // unprompted, because everything that could supply a new picture is allowed to be dead.
  // `Critical` means that did not happen — raise a fault and leave the picture up.
  Hold hold_state(const GuardInput &in) const {
    if (ledger_.odometer == 0) return Hold::Fresh;
    const int64_t held = since_last(in);
    if (held >= limits_.hard_limit_s) return Hold::Critical;
    if (held >= limits_.keepalive_s) return Hold::Due;
    return Hold::Fresh;
  }

  const GuardLimits &limits() const { return limits_; }

  // Seconds until the refusals that time alone clears — the settle window, the loop brake, the
  // floor — have cleared. 0 when time is not what stands in the way. For showing when a waiting
  // picture may paint, never for deciding: evaluate() decides.
  int64_t wait_s(const GuardInput &in) const {
    int64_t w = 0;
    const auto at_least = [&w](int64_t s) { if (s > w) w = s; };
    at_least(limits_.boot_settle_s - in.uptime_s);
    if (ledger_.early_refreshes >= limits_.loop_streak) at_least(limits_.loop_settle_s - in.uptime_s);
    if (ledger_.odometer > 0) {
      if (refreshed_this_boot_) at_least(limits_.min_interval_s - (in.uptime_s - last_uptime_s_));
      at_least(limits_.min_interval_s - since_last(in));
    }
    return w;
  }

  // Seconds since the last refresh. Exact when a trusted clock stamped it and still reads
  // trusted; otherwise uptime, which is a lower bound — the refresh happened during this boot
  // or before it. Every error in the fallback is towards "too soon", never towards "overdue".
  // A stamp far ahead of the clock gets the fallback too: waiting for real time to reach it
  // could hold off the keepalive for days.
  int64_t since_last(const GuardInput &in) const {
    if (in.now_unix >= kEpochSane && ledger_.last_refresh_trusted &&
        ledger_.last_refresh_unix - in.now_unix <= limits_.clock_skew_s) {
      return in.now_unix - ledger_.last_refresh_unix;
    }
    return refreshed_this_boot_ ? in.uptime_s - last_uptime_s_ : in.uptime_s;
  }

 private:
  RefreshLedger &ledger_;
  GuardLimits limits_;
  bool refreshed_this_boot_ = false;
  int64_t last_uptime_s_ = 0;
};

// How long to leave a panel that failed to finish, after `failures` in a row: the floor,
// doubling, capped at six hours. Never an immediate retry.
inline int64_t busy_backoff_s(uint8_t failures) {
  constexpr int64_t kCeiling = 6 * 3600;
  if (failures == 0) return 0;
  const int64_t s = int64_t{GuardLimits{}.min_interval_s} << (failures < 16 ? failures - 1 : 15);
  return s < kCeiling ? s : kCeiling;
}

inline const char *verdict_name(Verdict v) {
  switch (v) {
    case Verdict::Allow:             return "allow";
    case Verdict::TooSoon:           return "too soon";
    case Verdict::TooCold:           return "too cold";
    case Verdict::TooHot:            return "too hot";
    case Verdict::NoTemperature:     return "no temperature";
    case Verdict::SettlingAfterBoot: return "settling after boot";
    case Verdict::BootLoopBrake:     return "boot loop brake";
    case Verdict::LockedOut:         return "locked out";
  }
  return "?";
}

inline const char *hold_name(Hold h) {
  switch (h) {
    case Hold::Fresh:    return "fresh";
    case Hold::Due:      return "due";
    case Hold::Critical: return "CRITICAL";
  }
  return "?";
}

}  // namespace inkwall
