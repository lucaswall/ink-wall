// Rung 1: prove the toolchain, the module and the USB console — and nothing else.
//
// RULE 1: this image does not touch the panel. No SPI is opened, no reset line is driven,
// nothing is painted. That is deliberate and it is the invariant every later rung keeps:
// a freshly flashed image never refreshes on boot. See CLAUDE.md.

#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_system.h>

#include "build_info.h"
#include "refresh_guard.h"

// ACT, the green LED next to the panel connector. Not a generic LED_BUILTIN — this board
// defines none, and the red one is the power indicator.
static constexpr uint8_t kLedAct = 42;
static constexpr uint32_t kBlinkMs = 500;

static uint32_t last_toggle = 0;
static uint32_t tick = 0;
static bool led_on = false;

static const char *reset_reason_name(esp_reset_reason_t r) {
  switch (r) {
    case ESP_RST_POWERON:  return "power-on";
    case ESP_RST_EXT:      return "external";
    case ESP_RST_SW:       return "software";
    case ESP_RST_PANIC:    return "panic";
    case ESP_RST_INT_WDT:  return "int watchdog";
    case ESP_RST_TASK_WDT: return "task watchdog";
    case ESP_RST_WDT:      return "other watchdog";
    case ESP_RST_DEEPSLEEP: return "deep sleep";
    case ESP_RST_BROWNOUT: return "brownout";
    case ESP_RST_SDIO:     return "sdio";
    default:               return "unknown";
  }
}

void setup() {
  pinMode(kLedAct, OUTPUT);
  digitalWrite(kLedAct, LOW);

  Serial.begin(115200);
  // USB-serial-JTAG enumerates only after the host opens the port, so an unconditional wait
  // would hang a board running headless on a shelf. Two seconds is enough to catch the
  // banner when someone is watching and short enough not to matter when nobody is.
  const uint32_t deadline = millis() + 2000;
  while (!Serial && millis() < deadline) delay(10);

  esp_chip_info_t chip;
  esp_chip_info(&chip);

  Serial.println();
  Serial.println(F("=== ink-wall ==="));
  Serial.printf("build     : %s\n", inkwall::build_stamp());
  Serial.printf("chip      : %s rev %d, %d core(s)\n",
                ESP.getChipModel(), chip.revision, chip.cores);
  Serial.printf("cpu       : %u MHz\n", ESP.getCpuFreqMHz());
  Serial.printf("flash     : %u bytes\n", ESP.getFlashChipSize());
  // The one line worth reading twice. 0 here means memory_type is wrong in platformio.ini
  // and the 192 KB framebuffer will never fit — see the comment on qio_opi.
  Serial.printf("psram     : %u bytes\n", ESP.getPsramSize());
  Serial.printf("heap      : %u bytes\n", ESP.getFreeHeap());
  Serial.printf("reset     : %s\n", reset_reason_name(esp_reset_reason()));

  const inkwall::GuardLimits limits;
  Serial.printf("guard     : min %ds, keepalive %dh, %d-%d C, %u/day\n",
                limits.min_interval_s, limits.keepalive_s / 3600,
                limits.min_temp_c, limits.max_temp_c, limits.day_cap);
  Serial.println(F("panel     : untouched (rung 1 drives no display)"));
}

void loop() {
  const uint32_t now = millis();
  if (now - last_toggle >= kBlinkMs) {  // rollover-safe
    last_toggle = now;
    led_on = !led_on;
    digitalWrite(kLedAct, led_on ? HIGH : LOW);
    if (led_on) {
      Serial.printf("tick %lu  up=%lus  heap=%u\n",
                    (unsigned long)++tick, (unsigned long)(now / 1000), ESP.getFreeHeap());
    }
  }
}
