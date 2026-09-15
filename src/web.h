#pragma once
// The frame's own web server: the read-only status page, and `PUT /frame`, the one way a picture
// reaches the frame (docs/protocol.md). A pushed frame is only an offer: whether it reaches the
// glass is RefreshGuard's call, as for every other path.

#include <cstddef>
#include <cstdint>

#include "status_json.h"

namespace inkwall::web {

using StatusFn = DeviceStatus (*)();

// Called once an upload's body is in; answers with an HTTP status and a JSON body written into
// reply. authorization and label are the request headers ("" when absent), from the sender's IP.
using PushFn = int (*)(const char *authorization, const char *label, const char *from, size_t len,
                       bool overflowed, char *reply, size_t reply_len);

// Serving starts by itself once WiFi is up, after OTA has started mDNS. Uploads land in buffer,
// buffer_len bytes, and a body longer than that is refused whole.
void begin(const char *hostname, StatusFn status, PushFn push, uint8_t *buffer, size_t buffer_len);
void loop();

}  // namespace inkwall::web
