<p align="right">
  <strong>English</strong> · <a href="README.zh_CN.md">简体中文</a>
</p>

# TheGreatMe for AI Passport and AI Buddy

| Device | Download | Install and use |
| --- | --- | --- |
| **AI Buddy X622** | [Download 1.1.0 · thegreatme.xapp](https://github.com/Johnnydaszhu/TheGreatMe_Passport/releases/download/v1.1.0-ai-buddy/thegreatme.xapp) | [Open web installer](https://site.flashbot5.com/install) · [Illustrated guide](ai-buddy/README.md) |
| **AI Passport** | [Download firmware 0.5](https://github.com/Johnnydaszhu/TheGreatMe_Passport/releases/tag/v0.5-thegreatme-passport) | [Connection and controls](#connect-and-use) |

## AI Buddy quick install

Requires an X622 with XApp API 2.19 and TheGreatMe 6.1 or later. No build is needed. The device keeps its original OS.

1. Download `thegreatme.xapp` above. Leave Buddy on the clock face and connect it to your computer with a USB data cable.
2. Open the web installer on your computer, choose **Install app**, connect the device and select the downloaded `.xapp`. Do not select the Passport `.bin` firmware.
3. Disconnect the web serial port after installation. Open **The Great Me** on Buddy, enable **AI Buddy** in TheGreatMe settings on iPhone, iPad or Mac and follow the pairing prompt.

## AI Passport firmware

Turn AI Passport into a pocket terminal for TheGreatMe. Hold **UP** to talk to HQ or
**DOWN** to save a log. The dashboard shows your goals and next action. Scheduled
reminders already on the Passport work offline.

[Download firmware 0.5](https://github.com/Johnnydaszhu/TheGreatMe_Passport/releases/tag/v0.5-thegreatme-passport) ·
[AI Passport Community](https://ai-passport.folotoy.cn/plays/134/) ·
[Changelog](docs/CHANGELOG.md)

## Connect and use

Hold the left button to power on. Enable **AI Passport** in TheGreatMe settings on
your iPhone, iPad or Mac and accept the Bluetooth pairing prompt. Double-press OK
to check the connected device and firmware version **0.5** in Settings. Double-press
again to return. Voice, logging and sync require a compatible app. Only scheduled
reminders already synced to the terminal can fire offline.

| Control | Result |
| --- | --- |
| Tap UP on the dashboard | Cycle through weekly, annual and monthly goals |
| Tap DOWN on the dashboard | Page through your directive, today's logs and daily insight, then wrap to the first card |
| Hold UP, speak after the cue and release | HQ replies in text and audio. Tap UP to stop playback. Tap an arrow after playback to return home |
| Hold DOWN, speak after the cue and release | Save the transcript without an HQ reply. With app 6.1, explicitly request a reminder with a task and time to set one |
| Press OK | Switch themes. You can also pick a screen color in the app |
| Double-press OK | Enter or exit Settings. Use UP and DOWN there to adjust volume in 10% steps. Zero mutes audio. Changes save automatically |

- One tone confirms message delivery, two rising tones confirm a saved log and two
  falling tones signal failure. Wait for the recording cue during reconnection.
- A directive appears first when available. Today's logs follow, newest first,
  one card per log. The device shows up to 32 cards. The app keeps the full transcripts.
- A compatible iPhone or iPad app can sync up to eight scheduled action reminders
  for the next seven days. A reminder wakes the screen. Tap a front button to dismiss it.
  The chime stays silent during recording, playback or mute. After restarting the
  Passport, reconnect to sync the schedule again.
- The screen dims after 30 idle seconds and the backlight turns off after 90.
  Bluetooth stays available. The first key wakes the screen and performs its
  action. Hold the left button to power off.

## Build it with one prompt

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

## Output and safety

- `build/FoloToy-AI-Passport-full.bin` — verified merged image for distribution.
- `build/FoloToy-AI-Passport.bin` — application image for safe app-only flashing.
- Use the mini-program Recovery installer for routine updates on a paired device.
  A USB write of the full image from `0x0` clears Bluetooth bonds and local settings.
  Never erase the entire flash. Preserve device identity and permanent Recovery.

TheGreatMe (iPhone, iPad or Mac) is required for synchronization, recognition, AI
replies, and reply audio. Detailed setup, protocol, hardware, and contribution
documentation lives in [`docs/`](docs/). This downstream project is based on
[`FoloToy/ai-passport`](https://github.com/FoloToy/ai-passport) and uses the
[MIT License](LICENSE).
