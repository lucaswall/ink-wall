#pragma once
// The frame as a Home Assistant device, over MQTT with discovery: availability through a
// last-will message, the guard's state and the photo on the glass, and the room's temperature,
// humidity and heat index. Publish only — nothing commands the frame over MQTT; the server's
// authenticated push is its one input (docs/protocol.md has the topics, which are fixed once Home
// Assistant keys on them).

#include <cstdint>

#include "status_json.h"

namespace inkwall::mqtt {

using ReportFn = DeviceStatus (*)();

// An empty host leaves MQTT off. The strings must outlive the program.
void begin(const char *host, uint16_t port, const char *user, const char *password, const char *build,
           ReportFn report);
void loop();

const char *state();            // "connected", "off", or why the last attempt failed
int64_t publish_age_s();        // -1 before the first publish
uint32_t reconnects();          // connections after the first

}  // namespace inkwall::mqtt
