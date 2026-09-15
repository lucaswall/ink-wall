#pragma once
// The frame's own status page: what the guard last decided, the ledger, the network, and the
// recent log, readable from a phone once the frame is on its shelf.
//
// Read-only by design for now. Controls, when they arrive, are POST handlers behind basic auth
// and a same-origin check, and anything that could repaint the panel asks RefreshGuard like
// every other path (RULE 1).

#include "status_json.h"

namespace inkwall::web {

using StatusFn = DeviceStatus (*)();

// Serving starts by itself once WiFi is up, after OTA has started mDNS.
void begin(const char *hostname, StatusFn status);
void loop();

}  // namespace inkwall::web
