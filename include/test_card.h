#pragma once
// The image the frame paints when it has nothing of its own: first light at rung 5, and the
// fallback when the held frame in flash is missing or fails its CRC.
//
// It is drawn, not stored. A stored placeholder would be 192 KB of binary in a repository
// whose RULE 0 forbids images, and it could only ever say "something painted". Drawing it
// costs a few dozen lines and lets the card be *diagnostic*: every rendering bug this project
// can have is visible in it at a glance, from across the room, with no instrument.
//
// It is never painted automatically at boot. A freshly flashed image never refreshes on boot
// (RULE 1 in CLAUDE.md) — the card is painted when something explicitly asks for it.
//
// What each element is for:
//
//   Six colour bars      every palette entry reaches the panel, and the nibble values map to
//                        the colours we think they do. A swapped index shows as wrong bars.
//                        Each bar is outlined in black so the WHITE one is verifiable — on a
//                        white ground an unoutlined white bar and a bar that never painted
//                        look identical.
//   Corner block         orientation. It sits in the LOGICAL TOP-LEFT and nowhere else, so a
//                        card that shows it anywhere but the upper left means the rotation
//                        below is wrong — bottom-right is 180 degrees out, the other corners
//                        are 90.
//   Two-pixel border     off-by-one at the edges. A missing edge or a wrapped one is obvious.
//   Fine checkerboard    nibble packing. High and low nibbles swapped renders this as a solid
//                        block or a one-pixel shift rather than a check.

#include <cstdint>
#include <cstring>

namespace inkwall {

// The panel always scans 800 x 480 whichever way the frame stands.
constexpr uint16_t kPanelW = 800;
constexpr uint16_t kPanelH = 480;
constexpr uint32_t kFrameBytes = static_cast<uint32_t>(kPanelW) * kPanelH / 2;  // 4bpp

// What a viewer sees: the frame stands portrait (154 x 214 mm outline, panel long axis
// vertical), so the picture is 480 wide by 800 tall.
constexpr uint16_t kViewW = 480;
constexpr uint16_t kViewH = 800;

enum Colour : uint8_t {
  kBlack = 0, kWhite = 1, kYellow = 2, kRed = 3, kBlue = 5, kGreen = 6,
};

// Which way the panel is rotated inside the frame. Two mappings are possible and the ribbon
// decides which; there is no way to know from here. Rung 5 settles it by painting the card and
// looking at where the corner block lands — that is what the block is for. If it comes up
// bottom-right, flip this.
constexpr bool kRotateCW = true;

// Logical portrait (x right, y down, origin top-left as a viewer sees it) -> packed panel
// buffer. This mapping is the single most likely thing in the firmware to be silently wrong,
// which is why the card exercises it rather than the driver asserting it.
inline void put(uint8_t *buf, uint16_t x, uint16_t y, uint8_t colour) {
  if (x >= kViewW || y >= kViewH) return;
  const uint16_t px = kRotateCW ? (kPanelW - 1 - y) : y;
  const uint16_t py = kRotateCW ? x : (kPanelH - 1 - x);
  const uint32_t i = (static_cast<uint32_t>(py) * kPanelW + px) / 2;
  if (px & 1) {
    buf[i] = static_cast<uint8_t>((buf[i] & 0xF0) | (colour & 0x0F));
  } else {
    buf[i] = static_cast<uint8_t>((buf[i] & 0x0F) | ((colour & 0x0F) << 4));
  }
}

inline void fill_rect(uint8_t *buf, uint16_t x0, uint16_t y0,
                      uint16_t w, uint16_t h, uint8_t colour) {
  for (uint16_t y = y0; y < y0 + h; y++)
    for (uint16_t x = x0; x < x0 + w; x++) put(buf, x, y, colour);
}

// Every patch gets one, and the reason is the white patch. On a white ground an unoutlined
// white bar is indistinguishable from a bar that never painted, so the one colour hardest to
// verify would have been the one the card could not verify. Found by looking at a render; the
// structural tests all passed.
inline void outline_rect(uint8_t *buf, uint16_t x0, uint16_t y0,
                         uint16_t w, uint16_t h, uint8_t colour) {
  fill_rect(buf, x0, y0, w, 1, colour);
  fill_rect(buf, x0, y0 + h - 1, w, 1, colour);
  fill_rect(buf, x0, y0, 1, h, colour);
  fill_rect(buf, x0 + w - 1, y0, 1, h, colour);
}

// Fills `buf` — which must be kFrameBytes long — with the card.
inline void draw_test_card(uint8_t *buf) {
  std::memset(buf, (kWhite << 4) | kWhite, kFrameBytes);

  // Six bars across the top third, in palette order, so a mis-mapped index is visible as a
  // wrong colour in a known position rather than as a vague tint.
  const uint8_t bars[6] = {kBlack, kWhite, kYellow, kRed, kBlue, kGreen};
  const uint16_t bar_h = 40;
  for (uint8_t i = 0; i < 6; i++) {
    fill_rect(buf, 20, 60 + i * bar_h, kViewW - 40, bar_h, bars[i]);
    outline_rect(buf, 20, 60 + i * bar_h, kViewW - 40, bar_h, kBlack);
  }

  // Orientation. One corner, no symmetry, unmistakable across a room.
  fill_rect(buf, 0, 0, 60, 60, kRed);

  // Edges: two pixels of black hard against the boundary. A wrapped or dropped row shows as a
  // broken frame.
  fill_rect(buf, 0, 0, kViewW, 2, kBlack);
  fill_rect(buf, 0, kViewH - 2, kViewW, 2, kBlack);
  fill_rect(buf, 0, 0, 2, kViewH, kBlack);
  fill_rect(buf, kViewW - 2, 0, 2, kViewH, kBlack);

  // Single-pixel checkerboard. Swap the nibbles and this stops being a check.
  for (uint16_t y = 340; y < 420; y++)
    for (uint16_t x = 40; x < 440; x++)
      put(buf, x, y, ((x + y) & 1) ? kBlack : kWhite);

  // A solid block of each colour again, lower down and larger, so colour *fidelity* can be
  // judged against the bars once there is a real panel to judge it on.
  for (uint8_t i = 0; i < 6; i++) {
    fill_rect(buf, 40 + i * 68, 500, 60, 120, bars[i]);
    outline_rect(buf, 40 + i * 68, 500, 60, 120, kBlack);
  }
}

}  // namespace inkwall
