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
  s.temp_c = 19;
  s.temp_valid = true;
  s.odometer = 5;
  s.day_count = 1;
  s.locked = false;
  s.card_crc = 0x3898f52d;
  s.shown_crc = 0x3898f52d;
  s.painting_enabled = true;
  s.retry_in_s = 0;
  s.errors = 2;
  s.source = "server";
  s.last_pull = "not modified";
  s.pull_failures = 0;
  s.held_crc = 0xdbbbc3ca;
  return s;
}

static std::string render(const DeviceStatus &s, size_t cap = 2048) {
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
                           "\"since_last_s\":1200", "\"temp_c\":19", "\"odometer\":5", "\"day_count\":1",
                           "\"locked\":false", "\"card_crc\":\"3898f52d\"", "\"shown_crc\":\"3898f52d\"",
                           "\"painting_enabled\":true", "\"retry_in_s\":0", "\"errors\":2",
                           "\"source\":\"server\"", "\"last_pull\":\"not modified\"", "\"pull_failures\":0",
                           "\"held_crc\":\"dbbbc3ca\""}) {
    TEST_ASSERT_TRUE_MESSAGE(j.find(part) != std::string::npos, part);
  }
}

// No reading is null, not a stale or zero temperature.
static void a_missing_temperature_is_null(void) {
  DeviceStatus s = sample();
  s.temp_valid = false;
  TEST_ASSERT_TRUE(render(s).find("\"temp_c\":null") != std::string::npos);
}

static void a_missing_string_is_null(void) {
  DeviceStatus s = sample();
  s.ip = nullptr;
  TEST_ASSERT_TRUE(render(s).find("\"ip\":null") != std::string::npos);
}

// Strings come from the core and the network; escape at the emitter.
static void strings_are_escaped(void) {
  DeviceStatus s = sample();
  s.reset = "a\"b\\c\nd\x01";
  TEST_ASSERT_TRUE(render(s).find("\"reset\":\"a\\\"b\\\\c\\u000ad\\u0001\"") != std::string::npos);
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
  RUN_TEST(a_missing_temperature_is_null);
  RUN_TEST(a_missing_string_is_null);
  RUN_TEST(strings_are_escaped);
  RUN_TEST(refuses_to_emit_a_truncated_document);
  return UNITY_END();
}
