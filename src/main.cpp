// The frame's base firmware: the guardian, the NVS ledger and the panel, with the test card as
// the picture. Every refresh — first light, a changed card, the keepalive — goes through
// RefreshGuard.
//
// RULE 1's invariant, as this image keeps it: a reflash never repaints what the panel already
// shows. The CRC of the painted frame lives beside the ledger, so a boot whose card is already
// on the glass waits for the keepalive and spends nothing.

#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_core_dump.h>
#include <esp_system.h>

#include <ctime>

#include "board.h"
#include "build_info.h"
#include "crc.h"
#include "ledger_store.h"
#include "log.h"
#include "panel.h"
#include "refresh_guard.h"
#include "test_card.h"

using namespace inkwall;

// ACT, the green LED next to the panel connector. The red one is the power indicator.
static constexpr uint8_t kLedAct = 42;
static constexpr uint32_t kBlinkMs = 500;
// Fine enough to meet the settle window and the floor within a check, coarse enough that the
// SHTC3 does not warm itself.
static constexpr int64_t kCheckS = 30;
// A capture that starts after the banner still sees the whole state within a minute.
static constexpr int64_t kStatusS = 60;

static RefreshLedger ledger;
static RefreshGuard guard(ledger);
static uint8_t *frame = nullptr;
static uint32_t frame_crc = 0;
static uint32_t shown_crc = 0;
static bool rail_ok = false;
static bool nvs_ok = false;
static bool can_paint = false;

static uint8_t failures = 0;
static int64_t retry_after_s = 0;
static int64_t last_check_s = 0;
static int64_t last_status_s = 0;
static bool reported = false;
static Verdict last_verdict = Verdict::Allow;
static Hold last_hold = Hold::Fresh;

static uint32_t last_toggle = 0;
static bool led_on = false;

static int64_t uptime_s() { return esp_timer_get_time() / 1000000; }

static const char *reset_reason_name(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:   return "power-on";
    case ESP_RST_EXT:       return "external";
    case ESP_RST_SW:        return "software";
    case ESP_RST_PANIC:     return "PANIC";
    case ESP_RST_INT_WDT:   return "INT WATCHDOG";
    case ESP_RST_TASK_WDT:  return "TASK WATCHDOG";
    case ESP_RST_WDT:       return "OTHER WATCHDOG";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_BROWNOUT:  return "BROWNOUT";
    case ESP_RST_SDIO:      return "sdio";
    case ESP_RST_USB:       return "usb";
    case ESP_RST_JTAG:      return "jtag";
    default:                return "unknown";
  }
}

static void status(const GuardInput &in, Verdict verdict, Hold hold) {
  char retry[32] = "";
  if (in.uptime_s < retry_after_s) {
    snprintf(retry, sizeof retry, ", backoff %llds", (long long)(retry_after_s - in.uptime_s));
  }
  logline("status",
          "%s, hold %s, since last %llds, %d C%s, odometer %u, day %u%s, card %08x %s, "
          "painting %s (rail %s, nvs %s, frame %s)%s, heap %u, psram free %u",
          verdict_name(verdict), hold_name(hold), (long long)guard.since_last(in), in.temp_c,
          in.temp_valid ? "" : " (NO READING)", (unsigned)ledger.odometer, ledger.day_count,
          ledger.locked_out ? " LOCKED OUT" : "", (unsigned)frame_crc,
          in.content_changed ? "NOT on glass" : "on glass", can_paint ? "enabled" : "DISABLED",
          rail_ok ? "ok" : "FAIL", nvs_ok ? "ok" : "FAIL", frame ? "ok" : "FAIL", retry,
          (unsigned)ESP.getFreeHeap(), (unsigned)ESP.getFreePsram());
}

static void paint(const GuardInput &in, Hold hold) {
  const uint32_t start = millis();
  logline("paint", "start: odometer %u, content %s, hold %s, %d C", (unsigned)ledger.odometer,
          in.content_changed ? "changed" : "unchanged (keepalive)", hold_name(hold), in.temp_c);
  digitalWrite(kLedAct, HIGH);

  bool ok = panel::load(frame);
  if (!ok) {
    logline("paint", "load failed; sleeping the panel, nothing counted");
    panel::sleep();
  } else {
    guard.record(in);
    if (!store::save(ledger)) {
      panel::sleep();
      can_paint = false;
      logline("FAULT", "ledger not written; painting disabled until reboot");
      return;
    }
    ok = panel::refresh();
  }

  if (!ok) {
    if (failures < 255) failures++;
    retry_after_s = uptime_s() + busy_backoff_s(failures);
    logline("FAULT", "paint failed after %u ms, failure %u in a row, retry in %llds",
            (unsigned)(millis() - start), failures, (long long)busy_backoff_s(failures));
    return;
  }

  failures = 0;
  // Remembered in RAM even if NVS refuses it: a failed write must not make this boot repaint
  // the same card every five minutes.
  shown_crc = frame_crc;
  store::set_shown(frame_crc);
  logline("paint", "done in %u ms, odometer %u", (unsigned)(millis() - start),
          (unsigned)ledger.odometer);
}

void setup() {
  pinMode(kLedAct, OUTPUT);
  digitalWrite(kLedAct, LOW);

  Serial.begin(115200);
  Serial.setDebugOutput(true);
  // USB-serial-JTAG enumerates only after the host opens the port, so an unconditional wait
  // would hang a board running headless on a shelf.
  const uint32_t deadline = millis() + 2000;
  while (!Serial && millis() < deadline) delay(10);

  esp_chip_info_t chip;
  esp_chip_info(&chip);
  const esp_reset_reason_t reason = esp_reset_reason();

  Serial.println();
  Serial.println(F("=== ink-wall ==="));
  logline("boot", "build %s", build_stamp());
  logline("boot", "%s rev %d, %d cores, flash %u, psram %u (want 8388608), heap %u",
          ESP.getChipModel(), chip.revision, chip.cores, (unsigned)ESP.getFlashChipSize(),
          (unsigned)ESP.getPsramSize(), (unsigned)ESP.getFreeHeap());
  logline("boot", "reset reason: %s", reset_reason_name(reason));
  size_t dump_addr = 0, dump_size = 0;
  if (esp_core_dump_image_get(&dump_addr, &dump_size) == ESP_OK) {
    logline("boot", "a core dump from an earlier crash is in flash: %u bytes at 0x%x",
            (unsigned)dump_size, (unsigned)dump_addr);
  }

  const GuardLimits &limits = guard.limits();
  logline("guard", "min %ds, keepalive %dh, hard %dh, %d-%d C, %u/day, settle %ds",
          (int)limits.min_interval_s, (int)(limits.keepalive_s / 3600),
          (int)(limits.hard_limit_s / 3600), limits.min_temp_c, limits.max_temp_c,
          limits.day_cap, (int)limits.boot_settle_s);

  rail_ok = board::begin();
  if (rail_ok) {
    panel::begin();
  } else {
    logline("FAULT", "no panel rail; the panel is not touched and nothing will paint");
  }
  nvs_ok = store::load(ledger);
  shown_crc = store::shown();
  frame = static_cast<uint8_t *>(ps_malloc(kFrameBytes));
  if (frame) {
    draw_test_card(frame);
    frame_crc = crc32(frame, kFrameBytes);
  } else {
    logline("FAULT", "no PSRAM for the %u-byte framebuffer", (unsigned)kFrameBytes);
  }
  can_paint = rail_ok && nvs_ok && frame;

  logline("card", "crc %08x, panel shows %08x: %s", (unsigned)frame_crc, (unsigned)shown_crc,
          frame_crc == shown_crc ? "already shown, keepalive only"
                                 : "paints when the guard allows");
  logline("boot", "painting %s; first guard check at %llds", can_paint ? "enabled" : "DISABLED",
          (long long)kCheckS);
}

void loop() {
  const uint32_t now = millis();
  if (now - last_toggle >= kBlinkMs) {  // rollover-safe
    last_toggle = now;
    led_on = !led_on;
    digitalWrite(kLedAct, led_on ? HIGH : LOW);
  }

  const int64_t up = uptime_s();
  if (up - last_check_s < kCheckS) return;
  last_check_s = up;

  int16_t temp = 0;
  const bool temp_valid = board::read_temperature(temp);
  const GuardInput in{static_cast<int64_t>(time(nullptr)), up, temp, temp_valid,
                      frame_crc != shown_crc};
  const Verdict verdict = guard.evaluate(in);
  const Hold hold = guard.hold_state(in);

  if (!reported || verdict != last_verdict || hold != last_hold || up - last_status_s >= kStatusS) {
    reported = true;
    last_verdict = verdict;
    last_hold = hold;
    last_status_s = up;
    status(in, verdict, hold);
  }

  if (can_paint && verdict == Verdict::Allow && up >= retry_after_s) paint(in, hold);
}
