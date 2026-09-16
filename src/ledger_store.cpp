#include "ledger_store.h"

#include <Preferences.h>

#include "log.h"

namespace inkwall::store {
namespace {

Preferences nvs;
bool open = false;

}  // namespace

bool load(RefreshLedger &ledger) {
  open = nvs.begin("ledger", false);
  if (!open) {
    logline("ledger", "NVS namespace would not open");
    return false;
  }
  ledger.odometer = nvs.getUInt("odometer", 0);
  ledger.last_refresh_unix = nvs.getLong64("last_unix", 0);
  ledger.last_refresh_trusted = nvs.getBool("last_trusted", false);
  ledger.day_window_start = nvs.getLong64("day_start", 0);
  ledger.day_count = nvs.getUShort("day_count", 0);
  ledger.locked_out = nvs.getBool("locked", false);
  ledger.early_refreshes = nvs.getUChar("early", 0);
  logline("ledger",
          "loaded: odometer %u, last_unix %lld (%s), day_start %lld, day_count %u, locked %s, "
          "early streak %u, %u entries free",
          (unsigned)ledger.odometer, (long long)ledger.last_refresh_unix,
          ledger.last_refresh_trusted ? "trusted" : "not trusted",
          (long long)ledger.day_window_start, ledger.day_count, ledger.locked_out ? "YES" : "no",
          ledger.early_refreshes, (unsigned)nvs.freeEntries());
  return true;
}

bool save(const RefreshLedger &ledger) {
  if (!open) return false;
  const uint32_t stored = nvs.getUInt("odometer", 0);
  if (stored > ledger.odometer) {
    logline("ledger", "REFUSED: stored odometer %u is ahead of %u", (unsigned)stored,
            (unsigned)ledger.odometer);
    return false;
  }
  const bool ok = nvs.putUInt("odometer", ledger.odometer) &&
                  nvs.putLong64("last_unix", ledger.last_refresh_unix) &&
                  nvs.putBool("last_trusted", ledger.last_refresh_trusted) &&
                  nvs.putLong64("day_start", ledger.day_window_start) &&
                  nvs.putUShort("day_count", ledger.day_count) &&
                  nvs.putBool("locked", ledger.locked_out) &&
                  nvs.putUChar("early", ledger.early_refreshes);
  logline("ledger", "%s: odometer %u, day_count %u, locked %s, early streak %u",
          ok ? "saved" : "WRITE FAILED", (unsigned)ledger.odometer, ledger.day_count,
          ledger.locked_out ? "YES" : "no", ledger.early_refreshes);
  return ok;
}

uint32_t shown() { return open ? nvs.getUInt("shown_crc", 0) : 0; }

bool set_shown(uint32_t crc) {
  const bool ok = open && nvs.putUInt("shown_crc", crc);
  logline("ledger", "shown crc %08x %s", (unsigned)crc, ok ? "saved" : "WRITE FAILED");
  return ok;
}

const char *label() {
  static char buf[kLedgerLabelLen];
  buf[0] = '\0';
  // isKey first: the core logs an error for reading a key that was never written.
  if (open && nvs.isKey("label")) nvs.getString("label", buf, sizeof buf);
  return buf;
}

bool set_label(const char *label) {
  // putString returns the bytes written, 0 on failure; an empty label writes one byte.
  const bool ok = open && nvs.putString("label", label) > 0;
  if (!ok) logline("ledger", "label WRITE FAILED");
  return ok;
}

}  // namespace inkwall::store
