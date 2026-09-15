#include "fetch.h"

#include <Arduino.h>
#include <HTTPClient.h>
#include <WiFi.h>

#include <cstdio>

#include "test_card.h"

namespace inkwall::fetch {
namespace {

// Bounded because the loop, and the status page with it, waits on every request.
constexpr uint32_t kConnectTimeoutMs = 5000;
constexpr uint16_t kReadTimeoutMs = 10000;

}  // namespace

Outcome pull(const char *url, uint8_t *buffer, size_t buffer_len, char *etag, size_t etag_len) {
  HTTPClient http;
  http.setConnectTimeout(kConnectTimeoutMs);
  http.setTimeout(kReadTimeoutMs);
  if (!http.begin(url)) return {Result::NetworkError, -1, FrameCheck::Ok, 0};
  static const char *kHeaders[] = {"ETag"};
  http.collectHeaders(kHeaders, 1);
  if (etag[0] != '\0') http.addHeader("If-None-Match", etag);

  const int status = http.GET();
  if (status < 0) {
    http.end();
    return {Result::NetworkError, status, FrameCheck::Ok, 0};
  }
  if (status == HTTP_CODE_NOT_MODIFIED) {
    http.end();
    return {Result::NotModified, status, FrameCheck::Ok, 0};
  }
  if (status != HTTP_CODE_OK) {
    http.end();
    return {Result::HttpError, status, FrameCheck::Ok, 0};
  }

  // Refused before reading: a body of the wrong length can never be a frame for this panel.
  const int size = http.getSize();
  if (size != static_cast<int>(buffer_len)) {
    http.end();
    return {Result::BadFrame, status, FrameCheck::WrongSize, 0};
  }
  NetworkClient *stream = http.getStreamPtr();
  size_t got = 0;
  const uint32_t start = millis();
  while (got < buffer_len && http.connected() && millis() - start < kReadTimeoutMs) {
    const size_t n = stream->readBytes(buffer + got, buffer_len - got);
    if (n == 0) delay(1);
    got += n;
  }
  const String tag = http.header("ETag");
  http.end();

  const FrameView view = check_frame(buffer, got, kPanelW, kPanelH);
  if (view.check != FrameCheck::Ok) return {Result::BadFrame, status, view.check, 0};
  snprintf(etag, etag_len, "%s", tag.c_str());
  return {Result::NewFrame, status, FrameCheck::Ok, view.crc};
}

const char *result_name(Result r) {
  switch (r) {
    case Result::NewFrame:     return "new frame";
    case Result::NotModified:  return "not modified";
    case Result::NetworkError: return "network error";
    case Result::HttpError:    return "HTTP error";
    case Result::BadFrame:     return "bad frame";
  }
  return "?";
}

}  // namespace inkwall::fetch
