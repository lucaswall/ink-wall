#include "ledger_store.h"

#include <Preferences.h>

namespace inkwall::store {
namespace {

Preferences nvs;
bool open = false;

}  // namespace

bool load(RefreshLedger &ledger) {
  open = nvs.begin("ledger", false);
  if (!open) return false;
  ledger.odometer = nvs.getUInt("odometer", 0);
  ledger.last_refresh_unix = nvs.getLong64("last_unix", 0);
  ledger.last_refresh_trusted = nvs.getBool("last_trusted", false);
  ledger.day_window_start = nvs.getLong64("day_start", 0);
  ledger.day_count = nvs.getUShort("day_count", 0);
  ledger.locked_out = nvs.getBool("locked", false);
  return true;
}

bool save(const RefreshLedger &ledger) {
  if (!open) return false;
  if (nvs.getUInt("odometer", 0) > ledger.odometer) return false;
  return nvs.putUInt("odometer", ledger.odometer) &&
         nvs.putLong64("last_unix", ledger.last_refresh_unix) &&
         nvs.putBool("last_trusted", ledger.last_refresh_trusted) &&
         nvs.putLong64("day_start", ledger.day_window_start) &&
         nvs.putUShort("day_count", ledger.day_count) &&
         nvs.putBool("locked", ledger.locked_out);
}

uint32_t shown() { return open ? nvs.getUInt("shown_crc", 0) : 0; }

bool set_shown(uint32_t crc) { return open && nvs.putUInt("shown_crc", crc); }

}  // namespace inkwall::store
