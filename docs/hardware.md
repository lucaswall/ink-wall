# The board

Waveshare **ESP32-S3-PhotoPainter**: an ESP32-S3-WROOM-1-N16R8 driving a 7.3″ E Ink
Spectra 6 panel, in a solid wood frame with a rotating stand and a hook hanger.

For the panel itself — limits, registers, framebuffer format — see `docs/epaper.md`.

## What is on it

| Block | Part | Notes |
|---|---|---|
| MCU | ESP32-S3-WROOM-1-N16R8 | LX7 dual-core 240 MHz, **16 MB flash, 8 MB octal PSRAM**, WiFi 2.4 GHz + BLE 5, PCB antenna |
| Panel | 7.3″ E Ink Spectra 6 | 800 × 480, six colours, full refresh only, ~25 s |
| PMIC | AXP2101 | The board's marketing calls it "TG28"; the register map and the vendor driver are AXP2101. DC1 and ALDO1–4 all 3.3 V; the panel rail is ALDO4 |
| RTC | PCF85063 | Plus a header for a backup cell |
| Environment | SHTC3 | Temperature and humidity — the guardian's temperature gate reads this |
| Audio in | ES7210 | Four-channel ADC on a dual analog microphone array, with an AEC reference channel |
| Audio out | ES8311 → NS4150B | Drives an 8 Ω 2 W speaker on a header |
| Storage | TF slot | microSD, 4-bit SDMMC, FAT32. "TF" is TransFlash, the pre-2005 name for microSD; the board is silkscreened `TF-CARD` and the vendor's docs use it throughout, so this one does too |

**The audio path is present and unused, deliberately.** It is capable hardware — a dual mic
array on a four-channel ADC with an echo-cancellation reference, and an amplified speaker — but
voice belongs on a device that can be rebooted and reflashed without interrupting anything, and
this one is a picture on a wall. The same reasoning rules out using the board as a Bluetooth
proxy: it would work, and it would make a photo frame load-bearing for something that is not.

**The TF card is unused too, and that is deliberate.** It is vendor-firmware infrastructure:
the stock image keeps its web assets, its sample photos and its configuration there. Our
firmware receives pictures over WiFi and holds its safety copy in flash, so nothing we run
depends on a card being present — which matters, because the card is removable and a
protection that a fingernail can defeat is not one.

Leave the card in the frame with its contents intact anyway. It is half of the route back to
the factory image, which is the only known-good state this device has.

## Pin map

**Always reason in GPIO numbers.** Nothing here is silkscreened with a `Dn`, and every
ESP32-S3 devkit tutorial assumes a different board.

```
EPD    DC=8   CS=9   SCK=10  MOSI=11  RST=12  BUSY=13   SPI3, 40 MHz, half-duplex
SDMMC  D0=40  D1=1   D2=2    D3=38    CLK=39  CMD=41    4-bit
I2C    SDA=47 SCL=48                                    ES8311, ES7210, AXP2101, PCF85063, SHTC3
I2S    MCLK=14 BCLK=15 WS=16 DOUT=17  DIN=18            24 kHz in and out
Audio  PA enable=7
LEDs   red=45 (PWR)   green=42 (ACT)
Keys   BOOT=0  KEY=4  PWR=5
AXP    IRQ=21  CHGLED=3
```

`BUSY` is **low while the panel is working** and released high when it finishes. The vendor
driver waits on it with an untimed `while(1)`; ours times out — see `docs/epaper.md`.

Both codecs share one I²S bus and only one device can drive BCLK/LRCLK. That constrains any
future audio work and is recorded here so it does not have to be rediscovered.

## Headers

Three MX1.25 2-pin headers, easy to confuse:

| Header | For |
|---|---|
| Speaker | 8 Ω 2 W driver, shipped with the frame |
| Battery | 3.7 V Li cell, optional and not fitted |
| RTC | Backup cell — **rechargeable only.** The circuit charges whatever is on it, so a primary cell here is a hazard |

## Controls and indicators

| Control | Behaviour under vendor firmware |
|---|---|
| PWR | Click = system power on. Long press = power off |
| BOOT | Held while powering on = download mode. Otherwise application-defined |
| KEY | Application-defined |
| Red LED | Vendor firmware uses it for "ready for input" |
| Green LED | Vendor firmware blinks it during a panel refresh |

Only the download-mode combination is fixed in hardware: power off, then hold BOOT and click
PWR.

## USB

Native USB-serial-JTAG on the S3 itself — **no CH340, no bridge chip, no driver to install**.
The port is `/dev/cu.usbmodem*` on macOS and `/dev/ttyACM*` on Linux, and it appears as
VID:PID `303a:1001`.

The consequence that matters day to day: **the USB device is the CPU**. Any reset — a
reflash, a panic, a watchdog — detaches the port and re-enumerates it a second later. A
serial reader sees the connection drop rather than a quiet gap, and `pio device list` can
show nothing at all for a moment after a reset. That is normal.

## Assembly

The frame ships assembled with the TF card fitted and a protective mask on the panel.

1. Peel the mask.
2. The back panel unclips with the triangular tool that ships in the box.
3. Connect the speaker to the speaker header if audio is ever wanted.
4. Power off (hold PWR 5 s) and disconnect USB before removing the TF card.

Waveshare publishes no written assembly guide; the wiki section is empty.
