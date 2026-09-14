// The CRCs are checked against the published check values, not against themselves.

#include <unity.h>

#include "crc.h"

using namespace inkwall;

void setUp() {}
void tearDown() {}

// CRC-32/ISO-HDLC check value, the CRC zlib and the frame header use.
static void crc32_matches_the_standard_check_value() {
  const uint8_t msg[] = {'1', '2', '3', '4', '5', '6', '7', '8', '9'};
  TEST_ASSERT_EQUAL_HEX32(0xCBF43926, crc32(msg, sizeof msg));
}

// Sensirion's SHTC3 datasheet example: 0xBEEF -> 0x92.
static void crc8_matches_the_sensirion_example() {
  const uint8_t word[] = {0xBE, 0xEF};
  TEST_ASSERT_EQUAL_HEX8(0x92, crc8_sensirion(word, 2));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(crc32_matches_the_standard_check_value);
  RUN_TEST(crc8_matches_the_sensirion_example);
  return UNITY_END();
}
