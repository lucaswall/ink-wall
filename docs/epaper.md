# The panel

7.3″ E Ink **Spectra 6 (E6)**, 800 × 480, 0.2 mm pitch, 160 × 96 mm active area. Six
colours, two grey levels (which is to say none), **full refresh only — there is no partial
or fast mode**, ~25 s per refresh, and a visible flicker cycle throughout that is normal.

What the panel can and cannot be asked to do, and the registers that ask it. Read it before
touching the display driver or `include/refresh_guard.h`.

## The safety envelope

From the vendor's colour e-paper precautions and the panel user manual. These are limits,
not preferences, and violating them damages the panel in ways the documentation describes as
unrepairable.

| Constraint | Limit | What happens otherwise |
|---|---|---|
| Minimum interval between refreshes | **≥ 180 s** | Cycling faster stresses the pigment film |
| Maximum time holding one image | **≤ 24 h** | "The screen will burn and it is difficult to repair" |
| Idle state | **asleep or powered off** | "Will remain in a high voltage state for a long time, which will damage the e-Paper and cannot be repaired" |
| Before long storage | **clear to white** | Colour set retention |
| Operating temperature | **0 → +50 °C** | The waveform is temperature-compensated; outside the range it is wrong |
| Storage temperature | −25 → +60 °C | |

Two mechanical facts that shape the driver:

- Once the panel is in deep sleep, **image data sent to it is ignored** until it is
  re-initialised.
- Deep sleep (`0x07`) is exited **only by a hardware reset**. There is no SPI wake.

There is **no published cycle-life figure**. The panel user manual's reliability section
reads `TBD`. E Ink's marketing quotes "8,000 to 20,000 refresh cycles per battery charge",
which is a power figure and says nothing about how many refreshes the film survives. We
therefore count every refresh and assume the budget is finite and unknown.

## How solid are these numbers

Worth knowing, because two of them are load-bearing in the firmware and they are not equally
well founded. The table above is the vendor's, and the vendor's wording is a template applied
across their entire e-paper range — including monochrome panels with capabilities this one does
not have.

**The idle-state rule is the hard one.** "Will remain in a high voltage state ... and cannot be
repaired" is unambiguous, it is about the driver rather than the film, and it is the one the
vendor's own firmware violates. Treat it as absolute.

**The 180 s interval is guidance with a plausible mechanism, not a measured cliff.** Nothing in
the panel manual states a damage threshold; the electrical sections are largely `TBD`. Two
mechanisms make it credible anyway. The pigments need time to settle after a multi-phase drive.
And the waveform is temperature-compensated, while 25 seconds of high-voltage driving warms the
panel — so back-to-back updates run a waveform calibrated for a temperature the panel is no
longer at. We comply because it costs us nothing at an hourly cadence, not because we have
proof.

**Why a Kindle does not have this problem.** It is a different display doing a different thing.
Carta is monochrome — two pigment species — and a page turn is a **partial refresh**: a short,
low-stress waveform the panel is rated for at sub-second intervals. The occasional full-screen
black flash a Kindle does is not a bug; it is the periodic full refresh that clears the ghosting
partial refreshes accumulate. **Spectra 6 has no partial mode at all** (the vendor FAQ: "Does
this screen support fast refresh? No"). Every update we can perform is the expensive one — six
pigment species of differing charge, driven through fluid over ~25 s. A Kindle does a cheap
operation often and an expensive one rarely. We only have the expensive one.

**The 24 h maximum is the weakest claim in the table, and "the screen will burn" overstates
it.** Image sticking is a real mechanism, but the literature attributes it mainly to
*accumulated partial refreshes* without an intervening full refresh — which is precisely what
this panel cannot do. More decisively: long-term electronic shelf labels and retail signage are
E Ink's flagship applications for Spectra 6, and those hold one image for weeks or months. A
panel that burned after a day could not be sold for that. The 24 h line is the same boilerplate
the vendor applies to partial-refresh monochrome panels, where "the residual image may become
permanent" is a genuine risk.

So the keepalive below is not burn protection. Keep reading — it earns its place for a
different and better reason.

## What the vendor firmware does about all this

Nothing — verified by reading Waveshare's driver (`display_bsp.cpp`, 848 lines) and all three
of its modes. Worth knowing because that driver is this project's hardware reference, so the
gaps have to be filled deliberately rather than inherited:

- The refresh sequence is `POWER_ON (0x04)` → `DISPLAY_REFRESH (0x12)` → `POWER_OFF (0x02)`.
  Powering off after the refresh is correct as far as it goes.
- **`DEEP_SLEEP (0x07)` appears nowhere in the tree.** The panel is never put into the state
  its own documentation demands for idle.
- `EPD_Init()` ends with `POWER_ON` and then only clears the framebuffer, so between init and
  the first refresh the panel sits powered and idle — precisely the prohibited state.
- No minimum-interval check anywhere. The upload endpoint refreshes on arrival; ten uploads
  in ten seconds are ten refreshes in ten seconds.
- No 24-hour keepalive. Left alone, it holds one image indefinitely.
- The busy wait is `while(1)` with no timeout — a panel that never releases `BUSY` hangs the
  task forever.
- Nothing counts refreshes across reboots, so a boot loop is a refresh loop.

## The guarded refresh sequence

Every repaint, without exception:

```
guard.evaluate(input)           →  refused, with a reason, or permitted
  hardware reset (RST high 50 ms, low 20 ms, high 50 ms), wait BUSY
  full init sequence, ending POWER_ON 0x04, wait BUSY
  DATA_START    0x10   framebuffer over SPI
guard.record(input)             →  ledger written to NVS; if the write fails, nothing refreshes
  POWER_ON      0x04   wait BUSY
  DISPLAY_REFRESH 0x12  wait BUSY   (~25 s)
  POWER_OFF     0x02   wait BUSY
  DEEP_SLEEP    0x07 A5
```

The panel is initialised immediately before use and asleep immediately after, every time.
There is no "keep it warm for the next one" — that is the prohibited state, and the init
sequence costs well under a second against a 25-second refresh. Init ends in `POWER_ON`
because the vendor's does; what follows it is a 50 ms data load, not the long powered idle the
precautions forbid.

The ledger is written **before** the refresh command goes out. A crash mid-refresh loses the
image, never the count; a refresh that then fails has still been counted, which is the right
way to be wrong.

At boot, before anything else touches the panel, the controller is reset and put into deep
sleep. The firmware that ran before may have left it powered — the vendor's does.

## The guardian's rules

Implemented in `include/refresh_guard.h` as pure logic with an injected clock, so `make test`
covers every case without touching glass.

1. **Hard floor: 300 s** between refreshes, measured against a monotonic clock *and* the
   NVS-persisted timestamp, so a reboot cannot reset it. The vendor limit is 180 s; the extra
   is margin, and the operational setting is far slower than either.

   The stamp is only as good as the clock that wrote it. Until a clock is trusted, **uptime
   stands in for it**: the last refresh happened during this boot or before it, so uptime is a
   lower bound on the time since. A reboot therefore restarts the floor and the keepalive
   rather than clearing them, and every error runs towards "too soon", never towards
   "overdue". The stamp is used only while it describes the most recent refresh, and only
   while it is no more than an hour ahead of the clock: a stamp further ahead was written by a
   wrong clock, and waiting for real time to reach it would hold off the keepalive for days.
2. **Keepalive: 20 h, and the firmware does it itself.** This rule is **precautionary, not
   protective**, and it is worth being exact about that because two better-sounding
   justifications do not hold up.

   *Not burn protection.* See above: shelf labels hold one image for months.

   *Not a self-test either.* An MQTT heartbeat proves the device is alive every minute for
   free, a CRC proves the held copy is intact without painting anything, and `make test` proves
   the guard. The frame repaints hourly in normal operation, so a dead panel surfaces within
   the hour regardless. The keepalive only fires after twenty silent hours, and what matters
   then is that the *server* is dead — which monitoring reports sooner and cheaper.

   **What actually justifies it is the asymmetry.** Pigment sedimentation and aggregation in a
   suspended-particle fluid is real physics; the argument above says it operates on months
   rather than a day, not that it is zero. The vendor says 24 h. Their manual's reliability
   section says `TBD`. If that judgement is wrong the panel is ruined, it cannot be replaced
   separately from the frame, and there is no datasheet to appeal to. If it is right, the cost
   of having been careful is one extra refresh per multi-day outage — which in normal operation
   is never, because hourly updates reset the clock long before twenty hours.

   Unbounded unrecoverable downside, rounding-error cost, incomplete datasheet. That is when
   you buy the insurance.

   One genuine secondary benefit, which is not the reason but is worth having: the repaint is
   the only thing that ever exercises the recovery path. A held copy that has never been read
   back is not a backup.

   Stretching the interval was considered — if the mechanism is months-scale, 7 days would be
   equally precautionary at a seventh of the cost. Rejected: it fires approximately never as it
   is, so stretching buys nothing measurable and forfeits literal vendor compliance for it.

   It also has to be the firmware's own job, because the obvious implementation is a permission
   — "unchanged content may now be repainted" — which leaves it depending on something else
   choosing to act, and the things that would choose are exactly the ones presumed dead.

   So the firmware repaints **on its own, unprompted, from its own copy**:

   - After every successful paint, the packed framebuffer is written to **flash**, in its own
     data partition (`held`, 192,000 bytes). Writing it is part of the paint, not a follow-up.
     `partitions.csv` carries it (`held`, data subtype `0x40`, 256 KB), stored as the IWF1
     file the server sent so it carries its own CRC. Boot loads it; the test card is the
     fallback when it is missing or fails its CRC, and is never itself held.
   - `RefreshGuard::hold_state()` returns `Due` at 20 h. The main loop must then repaint from
     that copy with no network involved. 20 h leaves four hours of slack under the vendor's
     limit — enough for a stuck loop to recover on its own, and enough to retry the repaint if
     the first attempt fails.
   - `Critical` at 24 h means the repaint was owed and did not happen — the self-test did not
     run. That is a liveness fault, not a damage alarm: raise it because the frame has stopped
     proving it works, not because the panel is about to be ruined.

   **Flash, not the TF card.** The card is removable, optional, and vendor-firmware
   infrastructure — our firmware has no other use for it. A mitigation that stops working when
   somebody pops the card out with a fingernail is not a mitigation. Flash is soldered, always
   present, and at roughly 24 writes a day a 100k-cycle endurance figure is measured in
   decades. The partition table is `partitions.csv`: the core's 16 MB layout, byte for byte
   where it matters (`nvs` holds the ledger), with `held` in place of the unused SPIFFS.

   **The ladder, when the repaint cannot happen as intended:**

   1. Repaint the held frame from flash. This is the normal path and needs nothing else alive.
   2. If that read fails — corrupt partition, bad CRC — **leave the picture up** and raise the
      fault. Blanking a family photo to avoid a hazard shelf labels demonstrate is not there
      would destroy the thing the device exists for. Clearing to white is a decommissioning
      command, run deliberately before storage.
   3. If a physical gate is refusing (too cold, locked out, settling), do nothing but escalate.
      Immediate harm outranks slow harm, and here the slow harm is close to nil.

   **When the obligation meets a physical gate, the gate wins.** A repaint below 5 °C is
   immediate harm and the hold limit is slow harm, so `Due` does not override the temperature
   gate, the boot-settle window, or the daily lockout. It escalates instead: the loop reports
   that the panel is overdue and being refused, and a human resolves it. A guard that could be
   overridden by another rule inside the same firmware is not a guard.

   The 4-hour gap between `Due` and `Critical` exists precisely so that this escalation has
   somewhere to happen before damage starts.
3. **Panel sleep is mandatory** — the sequence above. If init happens and no refresh follows
   within 30 s, sleep it anyway.

   **What the panel shows is known.** The CRC32 of the last frame painted successfully is kept
   in NVS beside the ledger, and "content changed" is that comparison. It is what lets a reflash
   of the same picture spend nothing.
4. **BUSY watchdog: 90 s.** On timeout: power off, sleep the panel, back off exponentially,
   report the fault. Never retry immediately.
5. **Temperature gate: 5 → 45 °C** from the SHTC3, inside the panel's 0–50 °C spec with
   margin. Refuse and log outside it. The sensor sits inside the frame and reads warmer than the
   room; the panel is somewhere between the two. The gate refuses when either the sensor's own
   reading or the room estimate derived from it (`include/climate.h`) is out of range, so it is
   never less cautious than gating on one of them.
6. **Boot-loop lockout.** Rolling counters in NVS: refuse everything above 60 refreshes in a
   day — the floor already caps an hour at 12 — and stay refused until a human clears it. This
   is the one rule that turns a firmware bug from a dead panel into an annoyance. The day
   window needs a trusted clock; until one exists, the floor and the settle window are what
   bound a reboot loop. A window that starts after the current time was opened by a wrong clock
   and restarts, rather than never rolling.

   **Boot-loop brake.** The floor and the daily cap lean on the wall clock across reboots, and
   a clock racing ahead on every boot of a crash loop would satisfy both. The brake uses uptime
   alone: a refresh in the first 30 minutes of a boot is *early*, and after six early refreshes
   in a row a boot waits out the full 30 minutes before refreshing. A loop cannot survive that
   long. A refresh made later in a boot ends the streak by itself, so no human has to clear it.
7. **Odometer**, monotonic, in NVS, published as a sensor. See "Two things that must not
   change" in `CLAUDE.md`.
8. **Clear to white** is a command, never automatic.

## Framebuffer format

Four bits per pixel, two pixels per byte, high nibble first — 800 × 480 ÷ 2 = 192,000 bytes,
which lives in PSRAM. Colour indices:

| Index | Colour | Nearest sRGB |
|---|---|---|
| 0 | Black | `#000000` |
| 1 | White | `#FFFFFF` |
| 2 | Yellow | `#FFFF00` |
| 3 | Red | `#FF0000` |
| 4 | *unused* | |
| 5 | Blue | `#0000FF` |
| 6 | Green | `#00FF00` |

Index 4 is not a colour. Sending it is undefined; the encoder must never emit one.

Dithering happens on the server, not here — see `docs/protocol.md`. The device receives
pixels that are already exactly one of the six and does no colour work beyond packing
nibbles.

**So does rotation.** The frame is physically portrait — 154 mm wide by 214 mm tall, with the
panel's 160 mm long axis running vertically — but the panel scans 800 × 480 whichever way it
is standing. The buffer written here is always panel-native; the server sends rows already in
scan order. Nothing in this driver knows which way up the picture is, and that is deliberate:
a rotation the device does not perform is a rotation that cannot be wrong.

## Init sequence

Taken from the vendor driver, which is the only public description of this panel's
registers. Reproduced here because a magic sequence with no home is the first thing to rot:

```
0xAA  49 55 20 08 09 18      undocumented vendor unlock
0x01  3F                     power setting
0x00  5F 69                  panel setting
0x03  00 54 00 44            power off sequence
0x05  40 1F 1F 2C            booster soft start — phase A
0x06  6F 1F 17 49            booster soft start — phase B
0x08  6F 1F 1F 22            booster soft start — phase C
0x30  03                     PLL control
0x50  3F                     VCOM and data interval — also sets border colour
0x60  02 00                  TCON
0x61  03 20 01 E0            resolution: 800 × 480
0x84  01
0xE3  2F
```

`0x06` is sent again between `POWER_ON` and `DISPLAY_REFRESH`; the vendor driver does this
and the reason is not documented. Do not remove it without a panel to test on.

`0x50` sets the border colour. A border that flashes a colour on every refresh is this
register, not a fault.
