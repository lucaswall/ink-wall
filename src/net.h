#pragma once
// WiFi, OTA and the wall clock together: OTA and NTP both need the link, and splitting them
// would put that ordering across a module boundary for no gain.

#include <cstdint>

namespace inkwall::net {

// hostname names the frame on DHCP and mDNS (<hostname>.local) and must outlive the program.
void begin(const char *hostname, const char *ssid, const char *password, const char *ota_password);
void loop();

bool connected();
int32_t rssi();
const char *ip();  // "" while down
// Set by NTP. Until then the guard counts in uptime; see RefreshGuard::since_last.
bool clock_trusted();
// Increments on every NTP answer, so the caller can copy fresh network time into the RTC.
uint32_t ntp_syncs();

}  // namespace inkwall::net
