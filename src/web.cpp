#include "web.h"

#include <Arduino.h>
#include <ESPmDNS.h>
#include <WebServer.h>
#include <WiFi.h>

#include "log.h"
#include "page.h"

namespace inkwall::web {
namespace {

// The synchronous server from the core: the documents are a few kilobytes, and the loop already
// blocks for half a minute on every paint, during which the page simply waits.
WebServer server(80);
const char *g_hostname = "";
StatusFn g_status = nullptr;
bool g_started = false;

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

void start() {
  server.on("/", HTTP_GET, [] {
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "text/html; charset=utf-8", PAGE_HTML);
  });
  server.on("/api/status", HTTP_GET, [] {
    char body[1024];
    if (write_status_json(g_status(), body, sizeof body) == 0) {
      logerror("web", "status document did not fit");
      server.send(500, "text/plain", "status document too large\n");
      return;
    }
    server.sendHeader("Cache-Control", "no-store");
    server.send(200, "application/json", body);
  });
  server.on("/log", HTTP_GET, [] { send_ring(log_ring()); });
  server.on("/errors", HTTP_GET, [] { send_ring(error_ring()); });
  server.onNotFound([] { server.send(404, "text/plain", "not found\n"); });
  server.begin();
  MDNS.addService("http", "tcp", 80);
  g_started = true;
  logline("web", "http://%s.local/", g_hostname);
}

}  // namespace

void begin(const char *hostname, StatusFn status) {
  g_hostname = hostname;
  g_status = status;
}

void loop() {
  if (!g_started) {
    if (WiFi.status() == WL_CONNECTED) start();
    return;
  }
  server.handleClient();
}

}  // namespace inkwall::web
