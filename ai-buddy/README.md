<p align="right">
  <strong>English</strong> · <a href="README.zh_CN.md">简体中文</a>
</p>

# TheGreatMe on AI Buddy X622

Use the 240 × 240 display to check a goal, talk to AI HQ or save a note.
Requires an X622 running XApp API 2.19 and TheGreatMe 6.1 or later on
iPhone, iPad or Mac. The device interface is in Simplified Chinese.

Packaged WASM previews with sample data show the dashboard, expanded goal and settings.

![Dashboard](../docs/assets/ai-buddy/directive.png) ![Goal details](../docs/assets/ai-buddy/goal-detail.png) ![Settings](../docs/assets/ai-buddy/settings.png)

## Install and connect

1. [Download the standard 1.1.0 app (thegreatme.xapp)](https://github.com/Johnnydaszhu/TheGreatMe_Passport/releases/download/v1.1.0-ai-buddy/thegreatme.xapp). No compilation or extraction is needed.
   On the [release page](https://github.com/Johnnydaszhu/TheGreatMe_Passport/releases/tag/v1.1.0-ai-buddy), choose the `.xapp` asset. Do not use Passport firmware or recovery tools on Buddy.
2. With Buddy on the clock face, connect a USB data cable to your computer.
   Open the [vendor web installer](https://site.flashbot5.com/install), choose **Install app**,
   connect the device and select the downloaded `thegreatme.xapp`. Sign in if prompted.
   The installer may keep a copy in your account.
3. Disconnect the web serial port. Open **The Great Me** from the device's
   app list. In TheGreatMe settings on your phone, tablet or Mac, enable **AI Buddy**.
   Use one accessory at a time. Look for a Bluetooth name starting with **TGMe**
   and enter the code shown on Buddy if prompted. Press the round key to retry.

## Controls

| Button | Action |
| --- | --- |
| Tap Up or Down | Select the goal or activity card. Tap again to cycle goal periods or browse directives, logs and insights. |
| Tap the round key | Expand or collapse the selected card. Use Up and Down to browse while expanded. |
| Hold Up | Wait for the recording indicator, speak and release to ask HQ. Read or listen to the reply. |
| Hold Down | Speak and release to save a log. Check the confirmation. If it is missing, check the app before trying again. |
| Round key during recording or playback | Cancel recording or stop playback. The reply text stays visible after playback stops. Press again to go home. |
| Hold the round key for 0.6 seconds | Open or close settings. Use Up and Down for volume and tap the round key to cycle through four themes. |
| Tap the left key | Exit and release Bluetooth. |

The first available goal appears in weekly, monthly, then yearly order.
The device displays summaries. The companion app keeps the full records and
handles voice processing and explicit reminder requests. Only a physical long
press starts recording. The XApp stores just theme and volume on the device.
Buddy does not take over another host, sync host colors or ring offline reminders.

## Build and test

These steps are for developers only.

Use Python 3.10+, Pillow, fontTools, Node.js 18+ and a C11 compiler.
Check out the [pinned XApp SDK](https://github.com/LightningFive/five-robot-app-docs/tree/sdk-2026.12.04.1)
separately. From the root of this repository, run the commands below. The first build
downloads SDK tools and the launcher font. Add `--offline` to reuse cached dependencies.

```sh
python3 -m pip install Pillow fonttools
python3 ai-buddy/build.py /path/to/five-robot-app-docs
```

Install `build/ai-buddy/thegreatme.xapp`. The build runs C host tests and runs the
packaged WASM with simulated device APIs. Check pairing, reconnect, speech,
speaker output, log receipts and exit on real hardware separately.

The [bitmap font](../assets/fonts/README.md) is under the SIL Open Font License.
The SDK supplies the fallback font and license at build time. The SDK input
helper in `product_input.h` is CC0-1.0.
