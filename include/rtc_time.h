#pragma once
// The PCF85063 real-time clock's time registers (0x04-0x0A) to and from unix seconds, UTC.
// The chip runs from the board's own supply, so it keeps time across reboots and reflashes and
// gives the guard a trusted clock from power-on instead of from the first NTP answer.
//
// Refused rather than trusted: a clock whose oscillator stopped (the chip lost power), digits
// that are not BCD, impossible fields, and anything before kEpochSane.

#include <cstdint>

#include "refresh_ledger.h"

namespace inkwall {

// seconds (bit 7: oscillator stopped), minutes, hours (24 h), day, weekday (0 = Sunday),
// month, year since 2000
struct RtcRegisters {
  uint8_t b[7];
};

constexpr uint8_t kRtcOscillatorStopped = 0x80;

inline uint8_t to_bcd(uint8_t v) { return static_cast<uint8_t>((v / 10) << 4 | (v % 10)); }

inline bool from_bcd(uint8_t bcd, uint8_t &v) {
  if ((bcd >> 4) > 9 || (bcd & 0x0F) > 9) return false;
  v = static_cast<uint8_t>((bcd >> 4) * 10 + (bcd & 0x0F));
  return true;
}

namespace rtc_detail {

// Howard Hinnant's days-from-civil and its inverse, proleptic Gregorian.
inline int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

inline void civil_from_days(int64_t z, int64_t &y, unsigned &m, unsigned &d) {
  z += 719468;
  const int64_t era = (z >= 0 ? z : z - 146096) / 146097;
  const unsigned doe = static_cast<unsigned>(z - era * 146097);
  const unsigned yoe = (doe - doe / 1460 + doe / 36524 - doe / 146096) / 365;
  const unsigned doy = doe - (365 * yoe + yoe / 4 - yoe / 100);
  const unsigned mp = (5 * doy + 2) / 153;
  d = doy - (153 * mp + 2) / 5 + 1;
  m = mp < 10 ? mp + 3 : mp - 9;
  y = static_cast<int64_t>(yoe) + era * 400 + (m <= 2);
}

inline unsigned days_in_month(int64_t y, unsigned m) {
  static constexpr unsigned kDays[12] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  const bool leap = (y % 4 == 0 && y % 100 != 0) || y % 400 == 0;
  return m == 2 && leap ? 29 : kDays[m - 1];
}

}  // namespace rtc_detail

// Valid for 2000-2099, the chip's range; the oscillator-stop flag is written clear.
inline RtcRegisters encode_rtc(int64_t unix_s) {
  const int64_t days = unix_s >= 0 ? unix_s / 86400 : (unix_s - 86399) / 86400;
  const int64_t secs = unix_s - days * 86400;
  int64_t y;
  unsigned m, d;
  rtc_detail::civil_from_days(days, y, m, d);
  const unsigned weekday = static_cast<unsigned>(((days % 7) + 11) % 7);  // 1970-01-01 was a Thursday
  RtcRegisters r{};
  r.b[0] = to_bcd(static_cast<uint8_t>(secs % 60));
  r.b[1] = to_bcd(static_cast<uint8_t>(secs / 60 % 60));
  r.b[2] = to_bcd(static_cast<uint8_t>(secs / 3600));
  r.b[3] = to_bcd(static_cast<uint8_t>(d));
  r.b[4] = static_cast<uint8_t>(weekday);
  r.b[5] = to_bcd(static_cast<uint8_t>(m));
  r.b[6] = to_bcd(static_cast<uint8_t>(y - 2000));
  return r;
}

inline bool decode_rtc(const RtcRegisters &r, int64_t &unix_s) {
  if (r.b[0] & kRtcOscillatorStopped) return false;
  uint8_t s, mi, h, d, mo, y;
  if (!from_bcd(r.b[0], s) || !from_bcd(r.b[1], mi) || !from_bcd(r.b[2], h) || !from_bcd(r.b[3], d) ||
      !from_bcd(r.b[5], mo) || !from_bcd(r.b[6], y)) {
    return false;
  }
  const int64_t year = 2000 + y;
  if (s > 59 || mi > 59 || h > 23 || mo < 1 || mo > 12 || d < 1 || d > rtc_detail::days_in_month(year, mo)) {
    return false;
  }
  const int64_t t = rtc_detail::days_from_civil(year, mo, d) * 86400 + h * 3600 + mi * 60 + s;
  if (t < kEpochSane) return false;
  unix_s = t;
  return true;
}

}  // namespace inkwall
