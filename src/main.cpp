// The frame's base firmware: the guardian, the NVS ledger and the panel, with the test card as
// the picture. Every refresh — first light, a changed card, the keepalive — goes through
// RefreshGuard.
//
// RULE 1's invariant, as this image keeps it: a reflash never repaints what the panel already
// shows. The CRC of the painted frame lives beside the ledger, so a boot whose card is already
// on the glass waits for the keepalive and spends nothing.

#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_system.h>
#include <esp_timer.h>

#include <ctime>

#include "board.h"
#include "build_info.h"
#include "crc.h"
#include "ledger_store.h"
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

static RefreshLedger ledger;
static RefreshGuard guard(ledger);
static uint8_t *frame = nullptr;
static uint32_t frame_crc = 0;
static uint32_t shown_crc = 0;
static bool can_paint = false;

static uint8_t failures = 0;
static int64_t retry_after_s = 0;
static int64_t last_check_s = 0;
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
    case ESP_RST_PANIC:     return "panic";
    case ESP_RST_INT_WDT:   return "int watchdog";
    case ESP_RST_TASK_WDT:  return "task watchdog";
    case ESP_RST_WDT:       return "other watchdog";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_BROWNOUT:  return "brownout";
    case ESP_RST_SDIO:      return "sdio";
    default:                return "unknown";
  }
}

static void paint(const GuardInput &in) {
  Serial.printf("paint     : start, odometer %u\n", (unsigned)ledger.odometer);
  digitalWrite(kLedAct, HIGH);

  bool ok = panel::load(frame);
  if (!ok) {
    panel::sleep();
  } else {
    guard.record(in);
    if (!store::save(ledger)) {
      panel::sleep();
      can_paint = false;
      Serial.println(F("FAULT     : ledger not written; painting disabled until reboot"));
      return;
    }
    ok = panel::refresh();
  }

  if (!ok) {
    if (failures < 255) failures++;
    retry_after_s = uptime_s() + busy_backoff_s(failures);
    Serial.printf("FAULT     : panel BUSY watchdog, failure %u, retry in %llds\n", failures,
                  (long long)busy_backoff_s(failures));
    return;
  }

  failures = 0;
  // Remembered in RAM even if NVS refuses it: a failed write must not make this boot repaint
  // the same card every five minutes.
  shown_crc = frame_crc;
  if (!store::set_shown(frame_crc)) Serial.println(F("FAULT     : shown CRC not written"));
  Serial.printf("paint     : done, odometer %u\n", (unsigned)ledger.odometer);
}

void setup() {
  pinMode(kLedAct, OUTPUT);
  digitalWrite(kLedAct, LOW);

  Serial.begin(115200);
  // USB-serial-JTAG enumerates only after the host opens the port, so an unconditional wait
  // would hang a board running headless on a shelf.
  const uint32_t deadline = millis() + 2000;
  while (!Serial && millis() < deadline) delay(10);

  esp_chip_info_t chip;
  esp_chip_info(&chip);

  Serial.println();
  Serial.println(F("=== ink-wall ==="));
  Serial.printf("build     : %s\n", build_stamp());
  Serial.printf("chip      : %s rev %d, %d core(s)\n", ESP.getChipModel(), chip.revision,
                chip.cores);
  Serial.printf("flash     : %u bytes\n", (unsigned)ESP.getFlashChipSize());
  // 0 here means memory_type is wrong in platformio.ini and the framebuffer cannot exist.
  Serial.printf("psram     : %u bytes\n", (unsigned)ESP.getPsramSize());
  Serial.printf("reset     : %s\n", reset_reason_name(esp_reset_reason()));

  const GuardLimits &limits = guard.limits();
  Serial.printf("guard     : min %ds, keepalive %dh, %d-%d C, %u/day\n", (int)limits.min_interval_s,
                (int)(limits.keepalive_s / 3600), limits.min_temp_c, limits.max_temp_c, limits.day_cap);

  const bool rail = board::begin();
  if (rail) panel::begin();
  const bool nvs = store::load(ledger);
  shown_crc = store::shown();
  frame = static_cast<uint8_t *>(ps_malloc(kFrameBytes));
  if (frame) {
    draw_test_card(frame);
    frame_crc = crc32(frame, kFrameBytes);
  }
  can_paint = rail && nvs && frame;

  Serial.printf("pmic      : %s\n", rail ? "AXP2101, panel rail on" : "NOT FOUND");
  Serial.printf("ledger    : %s, odometer %u, day %u, %s\n", nvs ? "loaded" : "NVS UNUSABLE",
                (unsigned)ledger.odometer, ledger.day_count, ledger.locked_out ? "LOCKED OUT" : "unlocked");
  Serial.printf("card      : crc %08x, panel shows %08x — %s\n", (unsigned)frame_crc, (unsigned)shown_crc,
                frame_crc == shown_crc ? "already shown, keepalive only"
                                       : "paints when the guard allows");
  Serial.printf("painting  : %s\n", can_paint ? "enabled" : "DISABLED");
}

void loop() {
  const uint32_t now = millis();
  if (now - last_toggle >= kBlinkMs) {  // rollover-safe
    last_toggle = now;
    led_on = !led_on;
    digitalWrite(kLedAct, led_on ? HIGH : LOW);
  }

  const int64_t up = uptime_s();
  if (!can_paint || up - last_check_s < kCheckS) return;
  last_check_s = up;

  int16_t temp = 0;
  const bool temp_valid = board::read_temperature(temp);
  const GuardInput in{static_cast<int64_t>(time(nullptr)), up, temp, temp_valid,
                      frame_crc != shown_crc};
  const Verdict verdict = guard.evaluate(in);
  const Hold hold = guard.hold_state(in);

  if (!reported || verdict != last_verdict || hold != last_hold) {
    reported = true;
    last_verdict = verdict;
    last_hold = hold;
    Serial.printf("guard     : up %llds, %s, hold %s, %d C%s, odometer %u\n", (long long)up,
                  verdict_name(verdict), hold_name(hold), temp,
                  temp_valid ? "" : " (no reading)", (unsigned)ledger.odometer);
  }

  if (verdict == Verdict::Allow && up >= retry_after_s) paint(in);
}
