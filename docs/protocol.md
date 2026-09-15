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

**How the frame polls.** Every 15 minutes, and right after it joins the network, with the ETag
of the picture it holds. A failure is retried after 1 minute, doubling up to that interval. A
`200` lands in a separate buffer and is validated — length, magic, geometry, reserved field,
CRC — before it replaces anything; one that fails is logged and ignored, so the frame keeps
what it has. After a successful paint the picture is written to the `held` partition, and a
boot starts from it (see `docs/epaper.md`).

### Orientation

**The frame stands in portrait.** That is a property of the hardware, not a preference: the
outline is 154 × 214 mm and the panel's 160 mm long axis cannot lie across a 154 mm frame, so
it runs vertically. The stand and the hook both mount it that way.

The panel scans 800 × 480 regardless, so **the wire format stays panel-native and the server
delivers the image already rotated.** The header's width and height describe the panel, not
the picture: always 800 and 480. A portrait image is 480 wide × 800 tall as a picture and
arrives as 800 × 480 worth of rows in panel scan order.

Rotating on the server rather than on the device is the same principle as dithering there: the
frame's job is to write bytes to SPI, and every transformation it does not perform is a
transformation that cannot be wrong at 3 a.m. with nobody watching. A payload sent in the
wrong orientation is still 192,000 valid bytes and will paint — sideways. The CRC cannot catch
that and is not meant to; it is a server bug, and it is obvious the moment anyone looks at the
frame.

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

## The frame's status page

The frame serves its own page on port 80 as `http://ink-wall.local/`: what the guardian last
decided and why, the ledger, the picture's CRC against the one on the glass, the network and
the clock, and the recent log. It is how the frame is debugged once the USB cable is gone.

| Path | Returns |
|---|---|
| `GET /` | the page, self-contained, polling the three below every 5 s |
| `GET /api/status` | JSON: verdict, hold, time since the last refresh, temperature, odometer, day count, lockout, image and on-glass CRC, painting enabled, backoff, WiFi, RSSI, clock, uptime, memory, reset reason |
| `GET /log` | the last 64 console lines, oldest first, repeats collapsed |
| `GET /errors` | the last 16 faults, kept apart so routine lines cannot evict them |

It is read-only today. A paint holds the loop for about half a minute, during which the page
waits.

### Controls (designed, not built)

`POST` handlers behind basic auth (`WEB_USER`/`WEB_PASSWORD` in `secrets.h`) and a same-origin
check, served from a separate page so the open status page stays password-free. The rule that
binds every other path binds these: nothing here makes the panel repaint except by asking the
guardian, and nothing widens a limit.

| Control | What it does | Why it is safe |
|---|---|---|
| Pull now | Makes the next pull due immediately | A new picture is still only an offer to the guardian |
| Check now | Runs the guardian's evaluation now instead of at the next 30 s tick | Paints only on `allow`; it saves waiting, never a limit |
| Clear lockout | Clears the daily-cap lockout; confirmed, and logged as a human act | The lockout exists for a human to clear; the ledger's counters are untouched |
| Clear to white | Decommissioning: paints white before storage; confirmed | Goes through the guardian like any paint |

No control changes `GuardLimits`, forces a refresh, or edits the ledger.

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

- Images already dithered to the six panel colours, cropped to **480 × 800 portrait**, and
  rotated into panel scan order.
- A crop window chosen for the subject, not the geometry. The source material here is
  overwhelmingly 9:16 and ~20:9 phone stills — both narrower than the panel's 3:5 — so the
  crop is almost always vertical, and on the 20:9 family it removes about a quarter of the
  height. A centred quarter takes the head off a standing person. Bias the window with the
  faces the pipeline has already found; what should go is sky and floor.
- No white bars. When the subjects cannot fit a 3:5 crop, a landscape photo or a wide group,
  the picture is padded with a darkened blur of itself rather than letterboxed. On this panel,
  plain white bands read as a rendering fault.
- A stable `ETag` per image, so an unchanged image is a `304` and costs nothing. The server
  renders a new image on its own schedule and renders nothing when the photo and the render
  settings are unchanged, so an `ETag` only changes when the picture does.
- No refresh limiting. The server offers images; it does not decide when the panel may repaint.
  The guardian is the only limiter, because it is the only side that knows what the panel has
  been through.

**The server owes no keepalive.** The 20-hour repaint is the firmware's obligation and the
firmware's alone, performed from a copy of the frame held in its own flash partition, with
nothing on the network involved —
see `docs/epaper.md`. A server-side keepalive would be a second owner of one rule, and the
failure it is meant to cover is precisely the one where the server is not there.
