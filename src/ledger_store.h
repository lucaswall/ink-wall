#pragma once
// The ledger and the identity of the picture on the glass, in NVS.
//
// The namespace and key names in ledger_store.cpp ARE the panel's service record. Renaming one
// is indistinguishable from erasing it — see "Two things that are not free to change" in CLAUDE.md.

#include <cstddef>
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

// The label of the photo on the glass, as the server named it; "" when none is known. The
// buffer size is shared so main.cpp's copy cannot drift from what NVS actually stores.
inline constexpr size_t kLedgerLabelLen = 96;
const char *label();
bool set_label(const char *label);

}  // namespace inkwall::store
