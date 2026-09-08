// The test card is drawn by the same logical->panel mapping the display driver will use, so
// these tests are really about that mapping. Getting it wrong is silent on a bench and obvious
// only once a refresh has been spent, which is the thing RULE 1 exists to avoid.

#include <unity.h>

#include <vector>

#include "test_card.h"

using namespace inkwall;

static uint8_t pixel_at(const std::vector<uint8_t> &buf, uint16_t px, uint16_t py) {
  const uint32_t i = (static_cast<uint32_t>(py) * kPanelW + px) / 2;
  return (px & 1) ? (buf[i] & 0x0F) : (buf[i] >> 4);
}

void setUp() {}
void tearDown() {}

static void the_frame_is_the_size_the_panel_expects() {
  TEST_ASSERT_EQUAL_UINT32(192000, kFrameBytes);
  TEST_ASSERT_EQUAL_UINT32(kFrameBytes, (uint32_t)kViewW * kViewH / 2);
}

// Both nibbles of a byte are addressable and independent. A packing bug that writes the whole
// byte would pass a coarse test and destroy every odd column.
static void adjacent_pixels_land_in_the_two_nibbles_of_one_byte() {
  std::vector<uint8_t> buf(kFrameBytes, 0);
  put(buf.data(), 10, 20, kRed);
  put(buf.data(), 10, 21, kBlue);

  const uint16_t px_a = kRotateCW ? kPanelW - 1 - 20 : 20;
  const uint16_t px_b = kRotateCW ? kPanelW - 1 - 21 : 21;
  const uint16_t py = kRotateCW ? 10 : kPanelH - 1 - 10;
  TEST_ASSERT_EQUAL_UINT8(kRed, pixel_at(buf, px_a, py));
  TEST_ASSERT_EQUAL_UINT8(kBlue, pixel_at(buf, px_b, py));
  TEST_ASSERT_NOT_EQUAL(px_a & 1, px_b & 1);
}

// Every logical pixel maps to a distinct panel pixel, and the mapping covers the panel exactly.
// An off-by-one in the rotation collapses two columns onto one and loses a stripe.
static void the_mapping_is_a_bijection_over_the_whole_panel() {
  std::vector<uint8_t> buf(kFrameBytes, (kWhite << 4) | kWhite);
  for (uint16_t y = 0; y < kViewH; y++)
    for (uint16_t x = 0; x < kViewW; x++) put(buf.data(), x, y, kBlack);

  for (uint32_t i = 0; i < kFrameBytes; i++)
    TEST_ASSERT_EQUAL_UINT8(0x00, buf[i]);  // every nibble written, none left white
}

static void writes_outside_the_frame_are_dropped_not_wrapped() {
  std::vector<uint8_t> buf(kFrameBytes, 0);
  put(buf.data(), kViewW, 0, kRed);
  put(buf.data(), 0, kViewH, kRed);
  put(buf.data(), 60000, 60000, kRed);
  for (uint32_t i = 0; i < kFrameBytes; i++) TEST_ASSERT_EQUAL_UINT8(0x00, buf[i]);
}

static void the_card_uses_every_panel_colour() {
  std::vector<uint8_t> buf(kFrameBytes, 0);
  draw_test_card(buf.data());

  bool seen[16] = {false};
  for (uint32_t i = 0; i < kFrameBytes; i++) {
    seen[buf[i] >> 4] = true;
    seen[buf[i] & 0x0F] = true;
  }
  for (uint8_t c : {kBlack, kWhite, kYellow, kRed, kBlue, kGreen})
    TEST_ASSERT_TRUE_MESSAGE(seen[c], "a palette colour is missing from the card");
  // Index 4 is not a colour on this panel; emitting one is undefined.
  TEST_ASSERT_FALSE_MESSAGE(seen[4], "the card emitted the unused palette index");
  for (uint8_t c = 7; c < 16; c++) TEST_ASSERT_FALSE(seen[c]);
}

// The whole point of the corner block: it appears in exactly one corner, so a frame showing it
// anywhere else has told you the rotation is wrong without needing an instrument.
static void the_orientation_marker_is_in_one_corner_only() {
  std::vector<uint8_t> buf(kFrameBytes, 0);
  draw_test_card(buf.data());

  auto logical = [&](uint16_t x, uint16_t y) {
    const uint16_t px = kRotateCW ? kPanelW - 1 - y : y;
    const uint16_t py = kRotateCW ? x : kPanelH - 1 - x;
    return pixel_at(buf, px, py);
  };

  TEST_ASSERT_EQUAL_UINT8(kRed, logical(30, 30));                       // top-left: marker
  TEST_ASSERT_NOT_EQUAL(kRed, logical(kViewW - 30, 30));                // top-right
  TEST_ASSERT_NOT_EQUAL(kRed, logical(30, kViewH - 30));                // bottom-left
  TEST_ASSERT_NOT_EQUAL(kRed, logical(kViewW - 30, kViewH - 30));       // bottom-right
}

static void the_card_has_a_border_on_all_four_edges() {
  std::vector<uint8_t> buf(kFrameBytes, 0);
  draw_test_card(buf.data());

  auto logical = [&](uint16_t x, uint16_t y) {
    const uint16_t px = kRotateCW ? kPanelW - 1 - y : y;
    const uint16_t py = kRotateCW ? x : kPanelH - 1 - x;
    return pixel_at(buf, px, py);
  };

  TEST_ASSERT_EQUAL_UINT8(kBlack, logical(240, 0));
  TEST_ASSERT_EQUAL_UINT8(kBlack, logical(240, kViewH - 1));
  TEST_ASSERT_EQUAL_UINT8(kBlack, logical(0, 400));
  TEST_ASSERT_EQUAL_UINT8(kBlack, logical(kViewW - 1, 400));
}

int main(int, char **) {
  UNITY_BEGIN();
  RUN_TEST(the_frame_is_the_size_the_panel_expects);
  RUN_TEST(adjacent_pixels_land_in_the_two_nibbles_of_one_byte);
  RUN_TEST(the_mapping_is_a_bijection_over_the_whole_panel);
  RUN_TEST(writes_outside_the_frame_are_dropped_not_wrapped);
  RUN_TEST(the_card_uses_every_panel_colour);
  RUN_TEST(the_orientation_marker_is_in_one_corner_only);
  RUN_TEST(the_card_has_a_border_on_all_four_edges);
  return UNITY_END();
}
