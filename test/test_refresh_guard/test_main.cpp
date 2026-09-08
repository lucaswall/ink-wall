// Desktop tests for the refresh guardian. These are the reason RULE 1 is affordable: every
// interval, temperature and lockout case is exercised here, so no agent ever needs to spend
// a real refresh to check one.

#include <unity.h>

#include "refresh_guard.h"

using namespace inkwall;

// A plausible wall-clock instant, comfortably past kEpochSane.
static constexpr int64_t kNow = 1789000000;

static GuardInput ok_input(int64_t now = kNow) {
  return GuardInput{now, 3600, 22, true, true};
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

  in.now_unix = kNow + 299;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::TooSoon);

  in.now_unix = kNow + 300;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::Allow);
}

static void unchanged_content_waits_for_the_keepalive() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  guard.record(in);

  in.content_changed = false;
  in.now_unix = kNow + 3600;  // past the floor, nowhere near the keepalive
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::TooSoon);
  TEST_ASSERT_TRUE(guard.hold_state(in) == Hold::Fresh);

  in.now_unix = kNow + 20 * 3600;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::Allow);
  TEST_ASSERT_TRUE(guard.hold_state(in) == Hold::Due);
}

// A backwards jump must read as "too soon", never as a very old last refresh that unlocks an
// immediate repaint.
static void a_clock_that_went_backwards_does_not_unlock_a_refresh() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  guard.record(in);

  in.now_unix = kNow - 100000;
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

// The boot-loop case the interval rule cannot cover: no NTP yet, so there is no clock to
// compare against. One refresh per boot, then nothing.
static void an_untrusted_clock_buys_exactly_one_refresh() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input(kEpochSane - 1);

  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::Allow);
  guard.record(in);
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::UntrustedClockUsed);
}

// ...and it must not corrupt the windows on the way past. An unset clock advances the
// odometer and nothing else.
static void an_untrusted_clock_advances_only_the_odometer() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input(kEpochSane - 1);
  guard.record(in);

  TEST_ASSERT_EQUAL_UINT32(1, ledger.odometer);
  TEST_ASSERT_EQUAL_INT64(0, ledger.last_refresh_unix);
  TEST_ASSERT_EQUAL_UINT16(0, ledger.day_count);
}

// The hold clock is what makes the keepalive an obligation rather than a hint: the main loop
// repaints from the card on Due, and Critical means that did not happen and the panel is
// taking damage now.
static void the_hold_clock_escalates_from_fresh_to_due_to_critical() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  guard.record(in);

  in.now_unix = kNow + 20 * 3600 - 1;
  TEST_ASSERT_TRUE(guard.hold_state(in) == Hold::Fresh);
  in.now_unix = kNow + 20 * 3600;
  TEST_ASSERT_TRUE(guard.hold_state(in) == Hold::Due);
  in.now_unix = kNow + 24 * 3600 - 1;
  TEST_ASSERT_TRUE(guard.hold_state(in) == Hold::Due);
  in.now_unix = kNow + 24 * 3600;
  TEST_ASSERT_TRUE(guard.hold_state(in) == Hold::Critical);
}

// A panel that has never been painted is not overdue. Without this a fresh board would report
// Critical from its first boot and the fault would mean nothing.
static void a_never_painted_panel_is_never_overdue() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input(kNow + 100 * 3600);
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

  in.now_unix = kNow + 25 * 3600;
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
    in.now_unix = kNow + i * 400;
    TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::Allow);
    guard.record(in);
  }

  in.now_unix = kNow + 10000;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::LockedOut);

  // A day later is still locked: only a human clears it.
  in.now_unix = kNow + 90000;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::LockedOut);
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

  in.now_unix = kNow + 86400;
  guard.record(in);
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

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(first_refresh_is_allowed);
  RUN_TEST(second_refresh_inside_the_floor_is_refused);
  RUN_TEST(unchanged_content_waits_for_the_keepalive);
  RUN_TEST(a_clock_that_went_backwards_does_not_unlock_a_refresh);
  RUN_TEST(temperature_gates_both_ends);
  RUN_TEST(nothing_refreshes_in_the_first_minute);
  RUN_TEST(an_untrusted_clock_buys_exactly_one_refresh);
  RUN_TEST(an_untrusted_clock_advances_only_the_odometer);
  RUN_TEST(the_hold_clock_escalates_from_fresh_to_due_to_critical);
  RUN_TEST(a_never_painted_panel_is_never_overdue);
  RUN_TEST(a_due_repaint_still_defers_to_the_temperature_gate);
  RUN_TEST(the_daily_cap_locks_out_and_stays_locked);
  RUN_TEST(the_daily_window_rolls);
  RUN_TEST(the_odometer_only_goes_forward);
  return UNITY_END();
}
