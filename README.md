# ink-wall

Firmware for a colour e-paper photo frame. It stands on a shelf, fetches a photograph from a
server on the local network, and paints it. Once an hour, quietly, for years.

The hardware is a **Waveshare ESP32-S3-PhotoPainter**: a 7.3″ E Ink Spectra 6 panel in a wooden
frame, 800 × 480, six colours, driven by an ESP32-S3 with WiFi.

## How it works

The server does the picture work — chooses the photo, crops it to the frame, dithers it to the
six colours the panel can show, and rotates it into the panel's scan order. The frame fetches
the finished framebuffer over HTTP and writes it to the panel. Splitting it that way keeps the
device simple: it has no decoder, no colour science and no image format to parse, and every
transformation it does not perform is one that cannot go wrong unattended.

Around that sit the things an unattended device needs: a refresh guardian that keeps the panel
inside its rated limits, a copy of the current frame in flash so the device is not helpless
when the network is, sensors, OTA updates, and a Home Assistant surface.

## Status

Early. The base firmware — the guardian, the NVS ledger, the panel driver, and the test card
as its picture — is written, builds, and is pinned by desktop tests; it has not yet run on the
board. `docs/roadmap.md` has the rungs and which are done.

## Build

Needs [PlatformIO Core](https://platformio.org/install/cli). The ESP32-S3 toolchain is pulled
on first build.

```
make test      # desktop tests, no board needed
make build
make upload    # USB; the port is /dev/cu.usbmodem* — this board has no CH340
make run       # flash, then read the boot banner
make ota OTA_HOST=ink-wall.local
```

`make help` lists the rest. There is no `erase` target: erasing flash destroys the panel's
refresh ledger.

## Layout

```
src/                       hardware — pins, peripherals, panel driver, WiFi/OTA, status page
include/                   pure logic, header-only, tested on the desktop
  log_buffer.h               the recent log lines the status page serves
  status_json.h              the status document, escaped at the emitter
  timing.h                   periodic work across the millis() rollover
  frame_file.h               validates a pulled frame before it can reach the panel
  pull_schedule.h            when the frame asks the server, and how it backs off
  rtc_time.h                 the PCF85063's registers to and from unix time
partitions.csv             the flash layout: the core's 16 MB table with a `held` frame partition
  secrets.h.example          the credential names; copy to secrets.h (gitignored)
  refresh_guard.h            when a repaint is allowed, and when one is owed
  refresh_ledger.h           the panel's service record
  test_card.h                the frame's own image, and the panel coordinate mapping
  crc.h                      frame and sensor checksums
test/                      desktop tests for the above
docs/hardware.md           the board: chips, pin map, headers
docs/epaper.md             the panel: limits, registers, framebuffer format
docs/protocol.md           the wire contract with the server
docs/roadmap.md            the rungs
docs/code-standards.md     binding on every change
```

## Licence

MIT — see [`LICENSE`](LICENSE).

The panel register sequence in `docs/epaper.md` was read from Waveshare's
[ESP32-S3-PhotoPainter firmware](https://github.com/waveshareteam/ESP32-S3-PhotoPainter), which
is MIT-licensed and is the only public description of this panel's initialisation. This
implementation is independent; that firmware is a hardware reference, not a base.
