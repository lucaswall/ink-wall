#include "web.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>

#include <cstring>

#include "log.h"
#include "page.h"

namespace inkwall::web {
namespace {

// The synchronous server from the core: the documents are a few kilobytes, and the loop already
// blocks for half a minute on every paint, during which requests simply wait.
WebServer server(80);
const char *g_hostname = "";
StatusFn g_status = nullptr;
PushFn g_push = nullptr;
uint8_t *g_buffer = nullptr;
size_t g_buffer_len = 0;
size_t g_received = 0;
bool g_overflowed = false;
bool g_started = false;

const char *kCollected[] = {"Authorization", "X-Frame-Label"};

template <uint8_t Lines>
void send_ring(const LogRing<Lines> &ring) {
  server.sendHeader("Cache-Control", "no-store");
  server.setContentLength(CONTENT_LENGTH_UNKNOWN);
  server.send(200, "text/plain; charset=utf-8", "");
  char line[LOG_LINE_LEN + 32];
  for (uint8_t i = 0; i < ring.count(); i++) {
    ring.render(i, line, sizeof line);
    server.sendContent(line);
    server.sendContent("\n");
  }
  server.sendContent("");
}

// The body arrives in chunks as the core reads it, straight into the upload buffer: a 192 KB
// frame never passes through a String on the heap. Only a non-form content type reaches here, so
// the sender uses application/octet-stream.
void receive_body() {
  HTTPRaw &raw = server.raw();
  switch (raw.status) {
    case RAW_START:
      g_received = 0;
      g_overflowed = g_buffer == nullptr;
      break;
    case RAW_WRITE:
      if (g_overflowed || g_received + raw.currentSize > g_buffer_len) {
        g_overflowed = true;
      } else {
        memcpy(g_buffer + g_received, raw.buf, raw.currentSize);
        g_received += raw.currentSize;
      }
      break;
    default:
      break;
  }
}

void accept_frame() {
  char reply[320];
  const int code = g_push(server.header("Authorization").c_str(), server.header("X-Frame-Label").c_str(),
                          server.client().remoteIP().toString().c_str(), g_received, g_overflowed, reply,
                          sizeof reply);
  g_received = 0;
  g_overflowed = false;
  server.sendHeader("Cache-Control", "no-store");
  server.send(code, "application/json", reply);
}

void start() {
  server.collectHeaders(kCollected, sizeof kCollected / sizeof kCollected[0]);
  server.on("/", HTTP_GET, [] {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "text/html; charset=utf-8", PAGE_HTML);
  });
  server.on("/api/status", HTTP_GET, [] {
    char body[2048];
    if (write_status_json(g_status(), body, sizeof body) == 0) {
      logerror("web", "status document did not fit");
      server.send(500, "text/plain", "status document too large\n");
      return;
    }
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", body);
  });
  server.on("/frame", HTTP_PUT, accept_frame, receive_body);
  server.on("/log", HTTP_GET, [] { send_ring(log_ring()); });
  server.on("/errors", HTTP_GET, [] { send_ring(error_ring()); });
  server.onNotFound([] { server.send(404, "text/plain", "not found\n"); });
  server.begin();
  MDNS.addService("http", "tcp", 80);
  g_started = true;
  logline("web", "http://%s.local/", g_hostname);
}

}  // namespace

void begin(const char *hostname, StatusFn status, PushFn push, uint8_t *buffer, size_t buffer_len) {
  g_hostname = hostname;
  g_status = status;
  g_push = push;
  g_buffer = buffer;
  g_buffer_len = buffer_len;
}

void loop() {
  if (!g_started) {
    if (WiFi.status() == WL_CONNECTED) start();
    return;
  }
  server.handleClient();
}

}  // namespace inkwall::web
