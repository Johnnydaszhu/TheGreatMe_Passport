<p align="right">
  <strong>English</strong> · <a href="README.zh_CN.md">简体中文</a>
</p>

# TheGreatMe on M5Stack

**Experimental.** This ESP-IDF project builds two ESP32-S3 images. The
previews use the terminal's LVGL code, embedded fonts and sample records.
Pairing, sound, touch and power behavior still need testing on each device.

| Device | Display | Build choice | PSRAM |
| --- | --- | --- | --- |
| [StopWatch C152](https://docs.m5stack.com/en/core/StopWatch) | 466 × 466 round AMOLED | `StopWatch` | Octal |
| [CoreS3 K128](https://docs.m5stack.com/en/core/CoreS3) | 320 × 240 landscape | `CoreS3` | Quad |
| [CoreS3-SE](https://docs.m5stack.com/en/core/CoreS3-SE) | 320 × 240 landscape | `CoreS3` | Quad |

All three have 16 MB flash and 8 MB PSRAM. The bootloader initializes memory
before board detection. Choose the matching image before flashing.
The original [FoloToy AI Passport](../../README.md) uses its own ESP32-C3 project.

![StopWatch dashboard, logging and green theme](../../assets/images/m5stack-stopwatch.png)

![CoreS3 dashboard, voice capture and settings](../../assets/images/m5stack-cores3.png)

## Build

Use ESP-IDF v5.5.3 with the `esp32s3` tools installed. If the installation
only includes C3 tools, run `./install.sh esp32c3,esp32s3` in the ESP-IDF
directory, then source its `export.sh` in the build shell. From the repository
root, run the host checks and build both images.

```bash
./tools/validate.sh --static
./tools/validate.sh --m5stack
```

For a single device, run just its build command from `boards/m5stack`.

```bash
idf.py -B build/StopWatch -D PASSPORT_BOARD=StopWatch build
idf.py -B build/CoreS3 -D PASSPORT_BOARD=CoreS3 build
```

The applications are `build/StopWatch/TheGreatMe-StopWatch.bin` and
`build/CoreS3/TheGreatMe-CoreS3.bin`. Each directory also holds its own
bootloader, partition table and `flash_args`. Keep each set together.

## Install on a development device

Back up any factory firmware and data you need and verify the model and serial
port. This operation replaces the bootloader, partition table and application
on the chosen device. Only run **one** line below, from `boards/m5stack`,
after replacing `PORT` with the verified USB port.

```bash
idf.py -B build/StopWatch -D PASSPORT_BOARD=StopWatch -p PORT flash monitor
idf.py -B build/CoreS3 -D PASSPORT_BOARD=CoreS3 -p PORT flash monitor
```

Never flash an application file at address zero. Keep these images out of
the FoloToy mini-program and Recovery workflow. Never use the root C3
build or an erase command on these devices as a shortcut.

## Use the terminal

Enable AI Passport in TheGreatMe on iPhone, iPad or Mac. The terminal uses
the same BLE service `A2B0` as the original. The app handles speech recognition,
AI replies and sync. The terminal needs no Wi-Fi credentials or API key.

| Control | Tap | Hold for 0.6 seconds |
| --- | --- | --- |
| A (yellow on StopWatch) | Cycle goals, stop playback or return from chat | Talk to HQ |
| B (blue on StopWatch) | Page through insights or return from chat | Save a log without an AI reply |

The touch targets work on both layouts. Wait for the start tone before
speaking, then release to send. In Settings, tap the theme name to change
colors, use +/− to change volume and tap Back to return. The watch ring
shows goal progress. Battery level appears at the top when available.

## Before marking a board verified

Check cold start, screen edges, touch registration, a full recording and reply,
a saved log, mute, stop playback, dim and wake, and encrypted reconnection
after restarting both sides. Record the exact board and revision. Check
microphone gain and speaker distortion separately for each audio circuit.

For another board, verify flash and RAM modes, display and touch drivers,
power rails, microphone and amplifier support first. Keep hardware changes in
[the BSP](../../components/bsp/src/bsp_m5stack.cpp). Reuse the terminal,
encrypted link, host arbitration, and ADPCM codec in [main](../../main/).
Add coverage for new layouts or gestures to the [host tests](../../tests/test_passport_touch.c).
