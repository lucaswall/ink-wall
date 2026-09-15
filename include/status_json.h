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

  // The guard.
  const char *verdict = nullptr;  // the last verdict, null before the first check
  const char *hold = nullptr;
  int64_t since_last_s = 0;
  int64_t keepalive_in_s = 0;     // until the frame repaints what it holds, unprompted
  uint32_t odometer = 0;
  uint16_t day_count = 0;
  bool locked = false;
  int64_t last_refresh_unix = 0;  // 0 when no trusted clock stamped it
  bool painting_enabled = false;
  int64_t retry_in_s = 0;         // backoff after a failed paint; 0 when none

  // The picture.
  uint32_t card_crc = 0;   // the frame this image would paint
  uint32_t shown_crc = 0;  // the frame last painted
  uint32_t held_crc = 0;   // the frame in the held partition, 0 when none
  const char *source = nullptr;   // where the loaded picture came from: card, held, server
  const char *label = nullptr;    // the photo on the glass
  bool pending = false;           // a picture is loaded that the glass does not show yet
  const char *pending_label = nullptr;
  int64_t pending_age_s = 0;
  int64_t paint_in_s = 0;         // until time stops blocking it; other refusals still apply

  // Uploads from the server.
  const char *last_upload = nullptr;       // the last result, null before the first
  const char *last_upload_from = nullptr;
  int64_t last_upload_age_s = 0;
  uint32_t uploads_accepted = 0;
  uint32_t uploads_rejected = 0;

  // The sensor, and the room it reads.
  bool climate_valid = false;
  float sensor_temp_c = 0;
  float sensor_humidity = 0;
  float warmth_c = 0;
  float room_temp_c = 0;
  float room_humidity = 0;
  float heat_index_c = 0;
  int64_t since_paint_s = -1;     // -1 before the first paint this boot
  uint32_t sensor_failures = 0;

  // MQTT.
  const char *mqtt = nullptr;
  int64_t mqtt_publish_age_s = -1;  // -1 before the first publish
  uint32_t mqtt_reconnects = 0;

  uint32_t errors = 0;  // lines in the error ring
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
  // A value below zero means "none" for the fields that use this.
  void num_or_null(const char *key, long long value) {
    if (value < 0) {
      null(key);
    } else {
      num(key, value);
    }
  }
  void dec(const char *key, float value) { raw("%s\"%s\":%.1f", sep(), key, static_cast<double>(value)); }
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
  w.num("keepalive_in_s", s.keepalive_in_s);
  w.num("odometer", s.odometer);
  w.num("day_count", s.day_count);
  w.boolean("locked", s.locked);
  w.num_or_null("last_refresh_unix", s.last_refresh_unix > 0 ? s.last_refresh_unix : -1);
  w.boolean("painting_enabled", s.painting_enabled);
  w.num("retry_in_s", s.retry_in_s);

  w.hex("card_crc", s.card_crc);
  w.hex("shown_crc", s.shown_crc);
  w.hex("held_crc", s.held_crc);
  w.str("source", s.source);
  w.str("label", s.label);
  if (s.pending) {
    w.hex("pending_crc", s.card_crc);
    w.str("pending_label", s.pending_label);
    w.num("pending_age_s", s.pending_age_s);
    w.num("paint_in_s", s.paint_in_s);
  } else {
    w.null("pending_crc");
    w.null("pending_label");
    w.null("pending_age_s");
    w.null("paint_in_s");
  }

  w.str("last_upload", s.last_upload);
  w.str("last_upload_from", s.last_upload_from);
  if (s.last_upload != nullptr) {
    w.num("last_upload_age_s", s.last_upload_age_s);
  } else {
    w.null("last_upload_age_s");
  }
  w.num("uploads_accepted", s.uploads_accepted);
  w.num("uploads_rejected", s.uploads_rejected);

  if (s.climate_valid) {
    w.dec("sensor_temp_c", s.sensor_temp_c);
    w.dec("sensor_humidity", s.sensor_humidity);
    w.dec("room_temp_c", s.room_temp_c);
    w.dec("room_humidity", s.room_humidity);
    w.dec("heat_index_c", s.heat_index_c);
  } else {
    w.null("sensor_temp_c");
    w.null("sensor_humidity");
    w.null("room_temp_c");
    w.null("room_humidity");
    w.null("heat_index_c");
  }
  w.dec("warmth_c", s.warmth_c);
  w.num_or_null("since_paint_s", s.since_paint_s);
  w.num("sensor_failures", s.sensor_failures);

  w.str("mqtt", s.mqtt);
  w.num_or_null("mqtt_publish_age_s", s.mqtt_publish_age_s);
  w.num("mqtt_reconnects", s.mqtt_reconnects);

  w.num("errors", s.errors);
  return w.finish();
}

}  // namespace inkwall
