# The wire contract

The contract the firmware and the image server are both built against. The server decides what
is on the wall and when; the frame decides whether the panel may repaint.

## The server pushes

```
PUT /frame
Authorization: Bearer <PUSH_TOKEN>
X-Frame-Label: Edinburgh · United Kingdom · Aug 2026
Content-Type: application/octet-stream
<16-byte header><192000 bytes of packed framebuffer>

200 OK            {"result":"accepted","crc":"3898f52d","on_glass":false}
400 Bad Request   {"result":"bad frame: payload CRC mismatch"}
401 Unauthorized  {"result":"unauthorized"}
413 Too Large     {"result":"too large"}
```

**A pushed frame is an offer, not an instruction.** An accepted frame replaces the picture the
frame holds in RAM, and the guardian decides when it reaches the glass: at once if the interval
floor, the settle window and the temperature allow, later if not. The reply goes out before any
paint, so the request never waits half a minute on the panel.

The body lands in its own buffer and is checked — token, length, magic, geometry, reserved field,
CRC — before it replaces anything; a failed check changes nothing the frame holds. The token is a
shared secret in `secrets.h` and the server's configuration. An empty token accepts nothing. The
content type must not be a form type: the web server streams only raw bodies into the buffer.

The label is the photo's caption as the server names it, at most 95 bytes. The frame keeps it
beside the shown CRC and reports it, so the status page and Home Assistant say which photo is on
the wall rather than only a checksum. Pushing the frame already on the glass with a new label
updates the label without a repaint.

After a successful paint the picture is written to the `held` partition, and a boot starts from it
(see `docs/epaper.md`). A frame that rebooted, or missed a push, shows what it holds until the
server sends again.

### What the server owes

- **Reconciliation, not fire-and-forget.** A push can miss: the frame was rebooting, WiFi dropped,
  the guardian refused. The server reads `/api/status` on its own cadence and sends again whenever
  the frame neither shows (`shown_crc`) nor holds (`pending_crc`) the frame it wants. It never
  retries sooner to get around a refusal.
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
- No refresh limiting. The server offers images; it does not decide when the panel may repaint.
  The guardian is the only limiter, because it is the only side that knows what the panel has
  been through.

**The server owes no keepalive.** The 20-hour repaint is the firmware's obligation and the
firmware's alone, performed from a copy of the frame held in its own flash partition, with
nothing on the network involved — see `docs/epaper.md`. A server-side keepalive would be a second
owner of one rule, and the failure it is meant to cover is precisely the one where the server is
not there.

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
A header that does not validate is a refused upload, not a repaint.

## The frame's status page

The frame serves its own page on port 80 as `http://ink-wall.local/`: the photo on the glass and
any photo waiting, what the guardian last decided and when it next may paint, the ledger, the room
climate, uploads, the network, the clock, MQTT and the recent log. The frame hangs on a wall with
no cable on it, so this page and MQTT are how it is inspected.

| Path | Returns |
|---|---|
| `GET /` | the page, self-contained, polling the three below every 5 s |
| `GET /api/status` | JSON: the picture (`shown_crc`, `held_crc`, `label`, `pending_crc`, `pending_label`, `paint_in_s`), the guard (`verdict`, `hold`, `since_last_s`, `keepalive_in_s`, `odometer`, `day_count`, `locked`, `painting_enabled`, `retry_in_s`), uploads (`last_upload`, `last_upload_from`, `uploads_accepted`, `uploads_rejected`), climate (`sensor_temp_c`, `sensor_humidity`, `warmth_c`, `room_temp_c`, `room_humidity`, `heat_index_c`, `since_paint_s`, `sensor_failures`), MQTT (`mqtt`, `mqtt_publish_age_s`, `mqtt_reconnects`), network, clock, uptime, memory, reset reason. A value with nothing to report is `null`, never absent |
| `GET /log` | the last 64 console lines, oldest first, repeats collapsed |
| `GET /errors` | the last 16 faults, kept apart so routine lines cannot evict them |
| `PUT /frame` | the push above |

The page is read-only. A paint holds the loop for about half a minute, during which requests
wait.

## MQTT

The frame is a Home Assistant device through MQTT discovery, with its own broker login.
**Publish only**: the frame subscribes to nothing, because the authenticated push is its one
input. Topics, unique ids and the device name are fixed once Home Assistant is keyed on them —
see "Two things that are not free to change" in `CLAUDE.md`.

| Topic | Retained | Payload |
|---|---|---|
| `inkwall/availability` | yes | `online` / `offline` (last will) |
| `inkwall/state` | yes | JSON: `refreshes`, `last_refresh` (ISO 8601 UTC or null), `verdict`, `hold`, `photo`, `rssi`, `uptime`; on change and every 5 minutes |
| `inkwall/climate` | yes | JSON: `temperature`, `humidity`, `heat_index` for the room; every minute |
| `homeassistant/sensor/ink_wall/<key>/config` | yes | discovery, one per sensor below |

Device `ink-wall`, identifier `ink_wall`. Sensors, with unique id `ink_wall_<key>`:
`temperature`, `humidity`, `heat_index`, `refreshes`, `last_refresh`, `verdict` (Guard verdict),
`hold`, `photo`, `rssi` and `uptime` (diagnostic). Entity ids follow, e.g.
`sensor.ink_wall_temperature`.

The climate values are the room's, corrected from the sensor inside the frame by one constant
(`include/climate.h`); the uncorrected readings stay on the status page.
