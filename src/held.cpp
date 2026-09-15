#include "held.h"

#include <Arduino.h>
#include <esp_partition.h>

#include <cstring>

#include "frame_file.h"
#include "log.h"
#include "test_card.h"

namespace inkwall::held {
namespace {

// partitions.csv: `held, data, 0x40`. 0x40 is the first subtype the IDF leaves to applications.
constexpr esp_partition_subtype_t kSubtype = static_cast<esp_partition_subtype_t>(0x40);
constexpr size_t kSectorBytes = 4096;

const esp_partition_t *partition() {
  return esp_partition_find_first(ESP_PARTITION_TYPE_DATA, kSubtype, "held");
}

}  // namespace

bool load(uint8_t *file, size_t len) {
  const esp_partition_t *p = partition();
  if (p == nullptr) {
    logerror("held", "no held partition: the partition table predates it");
    return false;
  }
  if (len > p->size || esp_partition_read(p, 0, file, len) != ESP_OK) {
    logerror("held", "read failed");
    return false;
  }
  const FrameView view = check_frame(file, len, kPanelW, kPanelH);
  if (view.check != FrameCheck::Ok) {
    // An erased partition reads as 0xFF: the normal state before the first paint from the server.
    logline("held", "no valid frame held (%s)", frame_check_name(view.check));
    return false;
  }
  logline("held", "frame %08x loaded", (unsigned)view.crc);
  return true;
}

bool save(const uint8_t *file, size_t len) {
  const esp_partition_t *p = partition();
  if (p == nullptr || len > p->size) {
    logerror("held", "cannot save: no partition large enough");
    return false;
  }
  const size_t erase = (len + kSectorBytes - 1) / kSectorBytes * kSectorBytes;
  if (esp_partition_erase_range(p, 0, erase) != ESP_OK || esp_partition_write(p, 0, file, len) != ESP_OK) {
    logerror("held", "erase or write failed");
    return false;
  }
  uint8_t *back = static_cast<uint8_t *>(ps_malloc(len));
  const bool same = back != nullptr && esp_partition_read(p, 0, back, len) == ESP_OK && memcmp(back, file, len) == 0;
  free(back);
  if (!same) {
    logerror("held", "read-back does not match what was written");
    return false;
  }
  return true;
}

}  // namespace inkwall::held
