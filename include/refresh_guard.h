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

enum class Verdict {
  Allow,
  TooSoon,          // inside the minimum interval
  TooCold,
  TooHot,
  NoTemperature,    // the sensor did not answer — refuse rather than guess
  SettlingAfterBoot,
  UntrustedClockUsed,  // one refresh per boot already spent while the clock is unset
  LockedOut,        // daily cap tripped; a human clears it
};

struct GuardLimits {
  // 300 s against a vendor minimum of 180 s. The operational cadence is hourly; this is the
  // wall, not the setting.
  int32_t min_interval_s = 300;
  // 20 h against a vendor maximum of 24 h, leaving four hours of slack for a server outage
  // before the panel is at risk.
  int32_t keepalive_s = 20 * 3600;
  // Inside the panel's 0-50 C operating range with margin. The waveform is temperature
  // compensated; outside the range it is simply wrong.
  int16_t min_temp_c = 5;
  int16_t max_temp_c = 45;
  // The 300 s floor already caps a day at 288. This catches sustained nonsense, not bursts.
  uint16_t day_cap = 60;
  // Nothing refreshes in the first minute of a boot. A crash loop that reboots faster than
  // this can never reach the panel, whatever the clock says.
  int32_t boot_settle_s = 60;
};

struct GuardInput {
  int64_t now_unix;        // wall clock; < kEpochSane means the clock is not yet trusted
  int64_t uptime_s;        // monotonic since boot
  int16_t temp_c;
  bool temp_valid;
  bool content_changed;    // false = nothing new; only the keepalive can justify a repaint
};

class RefreshGuard {
 public:
  RefreshGuard(RefreshLedger &ledger, GuardLimits limits = {})
      : ledger_(ledger), limits_(limits) {}

  // Whether a refresh may happen now, and if not, why. Pure — call it as often as you like.
  Verdict evaluate(const GuardInput &in) const {
    if (ledger_.locked_out) return Verdict::LockedOut;
    if (in.uptime_s < limits_.boot_settle_s) return Verdict::SettlingAfterBoot;
    if (!in.temp_valid) return Verdict::NoTemperature;
    if (in.temp_c < limits_.min_temp_c) return Verdict::TooCold;
    if (in.temp_c > limits_.max_temp_c) return Verdict::TooHot;

    // An unset clock cannot be compared against a stored timestamp, so the interval rule is
    // unenforceable and every other guarantee here rests on it. Allow exactly one refresh
    // per boot in that state: enough for the frame to come up showing something after a
    // power cut, not enough for a reboot loop to cycle the panel.
    if (in.now_unix < kEpochSane) {
      return refreshed_this_boot_ ? Verdict::UntrustedClockUsed : Verdict::Allow;
    }

    if (ledger_.last_refresh_unix != 0) {
      const int64_t since = in.now_unix - ledger_.last_refresh_unix;
      // A clock that jumped backwards (NTP correction, a bad RTC read) makes `since`
      // negative. Treat that as "too soon" rather than as a very old refresh: the ledger is
      // the authority and it only moves forward.
      if (since < limits_.min_interval_s) return Verdict::TooSoon;
      if (!in.content_changed && since < limits_.keepalive_s) return Verdict::TooSoon;
    }

    return Verdict::Allow;
  }

  // Call after the panel has actually finished repainting, before reporting success.
  void record(const GuardInput &in) {
    refreshed_this_boot_ = true;
    ledger_.record(in.now_unix, limits_.day_cap);
  }

  // The keepalive is a deadline, not a preference: past it the panel is holding one image
  // longer than the vendor allows. The caller uses this to decide when to repaint unchanged
  // content, and to escalate if the guard is refusing while the deadline passes.
  bool keepalive_due(const GuardInput &in) const {
    if (in.now_unix < kEpochSane || ledger_.last_refresh_unix == 0) return false;
    return in.now_unix - ledger_.last_refresh_unix >= limits_.keepalive_s;
  }

  const GuardLimits &limits() const { return limits_; }

 private:
  RefreshLedger &ledger_;
  GuardLimits limits_;
  bool refreshed_this_boot_ = false;
};

}  // namespace inkwall
