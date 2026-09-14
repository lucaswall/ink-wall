#pragma once
// One console line per event, prefixed with uptime so a capture lines up with the guard's own
// clock, and tagged so a long capture can be grepped by subsystem.

#include <Arduino.h>
#include <esp_timer.h>

#include <cstdarg>
#include <cstdio>

namespace inkwall {

__attribute__((format(printf, 2, 3)))
inline void logline(const char *tag, const char *fmt, ...) {
  char text[384];
  va_list ap;
  va_start(ap, fmt);
  vsnprintf(text, sizeof text, fmt, ap);
  va_end(ap);
  const int64_t ms = esp_timer_get_time() / 1000;
  Serial.printf("[%6lld.%03lld] %-7s %s\n", (long long)(ms / 1000), (long long)(ms % 1000), tag,
                text);
}

}  // namespace inkwall
