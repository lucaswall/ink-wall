#pragma once
// When the frame asks the server for a picture. An unchanged image costs a 304, so the interval
// is about how soon a new picture shows, not about load. A server that is down is retried with a
// doubling delay that never exceeds the normal interval, so it is not hammered and not waited on.
//
// Pulling decides nothing about refreshing: a new picture is only an offer the guardian weighs.

#include <cstdint>

namespace inkwall {

class PullSchedule {
 public:
  bool due(int64_t uptime_s) const { return uptime_s >= next_s_; }

  void success(int64_t uptime_s) {
    failures_ = 0;
    next_s_ = uptime_s + kIntervalS;
  }

  void failure(int64_t uptime_s) {
    if (failures_ < 255) failures_++;
    const int shift = failures_ - 1 < 10 ? failures_ - 1 : 10;
    const int64_t wait = kRetryBaseS << shift;
    next_s_ = uptime_s + (wait < kIntervalS ? wait : kIntervalS);
  }

  void request_now(int64_t uptime_s) { next_s_ = uptime_s; }

  uint8_t failures() const { return failures_; }
  int64_t next_s() const { return next_s_; }
  int64_t interval_s() const { return kIntervalS; }
  int64_t retry_base_s() const { return kRetryBaseS; }

 private:
  // The server renders at most hourly; a quarter of that bounds how stale the frame's view is.
  static constexpr int64_t kIntervalS = 15 * 60;
  static constexpr int64_t kRetryBaseS = 60;

  int64_t next_s_ = 0;
  uint8_t failures_ = 0;
};

}  // namespace inkwall
