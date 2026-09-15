#include "net.h"

#include <Arduino.h>
#include <ArduinoOTA.h>
#include <WiFi.h>
#include <esp_sntp.h>

#include <atomic>
#include <ctime>

#include "log.h"
#include "refresh_ledger.h"

namespace inkwall::net {
namespace {

// UTC throughout: the guard and the ledger work in unix seconds and nothing shows local time.
constexpr const char *kNtpPrimary = "pool.ntp.org";
constexpr const char *kNtpSecondary = "time.google.com";

const char *g_hostname = "";
const char *g_ota_password = "";
bool g_ota_ready = false;
bool g_was_up = false;
uint32_t g_logged_syncs = 0;
char g_ip[16] = "";
// Written from the SNTP task.
std::atomic<uint32_t> g_ntp_syncs{0};

void arm_ota() {
  ArduinoOTA.setHostname(g_hostname);
  ArduinoOTA.setPassword(g_ota_password);
  // The transfer runs inside ArduinoOTA.handle() on the loop task, so it can never overlap a
  // paint, which also holds the loop; and the reboot after it paints nothing on its own.
  ArduinoOTA.onStart([] { logline("ota", "start"); });
  ArduinoOTA.onEnd([] { logline("ota", "done, rebooting"); });
  ArduinoOTA.onError([](ota_error_t e) { logerror("ota", "error %u", static_cast<unsigned>(e)); });
  ArduinoOTA.begin();  // also starts mDNS as <hostname>.local
  g_ota_ready = true;
  logline("ota", "ready at %s.local", g_hostname);
}

}  // namespace

void begin(const char *hostname, const char *ssid, const char *password, const char *ota_password) {
  g_hostname = hostname;
  g_ota_password = ota_password;
  // Credentials come from secrets.h. Persisting them would rewrite the NVS partition the refresh
  // ledger lives in on every boot, for nothing.
  WiFi.persistent(false);
  WiFi.setHostname(hostname);  // before mode(): the core applies it when the interface starts
  WiFi.mode(WIFI_STA);
  WiFi.setAutoReconnect(true);
  WiFi.begin(ssid, password);
  sntp_set_time_sync_notification_cb([](struct timeval *) { g_ntp_syncs++; });
  configTime(0, 0, kNtpPrimary, kNtpSecondary);  // SNTP starts with the link and keeps re-syncing
  logline("wifi", "connecting as %s", hostname);
}

void loop() {
  const bool up = connected();
  if (up != g_was_up) {
    g_was_up = up;
    if (up) {
      snprintf(g_ip, sizeof g_ip, "%s", WiFi.localIP().toString().c_str());
      logline("wifi", "up, ip %s, rssi %d dBm", g_ip, static_cast<int>(WiFi.RSSI()));
    } else {
      g_ip[0] = '\0';
      // Nothing to tear down: the station reconnects on its own, and mDNS and the OTA listener
      // come back with the association.
      logerror("wifi", "lost, reconnecting");
    }
  }
  if (up && !g_ota_ready) arm_ota();
  if (g_ota_ready) ArduinoOTA.handle();

  const uint32_t syncs = ntp_syncs();
  if (syncs != g_logged_syncs) {
    if (g_logged_syncs == 0) logline("clock", "NTP answered, unix %lld", static_cast<long long>(time(nullptr)));
    g_logged_syncs = syncs;
  }
}

bool connected() { return WiFi.status() == WL_CONNECTED; }

// RSSI reads as a positive nonsense value while unassociated.
int32_t rssi() { return connected() ? WiFi.RSSI() : 0; }

const char *ip() { return g_ip; }

bool clock_trusted() { return static_cast<int64_t>(time(nullptr)) >= kEpochSane; }

uint32_t ntp_syncs() { return g_ntp_syncs.load(); }

}  // namespace inkwall::net
