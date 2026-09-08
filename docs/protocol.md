# The wire contract

**Nothing here is implemented yet.** This is the contract the firmware and the image server
are both built against, written down first so the two can be built in either order. See
`docs/roadmap.md` for what actually exists.

## The device pulls

The frame fetches; the server never pushes. Pull is the right shape here for three reasons:
the server can restart without the frame noticing, nothing needs inbound reachability to a
device that lives on a shelf and may be unplugged, and — the one that matters — **the device
stays the authority on when a repaint is safe.** A server that could push would be a server
that could defeat the guardian.

```
GET /frame/current
If-None-Match: "<etag of the image currently displayed>"

304 Not Modified        nothing new; the frame goes back to sleep
200 OK                  a new image
  ETag: "<opaque>"
  Content-Type: application/octet-stream
  <16-byte header><192000 bytes of packed framebuffer>
```

The frame polls on its own schedule and applies the guardian to whatever comes back. A `200`
is an *offer*, not an instruction: if the interval floor has not passed, the image is held
and painted when it may be.

### Why a raw framebuffer and not a BMP

The payload is exactly what goes out over SPI: 4 bits per pixel, two pixels per byte, high
nibble first, 800 × 480 ÷ 2 = 192,000 bytes. The colour indices are in `docs/epaper.md`.

The alternative — a 24-bit BMP, which is what the vendor firmware accepts — is 1,152,054
bytes for the same picture, needs a decode buffer in PSRAM, and puts a parser on the device
for a format the device has no other use for. Dithering already happens on the server, which
has the CPU and the colour science; sending anything but the finished nibbles asks the frame
to redo work someone else did better.

### Header

```
offset  size  field
0       4     magic "IWF1"
4       2     width       little-endian, must be 800
6       2     height      little-endian, must be 480
8       4     crc32       of the payload that follows
12      4     reserved    zero
```

The CRC is not paranoia about the network — TCP covers that. It is a guard against painting
a truncated or misaligned buffer, which costs a refresh out of a budget nobody can replace.
A header that does not validate is a discarded response, not a repaint.

## MQTT

State and telemetry out, a small command surface in. Topics are fixed once Home Assistant is
keyed on them — see "Two things that must not change" in `CLAUDE.md`.

| Topic | Direction | Retained | Payload |
|---|---|---|---|
| `inkwall/availability` | out | yes | `online` / `offline` (LWT) |
| `inkwall/state` | out | yes | JSON: odometer, last refresh, current verdict, image etag, temperature, humidity, RSSI, uptime, lockout |
| `inkwall/health` | out | yes | JSON: `ok` or a reason — the monitoring hook |
| `inkwall/cmd/refresh` | in | no | force a poll now; **still subject to the guardian** |
| `inkwall/cmd/clear` | in | no | clear the panel to white (decommissioning) |
| `inkwall/cmd/unlock` | in | no | clear a daily-cap lockout; a deliberate human act |

`cmd/refresh` cannot bypass the interval floor, and there is no command that can. A command
that could would be a remote way to destroy the panel, and the guardian's whole value is that
no path around it exists.

## What the server owes

- Images already dithered to the six panel colours, already cropped to 800 × 480.
- A stable `ETag` per image, so an unchanged image is a `304` and costs nothing.
- Its own rate limiting, mirroring the guardian rather than relying on it. Two independent
  limiters is the design, not redundancy: the server knows about quiet hours and content, the
  firmware knows about the panel.
