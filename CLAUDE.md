# ink-wall

Firmware for a colour e-paper photo frame — a Waveshare ESP32-S3-PhotoPainter. A server on the
local network pushes it a finished photograph, and it paints it through its guardian, unattended.

The server does the picture work: choosing, cropping, dithering, rotating. The frame writes the
finished framebuffer to the panel and keeps a copy so it is not helpless when the network is.

See `docs/hardware.md` for the board, `docs/protocol.md` for the wire contract,
`docs/epaper.md` for what the panel tolerates.

---

## RULE 0 — THIS REPOSITORY WILL BE PUBLIC

It is private today and will be published later. Write every file as if it were already
public, including commit messages — a value pushed once cannot be recalled. This rule
outranks convenience, and it applies to code, comments, commit messages, docs, and issue
text.

**Never commit, in any file or commit message:**

- WiFi SSIDs or passwords, MQTT usernames/passwords, API tokens, OTA passwords
- IP addresses of real hosts — LAN, VPN/Tailscale, or public. Use `<SERVER_IP>` or RFC 5737
  documentation addresses (`192.0.2.x`) in examples
- Hostnames of real machines, and the owner's home network topology
- MAC addresses, and the ESP's chip ID
- Home Assistant instance URLs, long-lived tokens, or entity registries dumped verbatim
- **Photographs, or anything derived from them.** This device exists to display pictures of
  a family in their house. A test image, a dithered BMP checked in "to have a fixture", a
  thumbnail in a doc — all of it is out. Test fixtures are generated patterns, never photos
- Floor plans, geolocation, the room the frame stands in, anything identifying the address
- Personal names, email addresses, phone numbers, purchase references — **except the
  copyright line in `LICENSE`**, which names the author deliberately

**Where site-specific values go instead:** `local/` — the whole directory is gitignored
except its README. Put real IPs, credentials and personal notes in `local/site.md`. Never
`git add -f` anything under `local/`. Secrets that must reach the firmware go in
`include/secrets.h` (gitignored), with `include/secrets.h.example` committed carrying
placeholders only.

**Keep the docs generic.** A reader with the same hardware should be able to follow them
without learning anything about the author's house.

---

## RULE 1 — THE GUARDIAN IS THE PRODUCT, NOT A CEREMONY

**The guardian binds the firmware.** Every refresh the frame makes on its own goes through
`RefreshGuard`, and its limits in `GuardLimits` are product behaviour for a frame that runs
unattended for years. Do not widen them to make development faster: `make test` exercises every
case in microseconds, which is what `test/` is for.

**The agent is free to use the hardware.** Repainting the panel, flashing test firmware, pushing
test frames and erasing NVS when the work needs it are all allowed. The panel's cycle life is
unknown but not precious enough to slow the work down. The frame stands on a shelf with no cable
on it, so every flash is `make ota` from the server.

**The refresh count is not a budget the agent guards.** Do not report the odometer back after
routine work, and do not narrate that a flash spent no refresh: it turns a property of the
firmware into a custody log and reads as though something fragile were happening. Mention a
repaint only when it would otherwise be misread — the hourly reel changing the picture
mid-session, say.

**The invariant worth keeping:** *a reflash does not repaint what the panel already shows.* The
CRC of the painted frame is kept in NVS beside the ledger, so a boot that would paint the same
frame waits for the keepalive; and without a trusted clock, uptime stands in for one. It is what
makes a normal reflash free, and a frame in the field should never burn a refresh on an update.

---

## Two things that are not free to change

1. **How the firmware treats the NVS refresh ledger.** The firmware only ever moves its
   counters forward, and the guardian's rate limits read them, so that a firmware bug cannot
   rewind its way into a refresh loop. `include/refresh_ledger.h` states the rule and
   `test/test_refresh_guard/` pins it. The count itself is an approximate service record, not
   an audit trail: erasing NVS during development is acceptable when the work needs it.
2. **The MQTT topics, unique ids and device names** in `src/mqtt.cpp`. Home Assistant is keyed
   on them, so they are a published interface: new topics may be added, existing ones are not
   free to change.

## Hardware

Waveshare **ESP32-S3-PhotoPainter**: ESP32-S3-WROOM-1-N16R8 (16 MB flash, 8 MB octal PSRAM)
driving a 7.3″ E Ink **Spectra 6** panel, 800×480, six colours, ~25 s per full refresh and
**no partial or fast refresh mode**.

Also on the board: AXP2101 PMIC, PCF85063 RTC, SHTC3 temperature/humidity, ES7210 4-channel
ADC on a dual microphone array, ES8311 + NS4150B driving an 8 Ω speaker, and a 4-bit SDMMC
TF slot. Only the panel, the PMIC and the sensor are in scope; the audio path is present but
unused — see `docs/hardware.md`.

### Pin map

**Always reason in GPIO numbers.** Nothing on this board is silkscreened with a `Dn`.

```
EPD    DC=8   CS=9   SCK=10  MOSI=11  RST=12  BUSY=13     (SPI3, 40 MHz, half-duplex)
SDMMC  D0=40  D1=1   D2=2    D3=38    CLK=39  CMD=41      (4-bit)
I2C    SDA=47 SCL=48        (ES8311, ES7210, AXP2101, PCF85063, SHTC3)
I2S    MCLK=14 BCLK=15 WS=16 DOUT=17  DIN=18
LEDs   red=45 (PWR)  green=42 (ACT)
Keys   BOOT=0  KEY=4  PWR=5
AXP    IRQ=21  CHGLED=3
Audio  PA enable=7
```

`BUSY` is **active low while busy** — the panel releases it high when the refresh completes.
A `while(1)` wait on it is how the vendor driver hangs forever on a stuck panel; ours times
out.

### USB is native, not a CH340

The ESP32-S3 has USB-serial-JTAG on-chip. The port is `/dev/cu.usbmodem*` on macOS, not
`/dev/cu.usbserial*`. **None of the CH340 lore from the ESP8266 projects applies here** — no
third-party driver is involved, and there is nothing to uninstall. `ARDUINO_USB_CDC_ON_BOOT`
is set in `platformio.ini`; without it the banner goes to a UART nobody is reading.

To force download mode: power off (hold PWR 5 s), then hold BOOT and click PWR.

## Commands

`make help` lists everything. The common ones:

| Task | Command |
|---|---|
| Build | `make build` |
| Flash over WiFi | `make ota OTA_HOST=ink-wall.local` |
| Unit tests (desktop) | `make test` |
| RULE 0 scan (always before publishing) | `make check` |
| Symbol index for clangd | `make compiledb` |

There is no `erase` target; erasing is a deliberate one-off, not a routine step.

## The frame is on a shelf

It is powered, on WiFi, and painting hourly. Nothing is plugged into it, so **`make ota` is
how firmware reaches it**, and the status page and MQTT are how it is inspected — see
`docs/protocol.md`. A flash that fails leaves the frame running the image it has; it does not
brick quietly.

`make upload`, `make run`, `make ports` and `make log` exist for a frame carried to a desk and
put on a cable. Two things bite when that happens. One process owns `/dev/cu.*` at a time, so a
live reader makes the upload fail with `Errno 35` and PlatformIO will not stop it for you
(platformio-core#384). And `pio device monitor` needs a TTY on stdin, so from a tool call it
dies with `termios.error` and orphans a process holding the port (platformio-core#5113);
`.claude/settings.json` denies it. Use `make log` (`tools/serial_log.py`), which reads for a
bounded time, reopens the port across the resets that detach it, and always closes.

## Where the work happens

The server on the local network runs the image service and flashes the frame over WiFi; it has
the workspace, the credentials and the network position. The Mac is a second checkout of this
repo with the same toolchain.

Both carry a `CLAUDE.local.md` — gitignored, machine-specific — saying which host you woke up
on and what is reachable from it. **Read it first.** If it is missing, you are on a machine
nobody has set up: say so rather than guessing.

## Conventions

**`docs/code-standards.md` is binding on every change.** Read it before writing code. The
rules that get broken most often:

- **Minimal.** Smallest thing that works. No abstraction or option for a use case that does
  not exist yet. Comments explain **why**, not what.
- **No dead things.** No commented-out code, no unused files, headers or targets. Delete
  them in the same commit that makes them dead — a future agent cannot tell a deliberate
  leftover from an oversight.
- **Test first** for anything with a definable input and output. Pure logic goes in a header
  under `include/` and is tested by `make test`; `src/` is hardware and is verified by
  looking at the board. The guardian is pure logic on purpose.
- **Never leave the repo dirty.** Commit and push a finished set of changes before moving
  on, and decide tracked-or-gitignored for a new file the moment it appears.
- No git tags. Use the commit log to find a working state.
