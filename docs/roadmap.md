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

A rung is done when its **Done when** column is true **of the hardware**, not when code that
would satisfy it exists and compiles.

## Rungs

| # | Rung | Done when |
|---|---|---|
| 1 | **The guardian** | Every limit in `docs/epaper.md` as pure logic with an injected clock, pinned by desktop tests. **Done** |
| 2 | **The test card** | `include/test_card.h`. Carries the logical-portrait to panel-scan mapping, the most likely thing here to be silently wrong. **Done** |
| 3 | **First light** | The base firmware, flashed once over USB: console banner, AXP2101 panel rail, SHTC3 temperature, the NVS ledger, the panel driver with its busy watchdog and deep sleep, and the guardian deciding every refresh. Done when, on the board: the banner reads 8 MB PSRAM, a PMIC, a loaded ledger and a temperature; the card paints once after the settle window; the corner block settles `kRotateCW`; all six colours and an intact checkerboard are visible; and a reflash afterwards reports the card already shown and paints nothing. **Done** |
| 4 | **WiFi, time and OTA** | Station mode, NTP, `ArduinoOTA`, and `make ota` working against the frame on the shelf, plus the read-only status page at `http://ink-wall.local/`. The clock-trust rule gets exercised for real: the ledger's wall-clock stamp and daily window start counting once NTP answers. Done when an OTA reflash of an unchanged image lands without repainting. **The handover** — one cable session for rungs 3 and 4, and everything after is flashed over the network |
| 5 | **Power and clock** | AXP2101 battery and charge state readable. PCF85063 read, and set from NTP, so the clock is trusted from power-on rather than from the first NTP answer |
| 6 | **Ledger under abuse** | The ledger survives a power cut mid-refresh and a reflash. Verified by pulling power and reading the odometer back — the rung that has to be tested by being cruel to the board |
| 7 | **Content** | `GET /frame/current`, ETag handling, CRC validation, guarded repaint — the frame does its actual job. **With** the held frame written to its flash partition as part of every paint, and the autonomous 20 h repaint that reads it back. A frame that can paint but cannot repaint itself unattended is the failure the guard exists to prevent, so the two ship together |
| 8 | **MQTT and Home Assistant** | State, health and the command surface from `docs/protocol.md`; discovery; the health topic wired into monitoring |
| 9 | **Deep sleep** | Only if the frame is ever battery-powered. Mains-powered it earns nothing and costs responsiveness |

**Why the guardian ships in the first flash.** A panel driver without the guard is a refresh
loop waiting for a bug, and a guard with nothing to protect proves nothing on the board. So the
first image that can paint is the one that decides when it may: it paints the card once, and
from then on only the keepalive or a changed picture reaches the glass.

**Why OTA is rung 4 and not later.** It needs no content and no MQTT — just WiFi and a partition
table. Putting it early costs one cable session and buys every rung after it: the frame goes on
its shelf, and development moves to the server that will run it.

## Not in scope

**The microphones and the speaker.** The board carries a capable full-duplex voice satellite —
a dual mic array on a four-channel ADC with an echo-cancellation reference, and an amplified
speaker. It is deliberately unused: voice belongs on a device that can be rebooted and
reflashed without interrupting anything. The hardware does not rot; revisit it later.

The same reasoning applies to using the board as a Bluetooth proxy. It would work, and it
would make a picture frame load-bearing for something that currently is not.
