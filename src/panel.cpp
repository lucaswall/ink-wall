#include "panel.h"

#include <Arduino.h>
#include <SPI.h>

#include <initializer_list>

#include "test_card.h"

namespace inkwall::panel {
namespace {

constexpr uint8_t kDc = 8;
constexpr uint8_t kCs = 9;
constexpr uint8_t kSck = 10;
constexpr uint8_t kMosi = 11;
constexpr uint8_t kRst = 12;
constexpr uint8_t kBusy = 13;

// The vendor driver's rate on this board.
const SPISettings kSpi(40000000, MSBFIRST, SPI_MODE0);
// A refresh takes ~25 s. Past 90 s the panel is stuck, not slow — docs/epaper.md.
constexpr uint32_t kBusyTimeoutMs = 90000;

SPIClass spi(HSPI);  // SPI3, as the vendor wires it

void transfer(bool is_data, const uint8_t *bytes, size_t n) {
  digitalWrite(kDc, is_data ? HIGH : LOW);
  spi.beginTransaction(kSpi);
  digitalWrite(kCs, LOW);
  spi.writeBytes(bytes, n);
  digitalWrite(kCs, HIGH);
  spi.endTransaction();
}

void send(uint8_t cmd, std::initializer_list<uint8_t> args = {}) {
  transfer(false, &cmd, 1);
  if (args.size()) transfer(true, args.begin(), args.size());
}

// BUSY is low while the controller works. The vendor waits on it forever.
bool wait_idle() {
  const uint32_t start = millis();
  while (digitalRead(kBusy) == LOW) {
    if (millis() - start >= kBusyTimeoutMs) return false;
    delay(10);
  }
  return true;
}

// Vendor timings.
void reset() {
  digitalWrite(kRst, HIGH);
  delay(50);
  digitalWrite(kRst, LOW);
  delay(20);
  digitalWrite(kRst, HIGH);
  delay(50);
}

// 0xA5 is the check code the controller requires, from Waveshare's epd7in3e driver; the
// PhotoPainter firmware never sends 0x07 at all. Only a hardware reset wakes it.
void deep_sleep() { send(0x07, {0xA5}); }

void power_off() {
  send(0x02, {0x00});
  wait_idle();
}

}  // namespace

void begin() {
  pinMode(kDc, OUTPUT);
  pinMode(kCs, OUTPUT);
  pinMode(kRst, OUTPUT);
  pinMode(kBusy, INPUT_PULLUP);
  digitalWrite(kCs, HIGH);
  spi.begin(kSck, -1, kMosi, -1);

  reset();
  wait_idle();
  deep_sleep();
}

bool load(const uint8_t *frame) {
  reset();
  if (!wait_idle()) return false;
  delay(50);

  // The vendor sequence verbatim, register by register in docs/epaper.md. It powers on at the
  // end of init and again before refreshing; kept, because first light is the wrong moment to
  // find out the second one is not enough.
  send(0xAA, {0x49, 0x55, 0x20, 0x08, 0x09, 0x18});
  send(0x01, {0x3F});
  send(0x00, {0x5F, 0x69});
  send(0x03, {0x00, 0x54, 0x00, 0x44});
  send(0x05, {0x40, 0x1F, 0x1F, 0x2C});
  send(0x06, {0x6F, 0x1F, 0x17, 0x49});
  send(0x08, {0x6F, 0x1F, 0x1F, 0x22});
  send(0x30, {0x03});
  send(0x50, {0x3F});
  send(0x60, {0x02, 0x00});
  send(0x61, {0x03, 0x20, 0x01, 0xE0});
  send(0x84, {0x01});
  send(0xE3, {0x2F});
  send(0x04);
  if (!wait_idle()) return false;

  send(0x10);
  transfer(true, frame, kFrameBytes);
  return true;
}

bool refresh() {
  send(0x04);
  bool ok = wait_idle();
  if (ok) {
    send(0x06, {0x6F, 0x1F, 0x17, 0x49});  // repeated by the vendor for no stated reason
    send(0x12, {0x00});
    ok = wait_idle();
  }
  power_off();
  deep_sleep();
  return ok;
}

void sleep() {
  power_off();
  deep_sleep();
}

}  // namespace inkwall::panel
