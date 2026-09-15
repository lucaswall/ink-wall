// The frame's firmware: the guardian, the NVS ledger and the panel; the picture pulled from the
// server, held in flash for the keepalive, with the test card as the fallback; WiFi, OTA, the wall
// clock (NTP, kept in the RTC) and a read-only status page. Every refresh — first light, a new
// picture, the keepalive — goes through RefreshGuard.
//
// RULE 1's invariant, as this image keeps it: a reflash never repaints what the panel already
// shows. The CRC of the painted frame lives beside the ledger, so a boot whose card is already
// on the glass waits for the keepalive and spends nothing. That holds for OTA as much as USB.

#include <Arduino.h>
#include <esp_chip_info.h>
#include <esp_core_dump.h>
#include <esp_system.h>

#include <sys/time.h>

#include <cstring>
#include <ctime>

#include "board.h"
#include "build_info.h"
#include "crc.h"
#include "fetch.h"
#include "frame_file.h"
#include "held.h"
#include "ledger_store.h"
#include "log.h"
#include "net.h"
#include "panel.h"
#include "pull_schedule.h"
#include "refresh_guard.h"
#include "secrets.h"
#include "test_card.h"
#include "timing.h"
#include "web.h"

using namespace inkwall;

// The name on DHCP and mDNS: http://ink-wall.local/ and `make ota OTA_HOST=ink-wall.local`.
static constexpr char kHostname[] = "ink-wall";

// ACT, the green LED next to the panel connector. The red one is the power indicator.
static constexpr uint8_t kLedAct = 42;
static constexpr uint32_t kBlinkMs = 500;
// Fine enough to meet the settle window and the floor within a check, coarse enough that the
// SHTC3 does not warm itself.
static constexpr int64_t kCheckS = 30;
// A capture that starts after the banner still sees the whole state within a minute.
static constexpr int64_t kStatusS = 60;

static constexpr size_t kFileBytes = kFrameHeaderBytes + kFrameBytes;

static RefreshLedger ledger;
static RefreshGuard guard(ledger);
// The picture as an IWF1 file (header + packed frame); `frame` points at its packed part.
static uint8_t *file = nullptr;
// A pull lands here first, so a failed or bad download never touches the picture.
static uint8_t *incoming = nullptr;
static const uint8_t *frame = nullptr;
static const char *source = "none";
static uint32_t held_crc = 0;
static PullSchedule puller;
static char etag[48] = "";
static const char *last_pull = nullptr;
static uint32_t rtc_written_syncs = 0;
static uint32_t frame_crc = 0;
static uint32_t shown_crc = 0;
static bool rail_ok = false;
static bool nvs_ok = false;
static bool can_paint = false;

static uint8_t failures = 0;
static int64_t retry_after_s = 0;
static int64_t last_check_s = 0;
static int64_t last_status_s = 0;
// The last check, kept for the status page: re-reading the sensor per request would warm it.
static bool checked = false;
static GuardInput last_in{};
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
          "%s, hold %s, since last %llds, %d C%s, odometer %u, day %u%s, image %08x (%s) %s, "
          "painting %s (rail %s, nvs %s, frame %s)%s, wifi %s, clock %s, heap %u",
          verdict_name(verdict), hold_name(hold), (long long)guard.since_last(in), in.temp_c,
          in.temp_valid ? "" : " (NO READING)", (unsigned)ledger.odometer, ledger.day_count,
          ledger.locked_out ? " LOCKED OUT" : "", (unsigned)frame_crc, source,
          in.content_changed ? "NOT on glass" : "on glass", can_paint ? "enabled" : "DISABLED",
          rail_ok ? "ok" : "FAIL", nvs_ok ? "ok" : "FAIL", frame ? "ok" : "FAIL", retry,
          net::connected() ? "up" : "down", net::clock_trusted() ? "trusted" : "unset",
          (unsigned)ESP.getFreeHeap());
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
  if (checked) {
    s.verdict = verdict_name(last_verdict);
    s.hold = hold_name(last_hold);
    s.since_last_s = guard.since_last(last_in) + (s.uptime_s - last_in.uptime_s);
    s.temp_c = last_in.temp_c;
    s.temp_valid = last_in.temp_valid;
  }
  s.odometer = ledger.odometer;
  s.day_count = ledger.day_count;
  s.locked = ledger.locked_out;
  s.card_crc = frame_crc;
  s.shown_crc = shown_crc;
  s.painting_enabled = can_paint;
  s.retry_in_s = retry_after_s > s.uptime_s ? retry_after_s - s.uptime_s : 0;
  s.errors = error_ring().count();
  s.source = source;
  s.last_pull = last_pull;
  s.pull_failures = puller.failures();
  s.held_crc = held_crc;
  return s;
}

static void paint(const GuardInput &in, Hold hold) {
  const uint32_t start = millis();
  logline("paint", "start: odometer %u, content %s, hold %s, %d C", (unsigned)ledger.odometer,
          in.content_changed ? "changed" : "unchanged (keepalive)", hold_name(hold), in.temp_c);
  digitalWrite(kLedAct, HIGH);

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
  shown_crc = frame_crc;
  store::set_shown(frame_crc);
}

static void pull(int64_t up) {
  const fetch::Outcome o = fetch::pull(IMAGE_URL, incoming, kFileBytes, etag, sizeof etag);
  last_pull = fetch::result_name(o.result);
  switch (o.result) {
    case fetch::Result::NewFrame:
      puller.success(up);
      memcpy(file, incoming, kFileBytes);
      frame_crc = o.crc;
      source = "server";
      logline("pull", "new frame %08x, %s", (unsigned)o.crc,
              frame_crc == shown_crc ? "already on the glass" : "offered to the guard");
      break;
    case fetch::Result::NotModified:
      puller.success(up);
      logline("pull", "not modified");
      break;
    default:
      puller.failure(up);
      logerror("pull", "%s (http %d%s%s), retry in %llds", last_pull, o.http_status,
               o.result == fetch::Result::BadFrame ? ", " : "",
               o.result == fetch::Result::BadFrame ? frame_check_name(o.check) : "",
               (long long)(puller.next_s() - up));
      break;
  }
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
  file = static_cast<uint8_t *>(ps_malloc(kFileBytes));
  incoming = static_cast<uint8_t *>(ps_malloc(kFileBytes));
  if (file && incoming) {
    frame = file + kFrameHeaderBytes;
    if (held::load(file, kFileBytes)) {
      held_crc = read_le32(file + 8);
      frame_crc = held_crc;
      source = "held";
      // The server's ETag is the payload CRC, so a pull of the same picture is a 304.
      snprintf(etag, sizeof etag, "\"%08x\"", (unsigned)held_crc);
    } else {
      draw_test_card(file + kFrameHeaderBytes);
      frame_crc = crc32(frame, kFrameBytes);
      source = "card";
    }
  } else {
    logerror("boot", "no PSRAM for the %u-byte picture buffers", (unsigned)kFileBytes);
  }
  can_paint = rail_ok && nvs_ok && frame;

  logline("image", "%08x from %s, panel shows %08x: %s", (unsigned)frame_crc, source,
          (unsigned)shown_crc,
          frame_crc == shown_crc ? "already shown, keepalive only" : "paints when the guard allows");
  logline("boot", "painting %s; first guard check at %llds", can_paint ? "enabled" : "DISABLED",
          (long long)kCheckS);

  net::begin(kHostname, WIFI_SSID, WIFI_PASSWORD, OTA_PASSWORD);
  web::begin(kHostname, snapshot);
}

void loop() {
  net::loop();  // before web: OTA starts mDNS, which the web server then advertises on
  web::loop();

  const uint32_t now = millis();
  if (elapsed(now, last_toggle, kBlinkMs)) {
    last_toggle = now;
    led_on = !led_on;
    digitalWrite(kLedAct, led_on ? HIGH : LOW);
  }

  const int64_t up = uptime_s();
  // Only once NTP has answered: the RTC is corrected from the network, never from itself.
  if (net::ntp_syncs() != rtc_written_syncs) {
    rtc_written_syncs = net::ntp_syncs();
    if (board::write_clock(static_cast<int64_t>(time(nullptr)))) logline("rtc", "set from NTP");
  }
  if (frame && net::connected() && puller.due(up)) pull(up);

  if (up - last_check_s < kCheckS) return;
  last_check_s = up;

  int16_t temp = 0;
  const bool temp_valid = board::read_temperature(temp);
  const GuardInput in{static_cast<int64_t>(time(nullptr)), up, temp, temp_valid,
                      frame_crc != shown_crc};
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
