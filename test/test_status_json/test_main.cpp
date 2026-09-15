// The status document the web page polls. Built by hand on the device, so the escaping and
// the refusal to emit a truncated document are pinned here rather than trusted.

#include <unity.h>

#include <cstring>
#include <string>

#include "status_json.h"

using namespace inkwall;

void setUp(void) {}
void tearDown(void) {}

static DeviceStatus sample() {
  DeviceStatus s;
  s.build = "Sep 15 2026 08:00:00";
  s.ip = "192.0.2.10";
  s.rssi = -61;
  s.wifi = true;
  s.clock_trusted = true;
  s.now_unix = 1789457000;
  s.uptime_s = 3600;
  s.heap = 300000;
  s.psram_free = 8000000;
  s.reset = "power-on";
  s.verdict = "too soon";
  s.hold = "fresh";
  s.since_last_s = 1200;
  s.keepalive_in_s = 70800;
  s.odometer = 5;
  s.day_count = 1;
  s.locked = false;
  s.last_refresh_unix = 1789455800;
  s.painting_enabled = true;
  s.retry_in_s = 0;
  s.card_crc = 0x3898f52d;
  s.shown_crc = 0xdbbbc3ca;
  s.held_crc = 0xdbbbc3ca;
  s.source = "server";
  s.label = "Rome · Italy · Dec 2025";
  s.pending = true;
  s.pending_label = "Edinburgh · United Kingdom · Aug 2026";
  s.pending_age_s = 40;
  s.paint_in_s = 260;
  s.last_upload = "accepted";
  s.last_upload_from = "192.0.2.5";
  s.last_upload_age_s = 40;
  s.uploads_accepted = 3;
  s.uploads_rejected = 1;
  s.climate_valid = true;
  s.sensor_temp_c = 25.04f;
  s.sensor_humidity = 40.0f;
  s.warmth_c = 4.0f;
  s.room_temp_c = 21.04f;
  s.room_humidity = 51.5f;
  s.heat_index_c = 20.6f;
  s.since_paint_s = 900;
  s.sensor_failures = 0;
  s.mqtt = "connected";
  s.mqtt_publish_age_s = 12;
  s.mqtt_reconnects = 2;
  s.errors = 2;
  return s;
}

static std::string render(const DeviceStatus &s, size_t cap = 4096) {
  std::string out(cap, '\0');
  const size_t n = write_status_json(s, &out[0], cap);
  out.resize(n);
  return out;
}

static void contains_every_field_as_typed_json(void) {
  const std::string j = render(sample());
  TEST_ASSERT_TRUE(j.front() == '{' && j.back() == '}');
  for (const char *part : {"\"build\":\"Sep 15 2026 08:00:00\"", "\"ip\":\"192.0.2.10\"", "\"rssi\":-61",
                           "\"wifi\":true", "\"clock_trusted\":true", "\"now_unix\":1789457000",
                           "\"uptime_s\":3600", "\"heap\":300000", "\"psram_free\":8000000",
                           "\"reset\":\"power-on\"", "\"verdict\":\"too soon\"", "\"hold\":\"fresh\"",
                           "\"since_last_s\":1200", "\"keepalive_in_s\":70800", "\"odometer\":5",
                           "\"day_count\":1", "\"locked\":false", "\"last_refresh_unix\":1789455800",
                           "\"painting_enabled\":true", "\"retry_in_s\":0",
                           "\"card_crc\":\"3898f52d\"", "\"shown_crc\":\"dbbbc3ca\"", "\"held_crc\":\"dbbbc3ca\"",
                           "\"source\":\"server\"", "\"pending_crc\":\"3898f52d\"", "\"pending_age_s\":40",
                           "\"paint_in_s\":260", "\"last_upload\":\"accepted\"", "\"last_upload_from\":\"192.0.2.5\"",
                           "\"last_upload_age_s\":40", "\"uploads_accepted\":3", "\"uploads_rejected\":1",
                           "\"sensor_temp_c\":25.0", "\"sensor_humidity\":40.0", "\"warmth_c\":4.0",
                           "\"room_temp_c\":21.0", "\"room_humidity\":51.5", "\"heat_index_c\":20.6",
                           "\"since_paint_s\":900", "\"sensor_failures\":0", "\"mqtt\":\"connected\"",
                           "\"mqtt_publish_age_s\":12", "\"mqtt_reconnects\":2", "\"errors\":2"}) {
    TEST_ASSERT_TRUE_MESSAGE(j.find(part) != std::string::npos, part);
  }
}

// No reading is null, never a stale or zero value.
static void a_missing_sensor_reading_is_null(void) {
  DeviceStatus s = sample();
  s.climate_valid = false;
  const std::string j = render(s);
  for (const char *part : {"\"sensor_temp_c\":null", "\"room_temp_c\":null", "\"room_humidity\":null", "\"heat_index_c\":null"}) {
    TEST_ASSERT_TRUE_MESSAGE(j.find(part) != std::string::npos, part);
  }
}

// With nothing waiting, the waiting-frame fields are present and null, so a reader can tell
// "nothing waiting" from "this firmware does not report it".
static void nothing_waiting_is_null_not_absent(void) {
  DeviceStatus s = sample();
  s.pending = false;
  const std::string j = render(s);
  for (const char *part : {"\"pending_crc\":null", "\"pending_label\":null", "\"paint_in_s\":null"}) {
    TEST_ASSERT_TRUE_MESSAGE(j.find(part) != std::string::npos, part);
  }
}

static void nevers_are_null(void) {
  DeviceStatus s = sample();
  s.last_upload = nullptr;
  s.since_paint_s = -1;
  s.mqtt_publish_age_s = -1;
  s.last_refresh_unix = 0;
  const std::string j = render(s);
  for (const char *part : {"\"last_upload\":null", "\"last_upload_age_s\":null", "\"since_paint_s\":null",
                           "\"mqtt_publish_age_s\":null", "\"last_refresh_unix\":null"}) {
    TEST_ASSERT_TRUE_MESSAGE(j.find(part) != std::string::npos, part);
  }
}

static void a_missing_string_is_null(void) {
  DeviceStatus s = sample();
  s.ip = nullptr;
  TEST_ASSERT_TRUE(render(s).find("\"ip\":null") != std::string::npos);
}

// Strings come from the core, the network and the server's labels; escape at the emitter.
static void strings_are_escaped(void) {
  DeviceStatus s = sample();
  s.reset = "a\"b\\c\nd\x01";
  TEST_ASSERT_TRUE(render(s).find("\"reset\":\"a\\\"b\\\\c\\u000ad\\u0001\"") != std::string::npos);
}

// The web handler's buffer: the fullest document must fit it.
static void the_fullest_document_fits_the_handler_buffer(void) {
  DeviceStatus s = sample();
  static const char kLong[] = "A very long place name for a label · Somewhere Far Away · Sep 2026 xxxxx";
  s.label = kLong;
  s.pending_label = kLong;
  s.last_upload = "bad frame: payload CRC mismatch";
  char buf[2048];
  TEST_ASSERT_GREATER_THAN(0, write_status_json(s, buf, sizeof buf));
}

// A document cut short parses as garbage in the page; better no document at all.
static void refuses_to_emit_a_truncated_document(void) {
  const DeviceStatus s = sample();
  const size_t full = render(s).size();
  TEST_ASSERT_GREATER_THAN(0, full);
  char small[64];
  TEST_ASSERT_EQUAL_UINT(0, write_status_json(s, small, sizeof(small)));
  TEST_ASSERT_EQUAL_STRING("", small);
  std::string exact(full + 1, '\0');
  TEST_ASSERT_EQUAL_UINT(full, write_status_json(s, &exact[0], full + 1));
  TEST_ASSERT_EQUAL_UINT(0, write_status_json(s, &exact[0], full));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(contains_every_field_as_typed_json);
  RUN_TEST(a_missing_sensor_reading_is_null);
  RUN_TEST(nothing_waiting_is_null_not_absent);
  RUN_TEST(nevers_are_null);
  RUN_TEST(a_missing_string_is_null);
  RUN_TEST(strings_are_escaped);
  RUN_TEST(the_fullest_document_fits_the_handler_buffer);
  RUN_TEST(refuses_to_emit_a_truncated_document);
  return UNITY_END();
}
