# ink-wall

Firmware for a colour e-paper photo frame — a Waveshare ESP32-S3-PhotoPainter. A server on the
local network pushes it a finished photograph, and it paints it through its guardian, unattended.

The server does the picture work: choosing, cropping, dithering, rotating. The frame writes the
finished framebuffer to the panel and keeps a copy so it is not helpless when the network is.

See `docs/hardware.md` for the board, `docs/protocol.md` for the wire contract,
`docs/epaper.md` for what the panel tolerates, `docs/roadmap.md` for the rungs.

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
test frames, erasing NVS when the work needs it, and using OTA are all allowed. The panel's cycle
life is unknown but not precious enough to slow the work down. USB is the default while the
cable is attached because it is faster; OTA is a convenience, not a gate.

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
2. **The MQTT topics, unique ids and device names**, once Home Assistant is keyed on them. New
   topics may be added; existing ones are not free to change.

## Hardware

Waveshare **ESP32-S3-PhotoPainter**: ESP32-S3-WROOM-1-N16R8 (16 MB flash, 8 MB octal PSRAM)
driving a 7.3″ E Ink **Spectra 6** panel, 800×480, six colours, ~25 s per full refresh and
**no partial or fast refresh mode**.

Also on the board: AXP2101 PMIC, PCF85063 RTC, SHTC3 temperature/humidity, ES7210 4-channel
ADC on a dual microphone array, ES8311 + NS4150B driving an 8 Ω speaker, and a 4-bit SDMMC
TF slot. Only the panel, the PMIC and the sensor are in scope; the audio path is present but
unused — see `docs/roadmap.md`.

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
| Find the port | `make ports` |
| Build | `make build` |
| Flash over USB | `make upload` |
| Flash over WiFi | `make ota OTA_HOST=ink-wall.local` |
| Flash, then read the banner | `make run` |
| Unit tests (desktop) | `make test` |
| Read serial (safe from a tool call) | `make log` |
| RULE 0 scan (always before publishing) | `make check` |
| Symbol index for clangd | `make compiledb` |
| Serial monitor (human, own terminal only) | `pio device monitor` |

There is no `erase` target; erasing is a deliberate one-off, not a routine step.

## The serial port is a single-holder resource

One process owns `/dev/cu.*` at a time. A live monitor makes upload fail with
`Could not exclusively lock port ... [Errno 35]`. PlatformIO will not stop it for you
(platformio-core#384, wontfix). Stop any reader before flashing, and never end a session
with one running. `lsof /dev/cu.usbmodem*` finds the holder.

## Never run `pio device monitor` from a tool call

It dies with `termios.error: (25, 'Inappropriate ioctl for device')` whenever stdin is not a
TTY, which is always true for an agent Bash call (platformio-core#5113, open). A foreground
call that times out gets backgrounded rather than killed, leaving an orphan holding the
port. `.claude/settings.json` denies it. Do not pass `-t monitor` to `pio run` either. Use
`make log` (`tools/serial_log.py`), which reads for a bounded time and always closes.

**A USB-serial-JTAG port disappears when the chip resets** — unlike a CH340, the USB device
*is* the chip. A reflash or a crash drops the node and it comes back a moment later, so a
reader must reopen rather than assume the port is gone. `serial_log.py` handles this.

## Two development hosts

Development starts on the Mac over USB and moves to the server once OTA works. Both have a
`CLAUDE.local.md` — gitignored, machine-specific — saying where you are, what is reachable
from there, and what is not. **Read it first.** If it is missing, you are on a machine
nobody has set up: say so rather than guessing.

The short version: the Mac has the USB port and no workspace; the server has the workspace,
the credentials and the network position, and no USB. `make upload` only works where the
cable is; `make ota` works from either.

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
