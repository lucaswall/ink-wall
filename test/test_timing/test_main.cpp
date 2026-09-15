#include <unity.h>

#include "timing.h"

void setUp(void) {}
void tearDown(void) {}

static void not_elapsed_before_interval(void) { TEST_ASSERT_FALSE(inkwall::elapsed(499, 0, 500)); }

static void elapsed_exactly_on_interval(void) { TEST_ASSERT_TRUE(inkwall::elapsed(500, 0, 500)); }

// now has wrapped past UINT32_MAX and is numerically below last. (now >= last + interval)
// gets this wrong and stalls the loop for ~49.7 days.
static void survives_rollover(void) {
  const uint32_t last = UINT32_MAX - 100;
  TEST_ASSERT_FALSE(inkwall::elapsed(last + 99, last, 500));
  TEST_ASSERT_TRUE(inkwall::elapsed(last + 500, last, 500));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(not_elapsed_before_interval);
  RUN_TEST(elapsed_exactly_on_interval);
  RUN_TEST(survives_rollover);
  return UNITY_END();
}
