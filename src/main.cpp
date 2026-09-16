// The frame's firmware: the guardian, the NVS ledger and the panel; the picture the server pushes,
// held in flash for the keepalive, with the test card as the fallback; WiFi, OTA, the wall clock
// (NTP, kept in the RTC), the room climate, MQTT to Home Assistant and a read-only status page.
// Every refresh — first light, a new picture, the keepalive — goes through RefreshGuard.
//
// A reflash never repaints what the panel already shows: the CRC of the painted frame lives beside
// the ledger, so a boot whose picture is already on the glass waits for the keepalive and spends
// nothing. That holds for OTA as much as USB.

#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_core_dump.h>
#include <esp_system.h>

#include <sys/time.h>

#include <cmath>
#include <cstring>
#include <ctime>

#include "board.h"
#include "build_info.h"
#include "climate.h"
#include "crc.h"
#include "frame_file.h"
#include "held.h"
#include "ledger_store.h"
#include "log.h"
#include "mqtt.h"
#include "net.h"
#include "panel.h"
#include "push_frame.h"
#include "refresh_guard.h"
#include "secrets.h"
#include "test_card.h"
#include "timing.h"
#include "web.h"

using namespace inkwall;

// The name on DHCP and mDNS: http://ink-wall.local/ and `make ota OTA_HOST=ink-wall.local`.
static constexpr char kHostname[] = "ink-wall";

// The two LEDs on the back panel. Both hang off 3V3 through 4.7k with the pin on the cathode, so
// LOW is lit — see docs/hardware.md. PWR is the only thing that says the frame is alive from
// behind the glass: a picture stays on the panel with the power off, so a dead frame and a working
// one look the same from the front. Steady is the good news; it blinks only off the network.
static constexpr uint8_t kLedPwr = 45;
static constexpr uint8_t kLedAct = 42;
static constexpr uint8_t kLedOn = LOW;
static constexpr uint8_t kLedOff = HIGH;
static constexpr uint32_t kBlinkMs = 500;
// Fine enough to meet the settle window and the floor within a check, coarse enough that the
// SHTC3 does not warm itself.
static constexpr int64_t kCheckS = 30;
// A capture that starts after the banner still sees the whole state within a minute.
static constexpr int64_t kStatusS = 60;

static constexpr size_t kFileBytes = kFrameHeaderBytes + kFrameBytes;
static constexpr size_t kLabelLen = inkwall::store::kLedgerLabelLen;
static constexpr char kCardLabel[] = "test card";

static RefreshLedger ledger;
static RefreshGuard guard(ledger);
// The picture as an IWF1 file (header + packed frame); `frame` points at its packed part.
static uint8_t *file = nullptr;
// An upload lands here first, so a bad or unauthorized one never touches the picture.
static uint8_t *incoming = nullptr;
static const uint8_t *frame = nullptr;
static const char *source = "none";
static uint32_t held_crc = 0;
static uint32_t frame_crc = 0;
static uint32_t shown_crc = 0;
static char frame_label[kLabelLen] = "";  // the loaded picture's
static char shown_label[kLabelLen] = "";  // the glass's
static int64_t frame_since_s = 0;
static uint32_t rtc_written_syncs = 0;
static bool rail_ok = false;
static bool nvs_ok = false;
static bool can_paint = false;

static uint8_t failures = 0;
static int64_t retry_after_s = 0;
static int64_t last_check_s = -kCheckS;
static int64_t last_status_s = 0;
static int64_t last_paint_s = -1;
// The last check, kept for the status page: re-reading the sensor per request would warm it.
static bool checked = false;
static GuardInput last_in{};
static Verdict last_verdict = Verdict::Allow;
static Hold last_hold = Hold::Fresh;

static bool climate_valid = false;
static float sensor_c = 0;
static float sensor_rh = 0;
static Climate climate{};
static uint32_t sensor_failures = 0;

static const char *last_upload = nullptr;
static char last_upload_text[48] = "";
static char last_upload_from[16] = "";
static int64_t last_upload_s = 0;
static uint32_t uploads_accepted = 0;
static uint32_t uploads_rejected = 0;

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
  char air[64] = "NO READING";
  if (in.temp_valid) {
    snprintf(air, sizeof air, "sensor %.1f C, room %.1f C %.0f%%", (double)sensor_c, (double)climate.room_c,
             (double)climate.room_rh);
  }
  logline("status",
          "%s, hold %s, since last %llds, %s, odometer %u, day %u%s, image %08x (%s) %s, "
          "painting %s (rail %s, nvs %s, frame %s)%s, wifi %s, clock %s, mqtt %s, heap %u",
          verdict_name(verdict), hold_name(hold), (long long)guard.since_last(in), air,
          (unsigned)ledger.odometer, ledger.day_count, ledger.locked_out ? " LOCKED OUT" : "",
          (unsigned)frame_crc, source, in.content_changed ? "NOT on glass" : "on glass",
          can_paint ? "enabled" : "DISABLED", rail_ok ? "ok" : "FAIL", nvs_ok ? "ok" : "FAIL",
          frame ? "ok" : "FAIL", retry, net::connected() ? "up" : "down",
          net::clock_trusted() ? "trusted" : "unset", mqtt::state(), (unsigned)ESP.getFreeHeap());
}

static DeviceStatus snapshot() {
  DeviceStatus s;
  s.build = build_stamp();
  s.ip = net::ip();
  s.rssi = net::rssi();
  s.wifi = net::connected();
  s.clock_trusted = net::clock_trusted();
  s.now_unix = static_cast<int64_t>(time(nullptr));
  s.uptime_s = uptime_s();
  s.heap = ESP.getFreeHeap();
  s.psram_free = ESP.getFreePsram();
  s.reset = reset_reason_name(esp_reset_reason());

  s.retry_in_s = retry_after_s > s.uptime_s ? retry_after_s - s.uptime_s : 0;
  if (checked) {
    const int64_t drift = s.uptime_s - last_in.uptime_s;
    s.verdict = verdict_name(last_verdict);
    s.hold = hold_name(last_hold);
    s.since_last_s = guard.since_last(last_in) + drift;
    const int64_t keepalive = guard.limits().keepalive_s - s.since_last_s;
    s.keepalive_in_s = keepalive > 0 ? keepalive : 0;
    const int64_t wait = guard.wait_s(last_in) - drift;
    s.paint_in_s = wait > s.retry_in_s ? wait : s.retry_in_s;
    if (s.paint_in_s < 0) s.paint_in_s = 0;
  }
  s.odometer = ledger.odometer;
  s.day_count = ledger.day_count;
  s.locked = ledger.locked_out;
  s.last_refresh_unix = ledger.last_refresh_trusted ? ledger.last_refresh_unix : 0;
  s.painting_enabled = can_paint;

  s.loaded_crc = frame_crc;
  s.shown_crc = shown_crc;
  s.held_crc = held_crc;
  s.source = source;
  s.label = shown_label;
  s.pending = frame != nullptr && frame_crc != shown_crc;
  s.pending_label = frame_label;
  s.pending_age_s = s.uptime_s - frame_since_s;

  s.last_upload = last_upload;
  s.last_upload_from = last_upload ? last_upload_from : nullptr;
  s.last_upload_age_s = s.uptime_s - last_upload_s;
  s.uploads_accepted = uploads_accepted;
  s.uploads_rejected = uploads_rejected;

  s.climate_valid = climate_valid;
  s.sensor_temp_c = sensor_c;
  s.sensor_humidity = sensor_rh;
  s.warmth_c = kSensorWarmthC;
  s.room_temp_c = climate.room_c;
  s.room_humidity = climate.room_rh;
  s.heat_index_c = climate.heat_index_c;
  s.since_paint_s = last_paint_s < 0 ? -1 : s.uptime_s - last_paint_s;
  s.sensor_failures = sensor_failures;

  s.mqtt = mqtt::state();
  s.mqtt_publish_age_s = mqtt::publish_age_s();
  s.mqtt_reconnects = mqtt::reconnects();
  s.errors = error_ring().count();
  return s;
}

static void paint(const GuardInput &in, Hold hold) {
  const uint32_t start = millis();
  logline("paint", "start: odometer %u, content %s, hold %s, sensor %d C, room %d C", (unsigned)ledger.odometer,
          in.content_changed ? "changed" : "unchanged (keepalive)", hold_name(hold), in.temp_c, in.room_temp_c);

  bool ok = panel::load(frame);
  if (!ok) {
    logerror("paint", "load failed; sleeping the panel, nothing counted");
    panel::sleep();
  } else {
    guard.record(in);
    if (!store::save(ledger)) {
      panel::sleep();
      can_paint = false;
      logerror("paint", "ledger not written; painting disabled until reboot");
      return;
    }
    ok = panel::refresh();
  }

  if (!ok) {
    if (failures < 255) failures++;
    retry_after_s = uptime_s() + busy_backoff_s(failures);
    logerror("paint", "failed after %u ms, failure %u in a row, retry in %llds",
             (unsigned)(millis() - start), failures, (long long)busy_backoff_s(failures));
    return;
  }

  failures = 0;
  last_paint_s = uptime_s();
  logline("paint", "done in %u ms, odometer %u", (unsigned)(millis() - start),
          (unsigned)ledger.odometer);

  // Holding the painted picture is part of the paint (docs/epaper.md), so the keepalive can
  // repaint it with the server gone. The card is drawn, never held; an unchanged picture is
  // already there, and rewriting it would only wear the flash.
  //
  // Held before the shown CRC is recorded: a power cut between the two then boots with the new
  // picture held and the old one recorded, and repaints the right picture. The other order would
  // boot holding the previous picture while recording the new one as shown, and repaint the old.
  if (strcmp(source, "card") != 0 && frame_crc != held_crc) {
    if (held::save(file, kFileBytes)) {
      held_crc = frame_crc;
      logline("held", "frame %08x saved", (unsigned)held_crc);
    }
  }
  // Remembered in RAM even if NVS refuses it: a failed write must not make this boot repaint
  // the same picture every five minutes.
  if (frame_crc != shown_crc || strcmp(shown_label, frame_label) != 0) {
    snprintf(shown_label, sizeof shown_label, "%s", frame_label);
    store::set_label(shown_label);
  }
  shown_crc = frame_crc;
  store::set_shown(frame_crc);
}

// PUT /frame. Runs inside the web server's handler, so it only validates and loads: the paint
// happens in the loop, through the guard, after the reply has gone.
static int on_push(const char *authorization, const char *label, const char *from, size_t len, bool overflowed,
                   char *reply, size_t reply_len) {
  const PushCheck p = check_push(authorization, PUSH_TOKEN, incoming, len, overflowed, kPanelW, kPanelH);
  last_upload_s = uptime_s();
  snprintf(last_upload_from, sizeof last_upload_from, "%s", from);
  if (p.result != PushResult::Accepted) {
    uploads_rejected++;
    snprintf(last_upload_text, sizeof last_upload_text, "%s%s%s", push_result_name(p.result),
             p.result == PushResult::BadFrame ? ": " : "", p.result == PushResult::BadFrame ? frame_check_name(p.check) : "");
    last_upload = last_upload_text;
    logerror("push", "from %s: %s (%u bytes)", from, last_upload_text, (unsigned)len);
    snprintf(reply, reply_len, "{\"result\":\"%s\"}", last_upload_text);
    return p.result == PushResult::Unauthorized ? 401 : p.result == PushResult::TooLarge ? 413 : 400;
  }

  uploads_accepted++;
  snprintf(last_upload_text, sizeof last_upload_text, "%s", push_result_name(p.result));
  last_upload = last_upload_text;
  if (p.crc != frame_crc || strcmp(label, frame_label) != 0) {
    memcpy(file, incoming, kFileBytes);
    frame_crc = p.crc;
    source = "server";
    frame_since_s = last_upload_s;
    snprintf(frame_label, sizeof frame_label, "%s", label);
    // A label for the picture already on the glass is news without a repaint.
    if (frame_crc == shown_crc && strcmp(shown_label, frame_label) != 0) {
      snprintf(shown_label, sizeof shown_label, "%s", frame_label);
      store::set_label(shown_label);
    }
  }
  const bool on_glass = frame_crc == shown_crc;
  logline("push", "from %s: frame %08x \"%s\", %s", from, (unsigned)frame_crc, frame_label,
          on_glass ? "already on the glass" : "offered to the guard");
  // The next loop pass checks the guard now instead of at the next 30 s tick.
  last_check_s = uptime_s() - kCheckS;
  snprintf(reply, reply_len, "{\"result\":\"accepted\",\"crc\":\"%08x\",\"on_glass\":%s}", (unsigned)frame_crc,
           on_glass ? "true" : "false");
  return 200;
}

void setup() {
  // Before the console and before the panel: the lamp answers "did it take?" from the moment the
  // board has power, whatever fails afterwards. ACT is driven off rather than left alone, because
  // an unclaimed GPIO42 floats to a level that is neither lit nor dark.
  pinMode(kLedPwr, OUTPUT);
  digitalWrite(kLedPwr, kLedOn);
  pinMode(kLedAct, OUTPUT);
  digitalWrite(kLedAct, kLedOff);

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
  logline("boot", "build %s, host %s", build_stamp(), kHostname);
  logline("boot", "%s rev %d, %d cores, flash %u, psram %u (want 8388608), heap %u",
          ESP.getChipModel(), chip.revision, chip.cores, (unsigned)ESP.getFlashChipSize(),
          (unsigned)ESP.getPsramSize(), (unsigned)ESP.getFreeHeap());
  logline("boot", "reset reason: %s", reset_reason_name(reason));
  size_t dump_addr = 0, dump_size = 0;
  if (esp_core_dump_image_get(&dump_addr, &dump_size) == ESP_OK) {
    logerror("boot", "a core dump from an earlier crash is in flash: %u bytes at 0x%x",
             (unsigned)dump_size, (unsigned)dump_addr);
  }

  const GuardLimits &limits = guard.limits();
  logline("guard", "min %ds, keepalive %dh, hard %dh, %d-%d C, %u/day, settle %ds",
          (int)limits.min_interval_s, (int)(limits.keepalive_s / 3600),
          (int)(limits.hard_limit_s / 3600), limits.min_temp_c, limits.max_temp_c,
          limits.day_cap, (int)limits.boot_settle_s);

  rail_ok = board::begin();
  // The RTC holds time across reboots and reflashes, so the guard can count in wall-clock time
  // from the start instead of from the first NTP answer; NTP corrects it once the link is up.
  int64_t rtc_now = 0;
  if (board::read_clock(rtc_now)) {
    const timeval tv{static_cast<time_t>(rtc_now), 0};
    settimeofday(&tv, nullptr);
    logline("clock", "trusted from the RTC, unix %lld", (long long)rtc_now);
  }
  if (rail_ok) {
    panel::begin();
  } else {
    logerror("boot", "no panel rail; the panel is not touched and nothing will paint");
  }
  nvs_ok = store::load(ledger);
  shown_crc = store::shown();
  snprintf(shown_label, sizeof shown_label, "%s", store::label());
  file = static_cast<uint8_t *>(ps_malloc(kFileBytes));
  incoming = static_cast<uint8_t *>(ps_malloc(kFileBytes));
  if (file && incoming) {
    frame = file + kFrameHeaderBytes;
    if (held::load(file, kFileBytes)) {
      held_crc = read_le32(file + 8);
      frame_crc = held_crc;
      source = "held";
      if (frame_crc == shown_crc) snprintf(frame_label, sizeof frame_label, "%s", shown_label);
    } else {
      draw_test_card(file + kFrameHeaderBytes);
      frame_crc = crc32(frame, kFrameBytes);
      source = "card";
      snprintf(frame_label, sizeof frame_label, "%s", kCardLabel);
    }
  } else {
    logerror("boot", "no PSRAM for the %u-byte picture buffers", (unsigned)kFileBytes);
  }
  can_paint = rail_ok && nvs_ok && frame;

  logline("image", "%08x from %s \"%s\", panel shows %08x: %s", (unsigned)frame_crc, source, frame_label,
          (unsigned)shown_crc,
          frame_crc == shown_crc ? "already shown, keepalive only" : "paints when the guard allows");
  logline("boot", "painting %s; first guard check at %llds", can_paint ? "enabled" : "DISABLED",
          (long long)kCheckS);

  net::begin(kHostname, WIFI_SSID, WIFI_PASSWORD, OTA_PASSWORD);
  web::begin(kHostname, snapshot, on_push, incoming, incoming ? kFileBytes : 0);
  mqtt::begin(MQTT_HOST, MQTT_PORT, MQTT_USER, MQTT_PASSWORD, build_stamp(), snapshot);
}

void loop() {
  net::loop();  // before web: OTA starts mDNS, which the web server then advertises on
  web::loop();
  mqtt::loop();

  const uint32_t now = millis();
  if (net::connected()) {
    digitalWrite(kLedPwr, kLedOn);
  } else if (elapsed(now, last_toggle, kBlinkMs)) {
    last_toggle = now;
    led_on = !led_on;
    digitalWrite(kLedPwr, led_on ? kLedOn : kLedOff);
  }

  const int64_t up = uptime_s();
  // Only once NTP has answered: the RTC is corrected from the network, never from itself.
  if (net::ntp_syncs() != rtc_written_syncs) {
    rtc_written_syncs = net::ntp_syncs();
    if (board::write_clock(static_cast<int64_t>(time(nullptr)))) logline("rtc", "set from NTP");
  }

  if (up - last_check_s < kCheckS) return;
  last_check_s = up;

  float t = 0, rh = 0;
  climate_valid = board::read_climate(t, rh);
  if (climate_valid) {
    sensor_c = t;
    sensor_rh = rh;
    climate = room_climate(t, rh);
  } else {
    sensor_failures++;
  }
  const GuardInput in{static_cast<int64_t>(time(nullptr)), up, static_cast<int16_t>(lround(sensor_c)),
                      static_cast<int16_t>(lround(climate.room_c)), climate_valid, frame_crc != shown_crc};
  const Verdict verdict = guard.evaluate(in);
  const Hold hold = guard.hold_state(in);

  const bool changed = !checked || verdict != last_verdict || hold != last_hold;
  checked = true;
  last_in = in;
  last_verdict = verdict;
  last_hold = hold;
  if (changed || up - last_status_s >= kStatusS) {
    last_status_s = up;
    status(in, verdict, hold);
  }

  if (can_paint && verdict == Verdict::Allow && up >= retry_after_s) paint(in, hold);
}
