// A pushed frame is checked before it can reach the panel: a truncated or misaligned buffer
// would still be 192,000 bytes of valid-looking nibbles, and painting it costs a refresh.

#include <unity.h>

#include <cstring>
#include <initializer_list>
#include <vector>

#include "crc.h"
#include "frame_file.h"

using namespace inkwall;

void setUp(void) {}
void tearDown(void) {}

static std::vector<uint8_t> make_frame(uint16_t w = 800, uint16_t h = 480) {
  const size_t packed = static_cast<size_t>(w) * h / 2;
  std::vector<uint8_t> data(kFrameHeaderBytes + packed);
  for (size_t i = 0; i < packed; i++) data[kFrameHeaderBytes + i] = static_cast<uint8_t>((i * 7) & 0x66);
  memcpy(data.data(), "IWF1", 4);
  data[4] = w & 0xFF; data[5] = w >> 8;
  data[6] = h & 0xFF; data[7] = h >> 8;
  const uint32_t c = crc32(data.data() + kFrameHeaderBytes, packed);
  for (int b = 0; b < 4; b++) data[8 + b] = static_cast<uint8_t>(c >> (8 * b));
  return data;
}

static void a_valid_frame_checks_ok_and_points_at_the_payload(void) {
  auto f = make_frame();
  const FrameView v = check_frame(f.data(), f.size(), 800, 480);
  TEST_ASSERT_TRUE(v.check == FrameCheck::Ok);
  TEST_ASSERT_EQUAL_PTR(f.data() + kFrameHeaderBytes, v.packed);
  TEST_ASSERT_EQUAL_HEX32(crc32(f.data() + kFrameHeaderBytes, 192000), v.crc);
}

static void a_short_or_long_body_is_the_wrong_size(void) {
  auto f = make_frame();
  TEST_ASSERT_TRUE(check_frame(f.data(), f.size() - 1, 800, 480).check == FrameCheck::WrongSize);
  f.push_back(0);
  TEST_ASSERT_TRUE(check_frame(f.data(), f.size(), 800, 480).check == FrameCheck::WrongSize);
  TEST_ASSERT_TRUE(check_frame(nullptr, 0, 800, 480).check == FrameCheck::WrongSize);
}

static void a_foreign_body_has_bad_magic(void) {
  auto f = make_frame();
  f[0] = '<';
  TEST_ASSERT_TRUE(check_frame(f.data(), f.size(), 800, 480).check == FrameCheck::BadMagic);
}

static void a_frame_for_another_panel_has_the_wrong_geometry(void) {
  auto f = make_frame();
  f[4] = 0x20; f[5] = 0x03; f[6] = 0x20; f[7] = 0x03;  // 800x800 header on an 800x480 body size
  TEST_ASSERT_TRUE(check_frame(f.data(), f.size(), 800, 480).check == FrameCheck::WrongGeometry);
}

static void a_nonzero_reserved_field_is_refused(void) {
  auto f = make_frame();
  f[15] = 1;
  TEST_ASSERT_TRUE(check_frame(f.data(), f.size(), 800, 480).check == FrameCheck::BadReserved);
}

static void one_flipped_payload_bit_fails_the_crc(void) {
  auto f = make_frame();
  f[kFrameHeaderBytes + 12345] ^= 0x10;
  TEST_ASSERT_TRUE(check_frame(f.data(), f.size(), 800, 480).check == FrameCheck::BadCrc);
}

static void every_check_has_a_name(void) {
  for (auto c : {FrameCheck::Ok, FrameCheck::WrongSize, FrameCheck::BadMagic, FrameCheck::WrongGeometry,
                 FrameCheck::BadReserved, FrameCheck::BadCrc}) {
    TEST_ASSERT_TRUE(strlen(frame_check_name(c)) > 0);
  }
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(a_valid_frame_checks_ok_and_points_at_the_payload);
  RUN_TEST(a_short_or_long_body_is_the_wrong_size);
  RUN_TEST(a_foreign_body_has_bad_magic);
  RUN_TEST(a_frame_for_another_panel_has_the_wrong_geometry);
  RUN_TEST(a_nonzero_reserved_field_is_refused);
  RUN_TEST(one_flipped_payload_bit_fails_the_crc);
  RUN_TEST(every_check_has_a_name);
  return UNITY_END();
}
