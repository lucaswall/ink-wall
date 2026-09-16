#include "board.h"

#include <Arduino.h>
#include <Wire.h>


#include "crc.h"
#include "log.h"
#include "rtc_time.h"

namespace inkwall::board {
namespace {

constexpr uint8_t kSda = 47;
constexpr uint8_t kScl = 48;
constexpr uint8_t kAxp2101 = 0x34;
constexpr uint8_t kShtc3 = 0x70;
constexpr uint8_t kPcf85063 = 0x51;
constexpr uint8_t kRtcTimeRegister = 0x04;  // seconds, then minutes ... years

// AXP2101 registers, from XPowersLib.
constexpr uint8_t kRegChipId = 0x03;
constexpr uint8_t kChipId = 0x4A;
constexpr uint8_t kRegLdoEnable = 0x90;
constexpr uint8_t kRegAldo4Volts = 0x95;
constexpr uint8_t kAldo4Bit = 0x08;
constexpr uint8_t kAldo4_3300mV = (3300 - 500) / 100;  // 500 mV base, 100 mV steps

// SHTC3 commands and ID check, from the Sensirion datasheet.
constexpr uint16_t kShtc3ReadId = 0xEFC8;
constexpr uint16_t kShtc3Wake = 0x3517;
constexpr uint16_t kShtc3MeasureTempFirst = 0x7866;
constexpr uint16_t kShtc3Sleep = 0xB098;
constexpr uint16_t kShtc3IdMask = 0x083F;
constexpr uint16_t kShtc3IdValue = 0x0807;

// Wire's endTransmission codes: 2 address NACK, 3 data NACK, 4 other, 5 timeout.
uint8_t probe(uint8_t addr) {
  Wire.beginTransmission(addr);
  return Wire.endTransmission();
}

bool read_reg(uint8_t reg, uint8_t &value) {
  Wire.beginTransmission(kAxp2101);
  Wire.write(reg);
  const uint8_t err = Wire.endTransmission(false);
  if (err != 0 || Wire.requestFrom(kAxp2101, static_cast<uint8_t>(1)) != 1) {
    logline("pmic", "read reg 0x%02x failed, i2c error %u", reg, err);
    return false;
  }
  value = Wire.read();
  return true;
}

bool write_reg(uint8_t reg, uint8_t value) {
  Wire.beginTransmission(kAxp2101);
  Wire.write(reg);
  Wire.write(value);
  const uint8_t err = Wire.endTransmission();
  if (err != 0) logline("pmic", "write reg 0x%02x = 0x%02x failed, i2c error %u", reg, value, err);
  return err == 0;
}

uint8_t shtc3_command(uint16_t cmd) {
  Wire.beginTransmission(kShtc3);
  Wire.write(cmd >> 8);
  Wire.write(cmd & 0xFF);
  return Wire.endTransmission();
}

// Reads `n` bytes answering `cmd`, as 2-byte words each followed by its CRC. `what` names the
// failing step in the log.
bool shtc3_query(uint16_t cmd, uint32_t wait_ms, uint8_t *b, uint8_t n, const char *what) {
  uint8_t err = shtc3_command(kShtc3Wake);
  if (err != 0) {
    logline("shtc3", "%s: wake failed, i2c error %u", what, err);
    return false;
  }
  delay(1);  // datasheet: 240 us
  err = shtc3_command(cmd);
  bool ok = err == 0;
  if (!ok) logline("shtc3", "%s: command 0x%04x failed, i2c error %u", what, cmd, err);
  delay(wait_ms);
  if (ok) {
    const uint8_t got = Wire.requestFrom(kShtc3, n);
    ok = got == n;
    if (ok) {
      Wire.readBytes(b, n);
    } else {
      logline("shtc3", "%s: read %u of %u bytes", what, got, n);
    }
  }
  shtc3_command(kShtc3Sleep);
  for (uint8_t i = 0; ok && i + 3 <= n; i += 3) {
    const uint8_t crc = crc8_sensirion(b + i, 2);
    if (crc != b[i + 2]) {
      logline("shtc3", "%s: CRC mismatch on word %u, got 0x%02x want 0x%02x", what, i / 3,
              b[i + 2], crc);
      ok = false;
    }
  }
  return ok;
}

}  // namespace

bool begin() {
  Wire.begin(kSda, kScl);

  static constexpr struct { uint8_t addr; const char *name; } kExpected[] = {
      {0x18, "ES8311"}, {0x34, "AXP2101"}, {0x40, "ES7210"}, {0x51, "PCF85063"}, {0x70, "SHTC3"},
  };
  for (const auto &dev : kExpected) {
    const uint8_t err = probe(dev.addr);
    logline("i2c", "0x%02x %-8s %s (%u)", dev.addr, dev.name, err == 0 ? "present" : "ABSENT", err);
  }

  uint8_t id[3];
  if (shtc3_query(kShtc3ReadId, 1, id, 3, "id")) {
    const uint16_t word = (id[0] << 8) | id[1];
    logline("shtc3", "id 0x%04x %s", word,
            (word & kShtc3IdMask) == kShtc3IdValue ? "ok" : "UNEXPECTED — not an SHTC3?");
  }

  uint8_t chip = 0, volts = 0, enable = 0;
  if (!read_reg(kRegChipId, chip)) return false;
  if (chip != kChipId) {
    logline("pmic", "chip id 0x%02x, want 0x%02x — not an AXP2101, panel rail untouched", chip,
            kChipId);
    return false;
  }

  // The vendor sets ALDO4's voltage and relies on the rail already being on, but its own sleep
  // path switches it off — so it is switched on here rather than assumed.
  if (!read_reg(kRegAldo4Volts, volts)) return false;
  const uint8_t volts_new = (volts & 0xE0) | kAldo4_3300mV;
  if (!write_reg(kRegAldo4Volts, volts_new)) return false;
  if (!read_reg(kRegLdoEnable, enable)) return false;
  const bool was_on = enable & kAldo4Bit;
  if (!was_on) {
    if (!write_reg(kRegLdoEnable, enable | kAldo4Bit)) return false;
    delay(100);  // settle before the controller is reset; no figure published, generous
  }
  logline("pmic", "AXP2101 ok; ALDO4 volts reg 0x%02x -> 0x%02x (%u mV), enable reg 0x%02x, rail %s",
          volts, volts_new, 500 + 100 * (volts & 0x1F), enable,
          was_on ? "was already on" : "switched ON");
  return true;
}

bool read_climate(float &celsius, float &humidity) {
  uint8_t b[6];
  // Datasheet: 12.1 ms max for a normal-mode measurement. Temperature word first, then humidity.
  // The measure command occasionally fails with a transient I2C error; one retry recovers it.
  if (!shtc3_query(kShtc3MeasureTempFirst, 20, b, 6, "measure") &&
      !shtc3_query(kShtc3MeasureTempFirst, 20, b, 6, "measure retry")) {
    return false;
  }
  const uint16_t t = (b[0] << 8) | b[1];
  const uint16_t rh = (b[3] << 8) | b[4];
  celsius = -45.0f + 175.0f * t / 65536.0f;
  humidity = 100.0f * rh / 65536.0f;
  return true;
}

bool read_clock(int64_t &unix_s) {
  Wire.beginTransmission(kPcf85063);
  Wire.write(kRtcTimeRegister);
  const uint8_t err = Wire.endTransmission(false);
  RtcRegisters r{};
  if (err != 0 || Wire.requestFrom(kPcf85063, static_cast<uint8_t>(sizeof r.b)) != sizeof r.b) {
    logline("rtc", "read failed, i2c error %u", err);
    return false;
  }
  Wire.readBytes(r.b, sizeof r.b);
  if (!decode_rtc(r, unix_s)) {
    logline("rtc", "no trustworthy time held%s", (r.b[0] & kRtcOscillatorStopped) ? " (it lost power)" : "");
    return false;
  }
  return true;
}

bool write_clock(int64_t unix_s) {
  const RtcRegisters r = encode_rtc(unix_s);
  Wire.beginTransmission(kPcf85063);
  Wire.write(kRtcTimeRegister);
  Wire.write(r.b, sizeof r.b);
  const uint8_t err = Wire.endTransmission();
  if (err != 0) logerror("rtc", "write failed, i2c error %u", err);
  return err == 0;
}

}  // namespace inkwall::board
