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
  return GuardInput{now, 3600, 26, 22, true, true};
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

// A backwards jump never unlocks a refresh sooner than uptime proves is safe: inside the floor it
// reads as too soon, whether the jump is small or the stamp is left far in the future.
static void a_clock_that_went_backwards_does_not_unlock_a_refresh() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  guard.record(in);

  in = later(in, 100);
  in.now_unix = kNow - 100000;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::TooSoon);

  RefreshGuard after(ledger);
  auto boot = ok_input(kNow - 100000);
  boot.uptime_s = 100;
  TEST_ASSERT_TRUE(after.evaluate(boot) == Verdict::TooSoon);
}

// NTP correcting a drifted clock by minutes leaves the stamp slightly ahead. That is the ordinary
// case and still reads as too soon, however long the uptime.
static void a_small_backward_correction_still_reads_as_too_soon() {
  RefreshLedger ledger;
  RefreshGuard before(ledger);
  before.record(ok_input());

  RefreshGuard after(ledger);
  auto in = ok_input(kNow - 600);
  in.uptime_s = 5000;
  TEST_ASSERT_TRUE(after.evaluate(in) == Verdict::TooSoon);
}

// A stamp far ahead of a trusted clock was written by a wrong clock. Waiting for real time to
// catch up could hold the keepalive off for days, so uptime measures instead: still a true lower
// bound on the time since that refresh.
static void a_stamp_far_in_the_future_falls_back_to_uptime() {
  RefreshLedger ledger;
  RefreshGuard before(ledger);
  before.record(ok_input(kNow + 2 * 86400));

  RefreshGuard after(ledger);
  auto in = ok_input();
  in.uptime_s = 299;
  TEST_ASSERT_TRUE(after.evaluate(in) == Verdict::TooSoon);
  in.uptime_s = 300;
  TEST_ASSERT_TRUE(after.evaluate(in) == Verdict::Allow);

  in.content_changed = false;
  in.uptime_s = 20 * 3600;
  TEST_ASSERT_TRUE(after.evaluate(in) == Verdict::Allow);
  TEST_ASSERT_TRUE(after.hold_state(in) == Hold::Due);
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

// A day window opened by a wrong clock ahead of real time would never roll, and the count would
// climb into a lockout only a human clears. It restarts instead.
static void a_day_window_opened_in_the_future_restarts() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  guard.record(ok_input(kNow + 2 * 86400));
  guard.record(ok_input());
  TEST_ASSERT_EQUAL_INT64(kNow, ledger.day_window_start);
  TEST_ASSERT_EQUAL_UINT16(1, ledger.day_count);
  TEST_ASSERT_FALSE(ledger.locked_out);
}

// Refreshes made soon after boot, one after another, are what a crash loop looks like whatever the
// clock says. After enough of them the settle window stretches past anything a loop can survive.
static void a_streak_of_early_refreshes_brakes_the_next_boot() {
  RefreshLedger ledger;
  const GuardLimits limits;
  int64_t clock = kNow;
  for (int i = 0; i < limits.loop_streak; i++) {
    RefreshGuard boot(ledger);
    auto in = ok_input(clock);
    in.uptime_s = 100;
    boot.record(in);
    clock += 3600;  // a clock racing ahead would satisfy the floor on every boot
  }
  TEST_ASSERT_EQUAL_UINT8(limits.loop_streak, ledger.early_refreshes);

  RefreshGuard next(ledger);
  auto in = ok_input(clock);
  in.uptime_s = limits.boot_settle_s;
  TEST_ASSERT_TRUE(next.evaluate(in) == Verdict::BootLoopBrake);
  in.uptime_s = limits.loop_settle_s - 1;
  TEST_ASSERT_TRUE(next.evaluate(in) == Verdict::BootLoopBrake);
  in.uptime_s = limits.loop_settle_s;
  TEST_ASSERT_TRUE(next.evaluate(in) == Verdict::Allow);
}

// A refresh after a long uptime proves the firmware is not looping, and clears the streak without a
// human: a brake that needed an unlock would strand a healthy frame.
static void a_refresh_after_a_long_uptime_clears_the_streak() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  const GuardLimits limits;
  auto in = ok_input();
  in.uptime_s = 100;
  guard.record(in);
  TEST_ASSERT_EQUAL_UINT8(1, ledger.early_refreshes);
  in = later(in, limits.loop_settle_s);
  guard.record(in);
  TEST_ASSERT_EQUAL_UINT8(0, ledger.early_refreshes);
}

// The sensor reads warmer than the room. A cold room with a warm sensor is still too cold, and a
// hot sensor in a mild room is still too hot: either reading out of range refuses.
static void either_temperature_out_of_range_refuses() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto in = ok_input();
  in.temp_c = 8;
  in.room_temp_c = 4;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::TooCold);
  in.temp_c = 46;
  in.room_temp_c = 42;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::TooHot);
  in.temp_c = 44;
  in.room_temp_c = 40;
  TEST_ASSERT_TRUE(guard.evaluate(in) == Verdict::Allow);
}

static void wait_is_the_longest_time_refusal_left() {
  RefreshLedger ledger;
  RefreshGuard guard(ledger);
  auto boot = ok_input();
  boot.uptime_s = 10;
  TEST_ASSERT_EQUAL_INT64(50, guard.wait_s(boot));
  auto in = ok_input();
  TEST_ASSERT_EQUAL_INT64(0, guard.wait_s(in));
  guard.record(in);
  TEST_ASSERT_EQUAL_INT64(200, guard.wait_s(later(in, 100)));
  TEST_ASSERT_EQUAL_INT64(0, guard.wait_s(later(in, 300)));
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
  RUN_TEST(a_small_backward_correction_still_reads_as_too_soon);
  RUN_TEST(a_stamp_far_in_the_future_falls_back_to_uptime);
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
  RUN_TEST(a_day_window_opened_in_the_future_restarts);
  RUN_TEST(a_streak_of_early_refreshes_brakes_the_next_boot);
  RUN_TEST(a_refresh_after_a_long_uptime_clears_the_streak);
  RUN_TEST(either_temperature_out_of_range_refuses);
  RUN_TEST(wait_is_the_longest_time_refusal_left);
  RUN_TEST(the_odometer_only_goes_forward);
  RUN_TEST(a_stuck_panel_backs_off_exponentially_to_a_ceiling);
  return UNITY_END();
}
