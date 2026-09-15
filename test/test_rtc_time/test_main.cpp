// The PCF85063 keeps time across reboots on the board's own supply. Its register image is
// converted here, and a clock that lost power is refused rather than trusted: the guard's
// interval floor and the ledger's stamps rest on the wall clock.

#include <unity.h>

#include <initializer_list>

#include "refresh_ledger.h"
#include "rtc_time.h"

using namespace inkwall;

void setUp(void) {}
void tearDown(void) {}

static void bcd_round_trips_and_rejects_invalid_digits(void) {
  for (uint8_t v = 0; v < 100; v++) {
    uint8_t back = 0;
    TEST_ASSERT_TRUE(from_bcd(to_bcd(v), back));
    TEST_ASSERT_EQUAL_UINT8(v, back);
  }
  uint8_t out = 0;
  TEST_ASSERT_FALSE(from_bcd(0x1A, out));
  TEST_ASSERT_FALSE(from_bcd(0xA1, out));
}

// 2026-01-01T00:00:00Z, a Thursday: the reference instant of kEpochSane.
static void encodes_a_known_instant(void) {
  const RtcRegisters r = encode_rtc(kEpochSane);
  const uint8_t expected[7] = {0x00, 0x00, 0x00, 0x01, 0x04, 0x01, 0x26};
  TEST_ASSERT_EQUAL_HEX8_ARRAY(expected, r.b, 7);
}

static void round_trips_across_leap_days_and_the_century(void) {
  for (int64_t t : {kEpochSane, int64_t{1830211199},  // 2027-12-31T23:59:59Z
                    int64_t{1835395200},              // 2028-02-29T00:00:00Z
                    int64_t{4102444799}}) {           // 2099-12-31T23:59:59Z
    int64_t back = 0;
    TEST_ASSERT_TRUE(decode_rtc(encode_rtc(t), back));
    TEST_ASSERT_EQUAL_INT64(t, back);
  }
}

// The oscillator-stop flag is set whenever the chip lost power: the time it holds means nothing.
static void a_clock_that_lost_power_is_refused(void) {
  RtcRegisters r = encode_rtc(kEpochSane + 1000);
  r.b[0] |= 0x80;
  int64_t out = 0;
  TEST_ASSERT_FALSE(decode_rtc(r, out));
}

static void impossible_fields_are_refused(void) {
  int64_t out = 0;
  RtcRegisters month13 = encode_rtc(kEpochSane);
  month13.b[5] = 0x13;
  TEST_ASSERT_FALSE(decode_rtc(month13, out));
  RtcRegisters feb30 = encode_rtc(1835395200);
  feb30.b[3] = 0x30;
  TEST_ASSERT_FALSE(decode_rtc(feb30, out));
  RtcRegisters hour24 = encode_rtc(kEpochSane);
  hour24.b[2] = 0x24;
  TEST_ASSERT_FALSE(decode_rtc(hour24, out));
  RtcRegisters bad_bcd = encode_rtc(kEpochSane);
  bad_bcd.b[1] = 0x5A;
  TEST_ASSERT_FALSE(decode_rtc(bad_bcd, out));
}

// A set clock with a year before the sane epoch is still not a clock to trust.
static void a_time_before_the_sane_epoch_is_refused(void) {
  int64_t out = 0;
  TEST_ASSERT_FALSE(decode_rtc(encode_rtc(kEpochSane - 1), out));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(bcd_round_trips_and_rejects_invalid_digits);
  RUN_TEST(encodes_a_known_instant);
  RUN_TEST(round_trips_across_leap_days_and_the_century);
  RUN_TEST(a_clock_that_lost_power_is_refused);
  RUN_TEST(impossible_fields_are_refused);
  RUN_TEST(a_time_before_the_sane_epoch_is_refused);
  return UNITY_END();
}
