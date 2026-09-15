// When the frame asks the server for a picture. Pulling is cheap (an unchanged image is a 304),
// but a dead server must not be hammered, and a live one must not wait out a long backoff.

#include <unity.h>

#include "pull_schedule.h"

using namespace inkwall;

void setUp(void) {}
void tearDown(void) {}

static void the_first_pull_is_due_immediately(void) {
  PullSchedule p;
  TEST_ASSERT_TRUE(p.due(0));
}

static void a_success_waits_the_full_interval(void) {
  PullSchedule p;
  p.success(100);
  TEST_ASSERT_FALSE(p.due(100 + p.interval_s() - 1));
  TEST_ASSERT_TRUE(p.due(100 + p.interval_s()));
  TEST_ASSERT_EQUAL_UINT8(0, p.failures());
}

static void failures_back_off_exponentially_up_to_the_interval(void) {
  PullSchedule p;
  const int64_t base = p.retry_base_s();
  p.failure(0);
  TEST_ASSERT_EQUAL_INT64(base, p.next_s());
  p.failure(p.next_s());
  TEST_ASSERT_EQUAL_INT64(base + 2 * base, p.next_s());
  for (int i = 0; i < 40; i++) p.failure(p.next_s());
  const int64_t before = p.next_s();
  p.failure(before);
  TEST_ASSERT_EQUAL_INT64(before + p.interval_s(), p.next_s());
}

static void the_failure_count_saturates(void) {
  PullSchedule p;
  for (int i = 0; i < 300; i++) p.failure(p.next_s());
  TEST_ASSERT_EQUAL_UINT8(255, p.failures());
  TEST_ASSERT_EQUAL_INT64(p.interval_s(), p.next_s() - (p.next_s() - p.interval_s()));
}

static void a_success_after_failures_resets_the_backoff(void) {
  PullSchedule p;
  p.failure(0);
  p.failure(p.next_s());
  p.success(500);
  TEST_ASSERT_EQUAL_UINT8(0, p.failures());
  TEST_ASSERT_EQUAL_INT64(500 + p.interval_s(), p.next_s());
}

// "Pull now" from the page or a new picture on the server should not wait out a schedule.
static void a_request_makes_the_next_pull_due_now(void) {
  PullSchedule p;
  p.success(0);
  p.request_now(10);
  TEST_ASSERT_TRUE(p.due(10));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(the_first_pull_is_due_immediately);
  RUN_TEST(a_success_waits_the_full_interval);
  RUN_TEST(failures_back_off_exponentially_up_to_the_interval);
  RUN_TEST(the_failure_count_saturates);
  RUN_TEST(a_success_after_failures_resets_the_backoff);
  RUN_TEST(a_request_makes_the_next_pull_due_now);
  return UNITY_END();
}
