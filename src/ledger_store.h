#pragma once
// The ledger and the identity of the picture on the glass, in NVS.
//
// The namespace and key names in ledger_store.cpp ARE the panel's service record. Renaming one
// is indistinguishable from erasing it — see "Two things that must not change" in CLAUDE.md.

#include <cstdint>

#include "refresh_ledger.h"

namespace inkwall::store {

// Both false mean nothing may paint. save() also refuses to put a smaller odometer over a
// larger one.
bool load(RefreshLedger &ledger);
bool save(const RefreshLedger &ledger);

// CRC32 of the frame last painted successfully; 0 when none is known.
uint32_t shown();
bool set_shown(uint32_t crc);

// The label of the photo on the glass, as the server named it; "" when none is known.
const char *label();
bool set_label(const char *label);

}  // namespace inkwall::store
