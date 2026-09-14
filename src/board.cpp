#include "board.h"

#include <Arduino.h>
#include <Wire.h>

#include <cmath>

#include "crc.h"

namespace inkwall::board {
namespace {

constexpr uint8_t kSda = 47;
constexpr uint8_t kScl = 48;
constexpr uint8_t kAxp2101 = 0x34;
constexpr uint8_t kShtc3 = 0x70;

// AXP2101 registers, from XPowersLib.
constexpr uint8_t kRegChipId = 0x03;
constexpr uint8_t kChipId = 0x4A;
constexpr uint8_t kRegLdoEnable = 0x90;
constexpr uint8_t kRegAldo4Volts = 0x95;
constexpr uint8_t kAldo4Bit = 0x08;
constexpr uint8_t kAldo4_3300mV = (3300 - 500) / 100;  // 500 mV base, 100 mV steps

// The vendor subtracts this from every SHTC3 reading: the board warms its own sensor.
constexpr float kSelfHeatingC = 4.0f;

bool read_reg(uint8_t reg, uint8_t &value) {
  Wire.beginTransmission(kAxp2101);
  Wire.write(reg);
  if (Wire.endTransmission(false) != 0) return false;
  if (Wire.requestFrom(kAxp2101, static_cast<uint8_t>(1)) != 1) return false;
  value = Wire.read();
  return true;
}

bool write_reg(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(kAxp2101);
  Wire.write(reg);
  Wire.write(value);
  return Wire.endTransmission() == 0;
}

bool shtc3_command(uint16_t cmd) {
  Wire.beginTransmission(kShtc3);
  Wire.write(cmd >> 8);
  Wire.write(cmd & 0xFF);
  return Wire.endTransmission() == 0;
}

}  // namespace

bool begin() {
  Wire.begin(kSda, kScl);

  uint8_t id = 0, volts = 0, enable = 0;
  if (!read_reg(kRegChipId, id) || id != kChipId) return false;

  // The vendor sets ALDO4's voltage and relies on the rail already being on, but its own sleep
  // path switches it off — so it is switched on here rather than assumed.
  if (!read_reg(kRegAldo4Volts, volts)) return false;
  if (!write_reg(kRegAldo4Volts, (volts & 0xE0) | kAldo4_3300mV)) return false;
  if (!read_reg(kRegLdoEnable, enable)) return false;
  if (!(enable & kAldo4Bit)) {
    if (!write_reg(kRegLdoEnable, enable | kAldo4Bit)) return false;
    delay(100);  // settle before the controller is reset; no figure published, generous
  }
  return true;
}

bool read_temperature(int16_t &celsius) {
  constexpr uint16_t kWake = 0x3517;
  constexpr uint16_t kMeasureTempFirst = 0x7866;
  constexpr uint16_t kSleep = 0xB098;

  if (!shtc3_command(kWake)) return false;
  delay(1);  // datasheet: 240 us
  const bool sent = shtc3_command(kMeasureTempFirst);
  delay(20);  // datasheet: 12.1 ms max, normal mode
  uint8_t b[6];
  const bool got = sent && Wire.requestFrom(kShtc3, static_cast<uint8_t>(6)) == 6;
  if (got) Wire.readBytes(b, 6);
  shtc3_command(kSleep);

  if (!got || crc8_sensirion(b, 2) != b[2]) return false;
  const uint16_t raw = (b[0] << 8) | b[1];
  celsius = static_cast<int16_t>(lround(-45.0f + 175.0f * raw / 65536.0f - kSelfHeatingC));
  return true;
}

}  // namespace inkwall::board
