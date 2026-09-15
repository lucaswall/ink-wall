// A pushed frame changes the picture only with the right token and a body that is a whole,
// valid frame for this panel.

#include <unity.h>

#include <cstring>
#include <vector>

#include "crc.h"
#include "push_frame.h"

using namespace inkwall;

void setUp(void) {}
void tearDown(void) {}

static constexpr char kToken[] = "sample-token-for-tests";
static constexpr char kAuth[] = "Bearer sample-token-for-tests";

static std::vector<uint8_t> frame() {
  const size_t packed = 800 * 480 / 2;
  std::vector<uint8_t> d(kFrameHeaderBytes + packed, 0x11);
  memcpy(d.data(), "IWF1", 4);
  d[4] = 0x20; d[5] = 0x03; d[6] = 0xE0; d[7] = 0x01;
  const uint32_t c = crc32(d.data() + kFrameHeaderBytes, packed);
  for (int b = 0; b < 4; b++) d[8 + b] = static_cast<uint8_t>(c >> (8 * b));
  for (int b = 12; b < 16; b++) d[b] = 0;
  return d;
}

static void a_valid_frame_with_the_token_is_accepted(void) {
  auto f = frame();
  const PushCheck p = check_push(kAuth, kToken, f.data(), f.size(), false, 800, 480);
  TEST_ASSERT_TRUE(p.result == PushResult::Accepted);
  TEST_ASSERT_EQUAL_HEX32(crc32(f.data() + kFrameHeaderBytes, 192000), p.crc);
}

static void a_wrong_or_missing_token_is_refused_before_the_body_is_looked_at(void) {
  auto f = frame();
  TEST_ASSERT_TRUE(check_push("Bearer sample-token-for-testZ", kToken, f.data(), f.size(), false, 800, 480).result == PushResult::Unauthorized);
  TEST_ASSERT_TRUE(check_push("Bearer sample-token", kToken, f.data(), f.size(), false, 800, 480).result == PushResult::Unauthorized);
  TEST_ASSERT_TRUE(check_push(nullptr, kToken, f.data(), f.size(), false, 800, 480).result == PushResult::Unauthorized);
  TEST_ASSERT_TRUE(check_push(kToken, kToken, f.data(), f.size(), false, 800, 480).result == PushResult::Unauthorized);
  TEST_ASSERT_TRUE(check_push(nullptr, kToken, nullptr, 0, true, 800, 480).result == PushResult::Unauthorized);
}

static void an_unset_token_accepts_nothing(void) {
  auto f = frame();
  TEST_ASSERT_TRUE(check_push("Bearer ", "", f.data(), f.size(), false, 800, 480).result == PushResult::Unauthorized);
}

static void a_body_past_the_buffer_is_too_large(void) {
  auto f = frame();
  TEST_ASSERT_TRUE(check_push(kAuth, kToken, f.data(), f.size(), true, 800, 480).result == PushResult::TooLarge);
}

static void a_damaged_frame_is_refused_with_its_reason(void) {
  auto f = frame();
  f[kFrameHeaderBytes + 10] ^= 0xFF;
  const PushCheck p = check_push(kAuth, kToken, f.data(), f.size(), false, 800, 480);
  TEST_ASSERT_TRUE(p.result == PushResult::BadFrame);
  TEST_ASSERT_TRUE(p.check == FrameCheck::BadCrc);
  TEST_ASSERT_TRUE(check_push(kAuth, kToken, f.data(), f.size() - 1, false, 800, 480).check == FrameCheck::WrongSize);
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(a_valid_frame_with_the_token_is_accepted);
  RUN_TEST(a_wrong_or_missing_token_is_refused_before_the_body_is_looked_at);
  RUN_TEST(an_unset_token_accepts_nothing);
  RUN_TEST(a_body_past_the_buffer_is_too_large);
  RUN_TEST(a_damaged_frame_is_refused_with_its_reason);
  return UNITY_END();
}
