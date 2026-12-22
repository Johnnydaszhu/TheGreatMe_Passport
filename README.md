<p align="right">
  <strong>English</strong> · <a href="README.zh_CN.md">简体中文</a>
</p>

# TheGreatMe Passport

Turn an ESP32 voice device into a pocket terminal for TheGreatMe. View goals
and insights, record a log or talk to Headquarters. The companion app on
iPhone, iPad or Mac handles speech recognition, AI replies and sync over BLE.

## Choose your device

| Hardware | Project | Status |
| --- | --- | --- |
| FoloToy AI Passport | [ESP32-C3](#folotoy-ai-passport) | Original firmware with BLE Recovery |
| M5Stack StopWatch | [Round ESP32-S3 build](boards/m5stack/README.md) | Experimental, awaiting device tests |
| M5Stack CoreS3 and CoreS3-SE | [Landscape ESP32-S3 build](boards/m5stack/README.md) | Experimental, awaiting device tests |

![Off-screen StopWatch preview with sample data](assets/images/m5stack-stopwatch.png)

**Choose the matching build before flashing.** StopWatch and CoreS3 need
different memory settings. Follow the [M5Stack guide](boards/m5stack/README.md)
for those devices. The instructions below apply only to FoloToy.

## FoloToy AI Passport

![AI Passport terminal controls](assets/images/thegreatme-passport-terminal-callouts-16x9.png)

### Build it with one prompt

Copy this entire prompt into Codex, Claude Code, Cursor, or another coding agent:

```text
Set up and build TheGreatMe Passport for me:
https://github.com/Johnnydaszhu/TheGreatMe_Passport

Work autonomously and request permission only when the environment requires it.

1. Clone the repository, then read AGENTS.md, docs/development/environment-setup.md,
   and docs/development/build-and-test.md before making changes.
2. Use exactly ESP-IDF v5.5.3 with the esp32c3 target. Reuse a matching local
   installation or install it side by side without replacing other versions.
3. Run ./tools/validate.sh and fix only setup or build problems required to pass it.
4. If a FoloToy AI Passport is connected, discover its actual serial port, flash
   only build/FoloToy-AI-Passport.bin at 0x10000, and verify the flashed digest.
   Never erase flash or overwrite cardid at 0x356000 or Recovery at 0x700000.
5. Report Build, Host tests, Device tests, and Unverified separately, and show me
   the paths to both generated firmware files.

Do not change product behavior, commit, or push unless I explicitly ask.
```

### Everyday controls

- Hold the left button to power on or off.
- After 30 seconds without interaction, the screen dims. At 90 seconds the
  backlight turns off. Bluetooth stays available. Hold an arrow to record
  directly from standby, or tap it to wake the screen and navigate.
- Hold **UP** to talk to Headquarters; short-press it to stop a playing reply.
- Hold **↓** to save a log without a Headquarters reply. With app 6.1 or later,
  explicitly request a reminder with a task and time to set one. Earlier app
  versions only save the log.
- Tap **↑** on the dashboard to cycle through annual, monthly and weekly goals.
- Tap **↓** to read the next page of today's insight. The last page wraps to the first.
  Each log takes one card, newest first. The host removes speech fillers and
  repeated phrases for the preview and marks omissions with an ellipsis. The
  app's daily insight follows when available. The device shows up to 32 cards.
  TheGreatMe keeps the full transcripts.
  Update TheGreatMe on the connected host to use insights and logging.
- Short-press **OK** to change theme; double-press it to open Settings. A custom
  screen color can be picked in TheGreatMe settings.
- In Settings, press **UP/DOWN** to raise/lower volume by 10% (0% mutes),
  **OK** to change theme, and double-press **OK** to return. Volume is saved
  after a short pause and used for replies and recording cues after restart.

### Output and safety

- `build/FoloToy-AI-Passport-full.bin` — verified merged image for distribution.
- `build/FoloToy-AI-Passport.bin` — application image for safe app-only flashing.
- Never erase a provisioned Passport; its identity and permanent Recovery must remain.

The TheGreatMe app (iPhone, iPad or Mac) is required for synchronization, recognition, AI
replies, and reply audio. Detailed setup, protocol, hardware, and contribution
documentation lives in [`docs/`](docs/). This downstream project is based on
[`FoloToy/ai-passport`](https://github.com/FoloToy/ai-passport) and uses the
[MIT License](LICENSE).
