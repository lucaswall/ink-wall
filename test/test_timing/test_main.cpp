#include <unity.h>

#include "timing.h"

void setUp(void) {}
void tearDown(void) {}

// The rollover case is why this helper exists: once now has wrapped past UINT32_MAX it is
// numerically below last, and (now >= last + interval) stalls the loop for ~49.7 days.
static void survives_rollover(void) {
  TEST_ASSERT_FALSE(inkwall::elapsed(499, 0, 500));
  TEST_ASSERT_TRUE(inkwall::elapsed(500, 0, 500));

  const uint32_t last = UINT32_MAX - 100;
  TEST_ASSERT_FALSE(inkwall::elapsed(last + 99, last, 500));
  TEST_ASSERT_TRUE(inkwall::elapsed(last + 500, last, 500));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(survives_rollover);
  return UNITY_END();
}
