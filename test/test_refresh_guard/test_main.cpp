// Desktop tests for the refresh guardian. These are the reason RULE 1 is affordable: every
// interval, temperature and lockout case is exercised here, so no agent ever needs to spend
// a real refresh to check one.

#include <unity.h>

#include "refresh_guard.h"

using namespace inkwall;

// A plausible wall-clock instant, comfortably past kEpochSane.
static constexpr int64_t kNow = 1789000000;
static constexpr int64_t kUnset = kEpochSane - 1;

static GuardInput ok_input(int64_t now = kNow) {
  return GuardInput{now, 3600, 22, true, true};
}

// Real time passes on both clocks at once.
static GuardInput later(GuardInput in, int64_t s) {
  in.now_unix += s;
  in.uptime_s += s;
  return in;
}

void setUp() {}
void tearDown() {}

static void first_refresh_is_allowed() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  TEST_ASSERT_TRUE(guard.evaluate(ok_input()) == Verdict::Allow);
}

static void second_refresh_inside_the_floor_is_refused() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  guard.record(in);

  TEST_ASSERT_TRUE(guard.evaluate(later(in, 299)) == Verdict::TooSoon);
  TEST_ASSERT_TRUE(guard.evaluate(later(in, 300)) == Verdict::Allow);
}

static void unchanged_content_waits_for_the_keepalive() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  guard.record(in);
  in.content_changed = false;

  TEST_ASSERT_TRUE(guard.evaluate(later(in, 3600)) == Verdict::TooSoon);
  TEST_ASSERT_TRUE(guard.hold_state(later(in, 3600)) == Hold::Fresh);

  TEST_ASSERT_TRUE(guard.evaluate(later(in, 20 * 3600)) == Verdict::Allow);
  TEST_ASSERT_TRUE(guard.hold_state(later(in, 20 * 3600)) == Hold::Due);
}

// A backwards jump must read as "too soon", never as a very old last refresh that unlocks an
// immediate repaint.
static void a_clock_that_went_backwards_does_not_unlock_a_refresh() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  guard.record(in);

  in = later(in, 1000);
  in.now_unix = kNow - 100000;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::TooSoon);
}

// ...and a forwards jump cannot shorten the floor either, while this boot's own uptime can
// still see the refresh.
static void a_clock_that_jumped_forwards_does_not_shorten_the_floor() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  guard.record(in);

  in = later(in, 100);
  in.now_unix = kNow + 100000;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::TooSoon);
}

static void temperature_gates_both_ends() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);

  auto cold = ok_input();
  cold.temp_c = 4;
  TEST_ASSERT_TRUE(guard.evaluate(cold) == Verdict::TooCold);

  auto hot = ok_input();
  hot.temp_c = 46;
  TEST_ASSERT_TRUE(guard.evaluate(hot) == Verdict::TooHot);

  auto blind = ok_input();
  blind.temp_valid = false;
  TEST_ASSERT_TRUE(guard.evaluate(blind) == Verdict::NoTemperature);
}

static void nothing_refreshes_in_the_first_minute() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  in.uptime_s = 59;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::SettlingAfterBoot);
  in.uptime_s = 60;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::Allow);
}

// The case that makes flashing affordable. No clock survives a reboot yet, but uptime is a
// lower bound on the time since any earlier boot's refresh — so a reboot restarts the floor
// rather than clearing it.
static void a_reboot_without_a_clock_restarts_the_floor() {
  RefreshLedger ledger;
  RefreshGuard before(ledger);
  before.record(ok_input(kUnset));

  RefreshGuard after(ledger);
  auto in = ok_input(kUnset);
  in.uptime_s = 299;
  TEST_ASSERT_TRUE(after.evaluate(in) == Verdict::TooSoon);
  in.uptime_s = 300;
  TEST_ASSERT_TRUE(after.evaluate(in) == Verdict::Allow);
}

// Reflashing an image that shows what the panel already shows spends nothing: without a clock
// the keepalive is counted in uptime, and a reboot only ever makes it later.
static void a_reboot_without_a_clock_repaints_unchanged_content_only_for_the_keepalive() {
  RefreshLedger ledger;
  RefreshGuard before(ledger);
  before.record(ok_input(kUnset));

  RefreshGuard after(ledger);
  auto in = ok_input(kUnset);
  in.content_changed = false;
  in.uptime_s = 20 * 3600 - 1;
  TEST_ASSERT_TRUE(after.evaluate(in) == Verdict::TooSoon);
  TEST_ASSERT_TRUE(after.hold_state(in) == Hold::Fresh);
  in.uptime_s = 20 * 3600;
  TEST_ASSERT_TRUE(after.evaluate(in) == Verdict::Allow);
  TEST_ASSERT_TRUE(after.hold_state(in) == Hold::Due);
  in.uptime_s = 24 * 3600;
  TEST_ASSERT_TRUE(after.hold_state(in) == Hold::Critical);
}

static void an_untrusted_clock_advances_only_the_odometer() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  guard.record(ok_input(kUnset));

  TEST_ASSERT_EQUAL_UINT32(1, ledger.odometer);
  TEST_ASSERT_EQUAL_INT64(0, ledger.last_refresh_unix);
  TEST_ASSERT_EQUAL_UINT16(0, ledger.day_count);
}

// A stamp written before a refresh the clock could not see describes an older refresh than the
// last one. Trusting it would make the panel look idle for longer than it has been.
static void a_stamp_older_than_the_last_refresh_is_not_trusted() {
  RefreshLedger ledger;
  RefreshGuard first(ledger);
  first.record(ok_input());

  RefreshGuard second(ledger);
  second.record(ok_input(kUnset));

  RefreshGuard third(ledger);
  auto in = ok_input(kNow + 100000);
  in.uptime_s = 100;
  TEST_ASSERT_TRUE(third.evaluate(in) == Verdict::TooSoon);
  TEST_ASSERT_TRUE(third.hold_state(in) == Hold::Fresh);
}

// The hold clock is what makes the keepalive an obligation rather than a hint: the main loop
// repaints on Due, and Critical means that did not happen.
static void the_hold_clock_escalates_from_fresh_to_due_to_critical() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  guard.record(in);

  TEST_ASSERT_TRUE(guard.hold_state(later(in, 20 * 3600 - 1)) == Hold::Fresh);
  TEST_ASSERT_TRUE(guard.hold_state(later(in, 20 * 3600)) == Hold::Due);
  TEST_ASSERT_TRUE(guard.hold_state(later(in, 24 * 3600 - 1)) == Hold::Due);
  TEST_ASSERT_TRUE(guard.hold_state(later(in, 24 * 3600)) == Hold::Critical);
}

// A panel that has never been painted is not overdue. Without this a fresh board would report
// Critical from its first boot and the fault would mean nothing.
static void a_never_painted_panel_is_never_overdue() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input(kNow + 100 * 3600);
  in.uptime_s = 100 * 3600;
  TEST_ASSERT_TRUE(guard.hold_state(in) == Hold::Fresh);
}

// The obligation does not override the physical gates: refreshing outside the panel's rated
// temperature is immediate harm, the hold limit is slow harm, and the immediate one wins. The
// loop is expected to raise a fault rather than force it.
static void a_due_repaint_still_defers_to_the_temperature_gate() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  guard.record(in);

  in = later(in, 25 * 3600);
  in.content_changed = false;
  in.temp_c = 2;
  TEST_ASSERT_TRUE(guard.hold_state(in) == Hold::Critical);
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::TooCold);
}

static void the_daily_cap_locks_out_and_stays_locked() {
  RefreshLedger ledger;
  GuardLimits limits;
  limits.day_cap = 3;
  RefreshGuard guard(ledger, limits);

  auto in = ok_input();
  for (int i = 0; i < 3; i++) {
    TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::Allow);
    guard.record(in);
    in = later(in, 400);
  }

  TEST_ASSERT_TRUE(guard.evaluate(later(in, 10000)) == Verdict::LockedOut);
  // A day later is still locked: only a human clears it.
  TEST_ASSERT_TRUE(guard.evaluate(later(in, 90000)) == Verdict::LockedOut);
}

static void the_daily_window_rolls() {
  RefreshLedger ledger;
  GuardLimits limits;
  limits.day_cap = 3;
  RefreshGuard guard(ledger, limits);

  auto in = ok_input();
  guard.record(in);
  guard.record(in);
  TEST_ASSERT_EQUAL_UINT16(2, ledger.day_count);

  guard.record(later(in, 86400));
  TEST_ASSERT_EQUAL_UINT16(1, ledger.day_count);
  TEST_ASSERT_FALSE(ledger.locked_out);
}

static void the_odometer_only_goes_forward() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();

  guard.record(in);
  const uint32_t after_first = ledger.odometer;

  // Recording with a stale clock must not rewind anything.
  in.now_unix = kNow - 50000;
  guard.record(in);

  TEST_ASSERT_EQUAL_UINT32(after_first + 1, ledger.odometer);
  TEST_ASSERT_EQUAL_INT64(kNow, ledger.last_refresh_unix);
}

// A stuck panel is retried, never immediately and never at a fixed rate.
static void a_stuck_panel_backs_off_exponentially_to_a_ceiling() {
  TEST_ASSERT_EQUAL_INT64(0, busy_backoff_s(0));
  TEST_ASSERT_EQUAL_INT64(300, busy_backoff_s(1));
  TEST_ASSERT_EQUAL_INT64(600, busy_backoff_s(2));
  TEST_ASSERT_EQUAL_INT64(19200, busy_backoff_s(7));
  TEST_ASSERT_EQUAL_INT64(6 * 3600, busy_backoff_s(8));
  TEST_ASSERT_EQUAL_INT64(6 * 3600, busy_backoff_s(255));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(first_refresh_is_allowed);
  RUN_TEST(second_refresh_inside_the_floor_is_refused);
  RUN_TEST(unchanged_content_waits_for_the_keepalive);
  RUN_TEST(a_clock_that_went_backwards_does_not_unlock_a_refresh);
  RUN_TEST(a_clock_that_jumped_forwards_does_not_shorten_the_floor);
  RUN_TEST(temperature_gates_both_ends);
  RUN_TEST(nothing_refreshes_in_the_first_minute);
  RUN_TEST(a_reboot_without_a_clock_restarts_the_floor);
  RUN_TEST(a_reboot_without_a_clock_repaints_unchanged_content_only_for_the_keepalive);
  RUN_TEST(an_untrusted_clock_advances_only_the_odometer);
  RUN_TEST(a_stamp_older_than_the_last_refresh_is_not_trusted);
  RUN_TEST(the_hold_clock_escalates_from_fresh_to_due_to_critical);
  RUN_TEST(a_never_painted_panel_is_never_overdue);
  RUN_TEST(a_due_repaint_still_defers_to_the_temperature_gate);
  RUN_TEST(the_daily_cap_locks_out_and_stays_locked);
  RUN_TEST(the_daily_window_rolls);
  RUN_TEST(the_odometer_only_goes_forward);
  RUN_TEST(a_stuck_panel_backs_off_exponentially_to_a_ceiling);
  return UNITY_END();
}
