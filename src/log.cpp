#include "log.h"

#include <Arduino.h>
#include <esp_timer.h>

#include <cstdarg>
#include <cstdio>

namespace inkwall {
namespace {

LogBuffer lines;
ErrorBuffer faults;

void emit(bool fault, const char *tag, const char *fmt, va_list ap) {
  char body[LOG_LINE_LEN];
  vsnprintf(body, sizeof body, fmt, ap);
  char text[LOG_LINE_LEN + 16];
  snprintf(text, sizeof text, "%-7s %s", tag, body);
  const int64_t ms = esp_timer_get_time() / 1000;
  Serial.printf("[%6lld.%03lld] %s\n", (long long)(ms / 1000), (long long)(ms % 1000), text);
  const uint32_t s = static_cast<uint32_t>(ms / 1000);
  lines.push(s, text);
  if (fault) faults.push(s, text);
}

}  // namespace

void logline(const char *tag, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  emit(false, tag, fmt, ap);
  va_end(ap);
}

void logerror(const char *tag, const char *fmt, ...) {
  va_list ap;
  va_start(ap, fmt);
  emit(true, tag, fmt, ap);
  va_end(ap);
}

const LogBuffer &log_ring() { return lines; }
const ErrorBuffer &error_ring() { return faults; }

}  // namespace inkwall
