#pragma once
// One console line per event, prefixed with uptime and a subsystem tag. Every line also lands
// in a ring the status page serves, because once the frame is on a shelf the USB console is out
// of reach. Faults go to a second, shorter ring too, so one from hours ago is not evicted by
// routine lines.

#include "log_buffer.h"

namespace inkwall {

void logline(const char *tag, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void logerror(const char *tag, const char *fmt, ...) __attribute__((format(printf, 2, 3)));

const LogBuffer &log_ring();
const ErrorBuffer &error_ring();

}  // namespace inkwall
