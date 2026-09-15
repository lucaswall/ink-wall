#include "mqtt.h"

#include <Arduino.h>
#include <PubSubClient.h>
#include <WiFi.h>

#include <cstdio>
#include <cstring>
#include <ctime>

#include "log.h"
#include "timing.h"

namespace inkwall::mqtt {
namespace {

constexpr const char *kClientId = "ink-wall";
constexpr const char *kAvailability = "inkwall/availability";
constexpr const char *kStateTopic = "inkwall/state";
constexpr const char *kClimateTopic = "inkwall/climate";
constexpr const char *kDiscoveryPrefix = "homeassistant/sensor/ink_wall";

// A broker that is switched off must not cost a blocking connect every few seconds: while one
// blocks, OTA and the web server do not run.
constexpr uint32_t kRetryMinMs = 5000;
constexpr uint32_t kRetryMaxMs = 60000;
constexpr uint16_t kSocketTimeoutS = 2;
// The loop blocks for half a minute on every paint; a 15 s keepalive would drop the session on
// each one and flap availability in Home Assistant.
constexpr uint16_t kKeepaliveS = 60;
constexpr uint16_t kBufferBytes = 1024;

// Climate once a minute is what a room sensor's history needs. State goes out when it changes,
// and at this cadence anyway so signal and uptime stay current.
constexpr uint32_t kClimateMs = 60000;
constexpr uint32_t kStateMs = 300000;

struct Sensor {
  const char *key;
  const char *name;
  const char *topic;
  const char *unit;
  const char *device_class;
  const char *state_class;
  bool diagnostic;
  // Home Assistant only restamps an MQTT sensor on a repeated value when this is set. The climate
  // readings need it: a room at a steady 21.0 °C must still read as alive to a staleness check.
  bool force_update;
};

// Entity ids follow from the device name and these names: sensor.ink_wall_temperature and so on.
constexpr Sensor kSensors[] = {
    {"temperature", "Temperature", kClimateTopic, "°C", "temperature", "measurement", false, true},
    {"humidity", "Humidity", kClimateTopic, "%", "humidity", "measurement", false, true},
    {"heat_index", "Heat index", kClimateTopic, "°C", "temperature", "measurement", false, true},
    {"refreshes", "Refreshes", kStateTopic, nullptr, nullptr, "total_increasing", false, false},
    {"last_refresh", "Last refresh", kStateTopic, nullptr, "timestamp", nullptr, false, false},
    {"verdict", "Guard verdict", kStateTopic, nullptr, nullptr, nullptr, false, false},
    {"hold", "Hold", kStateTopic, nullptr, nullptr, nullptr, false, false},
    {"photo", "Photo", kStateTopic, nullptr, nullptr, nullptr, false, false},
    {"rssi", "WiFi signal", kStateTopic, "dBm", "signal_strength", "measurement", true, false},
    {"uptime", "Uptime", kStateTopic, "s", "duration", nullptr, true, false},
};

WiFiClient g_net;
PubSubClient g_client(g_net);
const char *g_host = "";
uint16_t g_port = 1883;
const char *g_user = "";
const char *g_password = "";
const char *g_build = "";
ReportFn g_report = nullptr;

bool g_attempted = false;
uint32_t g_last_attempt = 0;
uint32_t g_retry_ms = kRetryMinMs;
uint32_t g_connections = 0;
bool g_was_connected = false;
uint32_t g_last_climate = 0;
uint32_t g_last_state = 0;
bool g_published = false;
uint32_t g_last_publish = 0;
char g_state[40] = "off";
char g_state_key[160] = "";

bool publish(const char *topic, const char *payload, bool retained) {
  const bool ok = g_client.publish(topic, payload, retained);
  if (ok) {
    g_published = true;
    g_last_publish = millis();
  } else {
    logerror("mqtt", "publish to %s failed (%u bytes)", topic, (unsigned)strlen(payload));
  }
  return ok;
}

void publish_discovery() {
  char topic[96];
  char payload[kBufferBytes];
  for (const Sensor &s : kSensors) {
    snprintf(topic, sizeof topic, "%s/%s/config", kDiscoveryPrefix, s.key);
    int n = snprintf(payload, sizeof payload,
                     "{\"name\":\"%s\",\"unique_id\":\"ink_wall_%s\",\"has_entity_name\":true,"
                     "\"state_topic\":\"%s\",\"value_template\":\"{{ value_json.%s }}\","
                     "\"availability_topic\":\"%s\"",
                     s.name, s.key, s.topic, s.key, kAvailability);
    if (s.unit) n += snprintf(payload + n, sizeof payload - n, ",\"unit_of_measurement\":\"%s\"", s.unit);
    if (s.device_class) n += snprintf(payload + n, sizeof payload - n, ",\"device_class\":\"%s\"", s.device_class);
    if (s.state_class) n += snprintf(payload + n, sizeof payload - n, ",\"state_class\":\"%s\"", s.state_class);
    if (s.diagnostic) n += snprintf(payload + n, sizeof payload - n, ",\"entity_category\":\"diagnostic\"");
    if (s.force_update) n += snprintf(payload + n, sizeof payload - n, ",\"force_update\":true");
    snprintf(payload + n, sizeof payload - n,
             ",\"device\":{\"identifiers\":[\"ink_wall\"],\"name\":\"ink-wall\",\"manufacturer\":\"Waveshare\","
             "\"model\":\"ESP32-S3-PhotoPainter\",\"sw_version\":\"%s\"}}",
             g_build);
    publish(topic, payload, true);
  }
}

void publish_climate(const DeviceStatus &s) {
  if (!s.climate_valid) return;
  char payload[128];
  snprintf(payload, sizeof payload, "{\"temperature\":%.1f,\"humidity\":%.1f,\"heat_index\":%.1f}",
           static_cast<double>(s.room_temp_c), static_cast<double>(s.room_humidity),
           static_cast<double>(s.heat_index_c));
  publish(kClimateTopic, payload, true);
}

void publish_state(const DeviceStatus &s) {
  char stamp[32] = "";
  if (s.last_refresh_unix > 0) {
    const time_t t = static_cast<time_t>(s.last_refresh_unix);
    tm utc{};
    gmtime_r(&t, &utc);
    strftime(stamp, sizeof stamp, "%Y-%m-%dT%H:%M:%SZ", &utc);
  }
  char payload[512];
  status_json_detail::Writer w(payload, sizeof payload);
  w.num("refreshes", s.odometer);
  w.str("last_refresh", stamp[0] ? stamp : nullptr);
  w.str("verdict", s.verdict);
  w.str("hold", s.hold);
  w.str("photo", s.label);
  w.num("rssi", s.rssi);
  w.num("uptime", s.uptime_s);
  if (w.finish() == 0) {
    logerror("mqtt", "state document did not fit");
    return;
  }
  publish(kStateTopic, payload, true);
}

// What "changed" means for the state: signal and uptime move constantly and ride the cadence.
void state_key(const DeviceStatus &s, char *out, size_t len) {
  snprintf(out, len, "%u|%lld|%s|%s|%s", (unsigned)s.odometer, (long long)s.last_refresh_unix,
           s.verdict ? s.verdict : "", s.hold ? s.hold : "", s.label ? s.label : "");
}

bool connect() {
  g_client.setServer(g_host, g_port);
  g_client.setBufferSize(kBufferBytes);
  g_client.setKeepAlive(kKeepaliveS);
  g_client.setSocketTimeout(kSocketTimeoutS);
  if (!g_client.connect(kClientId, g_user, g_password, kAvailability, 0, true, "offline")) {
    snprintf(g_state, sizeof g_state, "connect failed (state %d)", g_client.state());
    logerror("mqtt", "%s:%u %s, retry in %us", g_host, g_port, g_state, (unsigned)(g_retry_ms / 1000));
    return false;
  }
  g_connections++;
  snprintf(g_state, sizeof g_state, "connected");
  logline("mqtt", "connected to %s:%u%s", g_host, g_port, g_connections > 1 ? " (reconnect)" : "");
  publish(kAvailability, "online", true);
  publish_discovery();
  const DeviceStatus s = g_report();
  publish_state(s);
  publish_climate(s);
  state_key(s, g_state_key, sizeof g_state_key);
  g_last_state = g_last_climate = millis();
  return true;
}

}  // namespace

void begin(const char *host, uint16_t port, const char *user, const char *password, const char *build,
           ReportFn report) {
  g_host = host;
  g_port = port;
  g_user = user;
  g_password = password;
  g_build = build;
  g_report = report;
  snprintf(g_state, sizeof g_state, "%s", host[0] ? "waiting for wifi" : "off");
}

void loop() {
  if (g_host[0] == '\0' || WiFi.status() != WL_CONNECTED) return;

  if (!g_client.connected()) {
    if (g_was_connected) {
      g_was_connected = false;
      snprintf(g_state, sizeof g_state, "lost (state %d)", g_client.state());
      logerror("mqtt", "connection %s", g_state);
    }
    const uint32_t now = millis();
    if (g_attempted && !elapsed(now, g_last_attempt, g_retry_ms)) return;
    g_attempted = true;
    const bool ok = connect();
    // Stamped after the attempt: one that burns its whole timeout must not find the window expired.
    g_last_attempt = millis();
    if (!ok) {
      g_retry_ms = g_retry_ms * 2 >= kRetryMaxMs ? kRetryMaxMs : g_retry_ms * 2;
      return;
    }
    g_retry_ms = kRetryMinMs;
    g_was_connected = true;
  }
  g_client.loop();

  const uint32_t now = millis();
  const bool climate_due = elapsed(now, g_last_climate, kClimateMs);
  const bool state_due = elapsed(now, g_last_state, kStateMs);
  const DeviceStatus s = g_report();
  char key[sizeof g_state_key];
  state_key(s, key, sizeof key);
  if (climate_due) {
    g_last_climate = now;
    publish_climate(s);
  }
  if (state_due || strcmp(key, g_state_key) != 0) {
    g_last_state = now;
    snprintf(g_state_key, sizeof g_state_key, "%s", key);
    publish_state(s);
  }
}

const char *state() { return g_state; }

int64_t publish_age_s() { return g_published ? (millis() - g_last_publish) / 1000 : -1; }

uint32_t reconnects() { return g_connections > 1 ? g_connections - 1 : 0; }

}  // namespace inkwall::mqtt
