# Roadmap

One rung at a time: verified on hardware and committed before the next one starts. A rung is
not done because it compiles.

## Where the picture comes from meanwhile

The frame can already display images without any of this firmware. The vendor's Mode 2, in
STA mode, accepts an upload over HTTP and paints it — which is how the image server gets
built and exercised before there is anything of ours to run. That path enforces none of the
panel's limits, so the server carries the whole safety burden while it is in use. It is a
scaffold with a removal date, not a fallback.

## What "done" means here

A rung is done when its **Done when** column is true of the hardware, not when the code that
would satisfy it exists and compiles. Rung 1 was marked done for a while on the second
standard, which is how a roadmap starts lying.

## Rungs

| # | Rung | Done when |
|---|---|---|
| 1 | **Toolchain and console** | Board boots our image, banner prints chip/flash/PSRAM/reset over USB-serial-JTAG, ACT LED blinks. PSRAM reads 8 MB — a zero here means the build is wrong, not the board. **NOT DONE — the firmware has never been compiled for the ESP32, let alone flashed. The board still runs vendor firmware.** |
| 2 | **The guardian** | Every limit in `docs/epaper.md` expressed as pure logic with an injected clock, and pinned by desktop tests. No hardware involved. **Done** — 14 tests |
| 2b | **The test card** | `include/test_card.h`: the image the frame paints when it has nothing of its own, drawn rather than stored, and diagnostic rather than decorative. Carries the logical-portrait to panel-scan mapping, which is the single most likely thing in this firmware to be silently wrong. **Done** — 7 tests |
| 3 | **Sensors and power** | SHTC3 read over I²C (the guardian's temperature gate has a real input), AXP2101 identified and battery/charge state readable, PCF85063 read and set |
| 4 | **NVS ledger** | The ledger survives a power cut and a reflash. Verified by pulling power mid-life and reading the odometer back — the one rung that has to be tested by being cruel to the board |
| 5 | **The panel** | First light is the test card, not a photograph: it settles `kRotateCW` by where the corner block lands, proves all six colours reach the panel, and shows nibble-packing errors as a broken checkerboard. **The first rung that spends a real refresh — a human presses the button** |
| 5b | **The panel, with content** | First guarded repaint. The init sequence, the framebuffer path, the busy watchdog, panel deep-sleep after every refresh — **and the held frame written to its own flash partition as part of every paint, plus the autonomous 20 h repaint that reads it back, falling back to the test card when the panel has never been painted and to leaving the picture up when the read fails.** The keepalive is a mitigation the firmware performs alone, so it ships with the paint path rather than waiting for the network rungs; a frame that can paint but cannot repaint itself is the exact failure the guard exists to prevent. |
| 6 | **WiFi and time** | Station mode, NTP, and the clock-trust rule the guardian already implements exercised for real: what the frame does between power-on and the first NTP answer |
| 7 | **Pull loop** | `GET /frame/current` against the server, ETag handling, CRC validation, guarded repaint. The frame does its actual job |
| 8 | **OTA** | `make ota` works. **This is the rung that moves development from the Mac to the server** — after it, no cable is needed and the frame can live on its shelf |
| 9 | **MQTT and Home Assistant** | State, health and the command surface from `docs/protocol.md`; discovery; the health topic wired into monitoring |
| 10 | **Deep sleep** | Only if the frame is ever battery-powered. Mains-powered it earns nothing and costs responsiveness |

## Not in scope

**The microphones and the speaker.** The board carries a capable full-duplex voice satellite
— a dual mic array on a four-channel ADC with an echo-cancellation reference, and an amplified
speaker. It is deliberately unused. Voice belongs on a device that can be rebooted and
reflashed without interrupting anything, and this one is going to be under active development
for a while. The hardware does not rot; the decision can be revisited when the frame is
boring.

The same reasoning applies to using the board as a Bluetooth proxy. It would work, and it
would make a picture frame load-bearing for something that currently is not.
