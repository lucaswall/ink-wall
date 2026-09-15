#pragma once
// The status document the frame's web page polls, built by hand into a fixed buffer: no JSON
// library, no heap. Strings are escaped here, at the emitter, whatever their source.

#include <cstdarg>
#include <cstddef>
#include <cstdint>
#include <cstdio>

namespace inkwall {

struct DeviceStatus {
  const char *build = nullptr;
  const char *ip = nullptr;
  int32_t rssi = 0;
  bool wifi = false;
  bool clock_trusted = false;
  int64_t now_unix = 0;
  int64_t uptime_s = 0;
  uint32_t heap = 0;
  uint32_t psram_free = 0;
  const char *reset = nullptr;
  const char *verdict = nullptr;  // the guard's last verdict
  const char *hold = nullptr;
  int64_t since_last_s = 0;
  int16_t temp_c = 0;
  bool temp_valid = false;
  uint32_t odometer = 0;
  uint16_t day_count = 0;
  bool locked = false;
  uint32_t card_crc = 0;   // the frame this image would paint
  uint32_t shown_crc = 0;  // the frame last painted
  bool painting_enabled = false;
  int64_t retry_in_s = 0;  // backoff after a failed paint; 0 when none
  uint32_t errors = 0;     // lines in the error ring
  const char *source = nullptr;     // where the loaded picture came from: card, held, server
  const char *last_pull = nullptr;  // the last pull's result, null before the first
  uint8_t pull_failures = 0;
  uint32_t held_crc = 0;            // the frame in the held partition, 0 when none
};

namespace status_json_detail {

class Writer {
 public:
  Writer(char *out, size_t cap) : out_(out), cap_(cap) {}

  __attribute__((format(printf, 2, 3)))
  void raw(const char *fmt, ...) {
    if (!ok_) return;
    va_list ap;
    va_start(ap, fmt);
    const int n = vsnprintf(out_ + len_, cap_ - len_, fmt, ap);
    va_end(ap);
    if (n < 0 || static_cast<size_t>(n) >= cap_ - len_) {
      ok_ = false;
      return;
    }
    len_ += static_cast<size_t>(n);
  }

  void str(const char *key, const char *value) {
    raw("%s\"%s\":", sep(), key);
    if (value == nullptr) {
      raw("null");
      return;
    }
    raw("\"");
    for (const char *c = value; *c != '\0'; c++) {
      const unsigned char u = static_cast<unsigned char>(*c);
      if (u == '"' || u == '\\') {
        raw("\\%c", u);
      } else if (u < 0x20) {
        raw("\\u%04x", u);
      } else {
        raw("%c", u);
      }
    }
    raw("\"");
  }

  void num(const char *key, long long value) { raw("%s\"%s\":%lld", sep(), key, value); }
  void boolean(const char *key, bool value) { raw("%s\"%s\":%s", sep(), key, value ? "true" : "false"); }
  void hex(const char *key, uint32_t value) { raw("%s\"%s\":\"%08x\"", sep(), key, static_cast<unsigned>(value)); }
  void null(const char *key) { raw("%s\"%s\":null", sep(), key); }

  size_t finish() {
    raw("}");
    if (ok_) return len_;
    if (cap_ > 0) out_[0] = '\0';
    return 0;
  }

 private:
  const char *sep() {
    const char *s = first_ ? "{" : ",";
    first_ = false;
    return s;
  }

  char *out_;
  size_t cap_;
  size_t len_ = 0;
  bool ok_ = true;
  bool first_ = true;
};

}  // namespace status_json_detail

// Writes the document into out and returns its length, or 0 with out emptied when it does not
// fit: a document cut short parses as garbage in the page, and none at all reads as an error.
inline size_t write_status_json(const DeviceStatus &s, char *out, size_t cap) {
  if (cap == 0) return 0;
  status_json_detail::Writer w(out, cap);
  w.str("build", s.build);
  w.str("ip", s.ip);
  w.num("rssi", s.rssi);
  w.boolean("wifi", s.wifi);
  w.boolean("clock_trusted", s.clock_trusted);
  w.num("now_unix", s.now_unix);
  w.num("uptime_s", s.uptime_s);
  w.num("heap", s.heap);
  w.num("psram_free", s.psram_free);
  w.str("reset", s.reset);
  w.str("verdict", s.verdict);
  w.str("hold", s.hold);
  w.num("since_last_s", s.since_last_s);
  if (s.temp_valid) {
    w.num("temp_c", s.temp_c);
  } else {
    w.null("temp_c");
  }
  w.num("odometer", s.odometer);
  w.num("day_count", s.day_count);
  w.boolean("locked", s.locked);
  w.hex("card_crc", s.card_crc);
  w.hex("shown_crc", s.shown_crc);
  w.boolean("painting_enabled", s.painting_enabled);
  w.num("retry_in_s", s.retry_in_s);
  w.num("errors", s.errors);
  w.str("source", s.source);
  w.str("last_pull", s.last_pull);
  w.num("pull_failures", s.pull_failures);
  w.hex("held_crc", s.held_crc);
  return w.finish();
}

}  // namespace inkwall
