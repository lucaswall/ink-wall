# ink-wall

Firmware for a **Waveshare ESP32-S3-PhotoPainter** — a 7.3″ E Ink Spectra 6 photo frame in a
wooden surround — that pulls images from a server on the local network and paints them.

The interesting part is not the pulling. It is that the panel has a documented safety
envelope, no published cycle life, and vendor firmware that enforces none of it. This
firmware is built around a **refresh guardian**: pure, tested logic that every repaint passes
through, which knows the minimum interval, the maximum time an image may be held, the
temperature range, and how many refreshes have happened over the panel's life.

## What the panel needs

| | |
|---|---|
| Minimum interval between refreshes | 180 s (this firmware uses 300 s) |
| Maximum time holding one image | 24 h (this firmware repaints at 20 h) |
| Idle state | asleep or powered off — never idle-and-powered |
| Operating temperature | 0 – 50 °C (this firmware gates at 5 – 45 °C) |
| Published cycle life | none; the panel manual says *TBD* |

Full detail, including what happens when each is violated and where the numbers come from,
is in [`docs/epaper.md`](docs/epaper.md).

## Status

Rung 1: toolchain, module and USB console proven; the guardian exists and is tested. Nothing
drives the display yet. See [`docs/roadmap.md`](docs/roadmap.md).

## Build

Needs [PlatformIO Core](https://platformio.org/install/cli). The ESP32-S3 toolchain and the
pioarduino platform are pulled on first build.

```
make test      # the guardian, on the desktop — no board needed
make build
make upload    # USB; the port is /dev/cu.usbmodem* — this board has no CH340
make run       # flash, then read the boot banner
make ota OTA_HOST=<host>
```

`make help` lists the rest. There is no `erase` target, on purpose:
erasing flash destroys the panel's refresh ledger.

## Layout

```
include/refresh_guard.h    the gate every repaint passes through — pure logic
include/refresh_ledger.h   the panel's service record, monotonic, NVS-backed
test/                      desktop tests for the above
src/                       hardware
docs/epaper.md             the panel: limits, registers, framebuffer format
docs/hardware.md           the board: chips, pin map, headers
docs/protocol.md           the wire contract with the server
docs/code-standards.md     binding on every change
```

## Licence

MIT — see [`LICENSE`](LICENSE).

The panel register sequence in `docs/epaper.md` was read from Waveshare's own
[ESP32-S3-PhotoPainter firmware](https://github.com/waveshareteam/ESP32-S3-PhotoPainter),
which is MIT-licensed. It is the only public description of this panel's initialisation.
This implementation is independent; that firmware is a hardware reference, not a base.
