<p align="right">
  <a href="CHANGELOG.zh_CN.md">简体中文</a> · <strong>English</strong>
</p>

# Changelog

## AI Buddy X622 1.1.0 · 2026-12-21

- [Download the standard XApp](https://github.com/Johnnydaszhu/TheGreatMe_Passport/releases/download/v1.1.0-ai-buddy/thegreatme.xapp) and use the [web installer](https://site.flashbot5.com/install) without compiling.
- Add a standalone [AI Buddy app](../ai-buddy/README.md) for TheGreatMe 6.1. Browse goals and logs, ask questions by voice, listen to replies and save notes.
- Tap the round key to expand or collapse a card. Hold it for themes and volume. Recording starts only with a long press of an arrow key.
- AI Passport remains on firmware 0.5 with the same partitions, pairing and recovery behavior.

## 0.5 · 2026-12-20

- The home card is now called Action Directive. The Passport keeps up to eight
  reminders for the next seven days, sent by a compatible TheGreatMe app. When one
  is due, it plays two soft rising tones, quieter than the other cues, wakes the
  display and shows the reminder.
  It works without a connection, follows speaker volume and stays quiet while you
  talk or listen. Press any key to dismiss it. The reminder hides after 30 minutes.
  A restart clears the list until the app reconnects.

- The Passport plays a short tone for a received message and two rising tones for a saved log.
  Two falling tones signal a failed request, a rejected log or an unavailable host.
  The companion app can show a membership or quota notice on the Passport.
  Automatic reconnection gets 30 seconds and produces at most one warning per outage.
  An unsuccessful button attempt gives immediate feedback. All tones follow speaker volume.
  Hold DOWN during reconnection to wait for the app to accept logs. Recording starts after the cue.
  Releasing early cancels the attempt. Each rejected short recording gets its own failure cue.

- Version 0.5 dims the display to 20% after 30 idle seconds and switches
  off its backlight after 90 seconds. The first key still works. Bluetooth
  and the keys remain available. The radio uses main-crystal modem sleep.
  The CPU can scale from 160 to 80 MHz at idle. Voice workers sleep between
  turns and release the codec and I2S after six quiet seconds.
- Retry capability announcements during attachment if the app misses the first
  notification. Release playback if audio stops arriving for five seconds.

## 0.4

- Version 0.4 replaces the task list with a paged Daily Insight. Tap UP to
  switch goal periods and DOWN to turn the page. Hold UP to talk to HQ or
  DOWN to save a log without a reply. Today's Passport logs appear immediately,
  newest first, one compact card per log. Tap DOWN to move between entries.
  The app retains the full transcripts and adds its daily insight when available.
  Requires a compatible TheGreatMe app.

- Fix a screen freeze while drawing HQ replies. Reserve 32 KB for LVGL and
  update the blinking cursor without rebuilding the conversation every tick.
  A reply or playback ends the typing indicator. Allow another attempt after
  30 seconds of transcription or 60 seconds of waiting for HQ without
  disconnecting Bluetooth. Late replies still appear.

- Reduce the Bluetooth task's stack usage during encrypted reconnection.
  Send speaker and display capabilities after the role write returns.

- Restart interrupted BLE advertising automatically. On startup and after a
  disconnect, advertise every 20 ms for 30 seconds, then every 152.5 ms.
  Release an incomplete app connection after 30 seconds. If a ready link
  loses a voice subscription, allow 10 seconds for it to recover. An idle
  app with both encrypted subscriptions is exempt from the setup timeout.
  On links with a short timeout or unsuitable timing, request a 15–30 ms
  interval, peripheral latency of three and a five-second supervision timeout.
  Keep a stable link when the central chooses a lower latency.
  Retry temporary negotiation conflicts up to twice without dropping the link.

## 0.3

- Update the terminal to version 0.3 and add a volume percentage and bar in
  Settings. UP/DOWN adjusts reply and recording-cue volume in 10% steps from
  mute to 100%; the choice is saved after a short pause and restored on restart.
  OK still changes theme; double-OK now returns from Settings.

## Earlier changes

- Exchange BLE identity keys when pairing with an iPhone, so the Passport still
  recognizes the phone after iOS rotates its private address (whenever
  Bluetooth is toggled and about every 15 minutes). Reconnecting no longer
  triggers another iOS pairing request. A phone paired with earlier firmware
  must forget AI Passport in iOS Bluetooth settings once and pair again.
- Keep up to 8 paired devices (was 3). Pairing an iPhone, an iPad and a Mac
  could evict the oldest bond, which forced that device to forget AI Passport
  in its Bluetooth settings before it could reconnect.
- The device the user marks as preferred in TheGreatMe now takes over a
  connected Passport right away. Hosts declare `H:P` (preferred), `H:S`
  (another device is preferred) or `H:A` (no preference) after connecting.
  While a secondary host holds the Passport it keeps advertising at a low
  rate on a second connection slot; the preferred host connects, the
  previous host receives `host.yield` and is disconnected. Other hosts are
  refused with ATT error 0x80. Apps that do not declare a role keep the
  previous first-come-first-served behavior.
- The terminal no longer assumes the companion is an iPhone. Waiting,
  connected and voice prompts use device-neutral wording, and the connected
  line names the host the app reports with the new `D:<platform>` board line
  (for example `Mac` or `iPad`).
- Added a custom screen color picked in TheGreatMe. The `K:RRGGBB` board line
  derives a dark single-color skin from that color (too-dark picks are
  brightened while keeping their hue), and an empty `K:` returns to the
  built-in skins. The custom skin joins the OK-button theme cycle, and the
  selected theme and color persist in NVS across restarts. After connecting,
  the firmware sends a `features` event so the app only sends `D:` and `K:` to
  firmware that understands them.
- Added an on-demand, read-only publisher screenshot response that streams the
  currently rendered terminal frame without retaining a full-screen copy or
  changing user data and device settings.
- Let a short UP press stop an in-progress Headquarters voice reply immediately
  without also navigating away from the current terminal page.
- Match the Passport terminal chrome to the language selected in TheGreatMe.
  The BLE board protocol now carries the resolved App language and updates the
  terminal immediately for Simplified Chinese, Traditional Chinese, English,
  Spanish, French, German, Korean, and Japanese, with embedded glyph coverage
  for every localized terminal label.
- Make a single OK press switch themes immediately from any terminal page, and
  reserve double-OK for opening Settings. UP still returns from Settings to the
  page that opened it.
- Kept the numeric percentage beside the Passport goal progress bar, formatted
  naturally as `7%`, `42%`, or `100%` without zero padding.
- Made Headquarters replies vertically scrollable and automatically follow the
  latest wrapped line. The viewport expands when idle and contracts during
  push-to-talk so long replies remain readable without covering the recording
  lane.
- Reduced negotiated Passport reply audio to 8 kHz IMA ADPCM while preserving
  16 kHz microphone capture and legacy 16 kHz speaker blocks. Reply playback now
  prebuffers three 100 ms blocks, and the iPhone sends against a stable 100 ms
  cadence to prevent BLE queue underruns and overruns during longer replies.
- Set Passport reply playback to full volume by default. The conversation page
  now places the user's named transcript on the right and Headquarters on the
  left, keeps its recording waveform in the user's lane, and lets a short UP
  press return to the task dashboard while a long UP press continues speaking.
  Both UP and DOWN push-to-talk routes now play the same short rising cue before
  microphone capture starts, keeping the cue out of the recording sent to iPhone.
- Persist the iPhone BLE bond used by the encrypted companion characteristics
  across ordinary disconnects and Passport restarts. If iOS has forgotten its
  side of that bond, the Passport now removes only the stale peer keys and
  continues the new pairing attempt instead of entering a reconnect loop.
- Start directly in the TheGreatMe terminal after boot so BLE discovery and
  reconnection do not depend on manually reopening a demo page. Holding OK still
  exits to the hardware demo menu for diagnostics.
- Aligned connectable advertising with the standard NimBLE per-procedure GAP
  callback so connection and subscription events have one explicit owner.
- Added a four-bar link indicator to the terminal header: it stays dim while
  the iPhone is disconnected and lights to full signal once both BLE data
  channels are ready.
- Reworked the Passport conversation page into a frameless terminal exchange:
  the user's line and the AI response now read like adjacent command prompts,
  while recognition, typing, and speech states appear inline. Removed visible
  implementation labels such as fast mode and multi-turn context, and made the
  push-to-talk waveform part of the terminal flow instead of a second card.
  Empty-state guidance is now a single short prompt instead of repeated labels,
  placeholders, and footer instructions.
- Simplified the companion header to the two-line product identity "The Great
  Me" and "Agent Terminal". Removed the firmware version and active-theme label
  from the dashboard header; version and theme details remain in Settings.
- Advertise the companion service as its native 16-bit `0xA2B0` UUID in the
  primary BLE packet and move the device name to scan response, allowing
  CoreBluetooth service-filtered scans to discover AI Passport instead of
  remaining in "Looking" indefinitely.
- Rebuilt the TheGreatMe companion page as a single-color CRT terminal with
  dense status panes, square one-pixel dividers, and amber-phosphor glow. Short
  UP/DOWN presses move the highlighted selection through today's task list below
  the same goal card used by the iPhone. Holding UP opens the conversation detail
  page and starts push-to-talk; releasing it sends audio to the iPhone for ASR and a
  fast, multi-turn AI reply. The reply returns as both text and locally
  synthesized speech for the Passport speaker. Holding DOWN instead routes the
  recording into the iPhone home voice flow for automatic minimum-win, obstacle,
  and task analysis. Pressing OK opens a true full-screen Settings page; OK
  cycles amber, black, warm-white, and digital-green terminal skins there, and
  UP returns. Settings now keeps only connection status, firmware version, and
  theme selection instead of repeating operational and AI-mode details. All
  visible system copy is consistently Simplified Chinese instead of mixing Chinese data with English
  controls and status text. A bundled 1-bit, 16 px
  Simplified Chinese font covers all 7,445 decoded GB2312 characters without
  depending on LVGL's small CJK subset.
- Turned the BLE demo into a TheGreatMe companion page: connect securely to
  iPhone, synchronize its goal/task board, stream route-tagged conversation or
  task audio as framed IMA ADPCM, and receive AI reply audio over a dedicated
  speaker characteristic. Audio frame buffers live outside the worker stack so
  entering the companion page remains stable on-device.
- Made mini-program BLE install compatibility a template-level invariant: fixed
  protected `cardid`/Recovery partitions, retained the five-second UP-key
  Recovery boot hook, and added CI validation for merged-image structure,
  partition MD5/ranges, the 3 MB app limit, and protected payload exclusion.
- Documented a release-title convention for multi-app releases: name tags as `v<version>-<app-name>` (e.g. `v0.1.0-voice-keychain`) so the release title carries the version and the app, and confirm the title after the release is published so a release list is scannable by app.
- Added a post-release follow-up workflow: an `issue-suggestions` skill for filing user feedback as issues against the upstream project, an `experience-pr` skill for submitting reusable development experience as a documentation PR, a `docs/experiences/` directory for per-entry experience files, and supporting `project-completion`, `file-issues`, and experience-index documents.
- Simplified the tracked repository root: moved GitHub-recognized community documents into `.github/`, moved the changelog into `docs/`, updated every reference, and added a root-document allowlist to repository checks.
- Repository-wide language policy: every maintained Markdown default `.md` file is English, Simplified Chinese uses a paired `.zh_CN.md`, and both provide language switches. Static checks reject missing peers, missing switches, and Chinese prose in English defaults.
- Phase one of the AI development workflow: streamlined task-based context routing, unified local/CI validation, added PR checks and a template, and committed the dependency lock for reproducible builds.
- PR review fixes: pinned GitHub Actions to full commit SHAs, split build/release jobs by least privilege, disabled persisted sync checkout credentials, added Feature Request and Usage Question forms, clarified private security-report fallback, and corrected stale README, CI-trigger, and branch descriptions.
- Changed commit titles, PR titles, and PR bodies from Chinese-default to English; updated the Chinese punctuation rule so it no longer applies to PR descriptions.
- Reworked `build-firmware.yml` to pass `SDKCONFIG_DEFAULTS=sdkconfig.defaults`, enable `partitions.csv`, preserve the 8 MB image header, merge a flashable `FoloToy-AI-Passport-full.bin`, publish only that artifact, and use Actions cache v5.
- Integrated upstream PR #6 to resolve PR #4 conflicts: Wi-Fi, Bluetooth LE, radio lifecycle, and low-power demos; a 3 MB factory partition; build/menu/configuration updates; hardware-guide coverage; and bilingual capability tables.
- Defined English imperative Conventional Commit formatting for both commits and PR titles.
- Removed stale sync-workflow template comments and generalized an irrelevant Redis TTL rule to cache components.
- Added Chinese punctuation, credential safety, and recoverable file-deletion conventions.
- Expanded source-comment requirements for functions, state, ownership, concurrency, timing, registers, and magic values.
- Removed AI execution instructions from product READMEs so they remain human-facing product and repository overviews.
- Added `docs/development/agent-guide.md` as the focused AI workflow guide.
- Updated `AGENTS.md`, `docs/INDEX.md`, and the development index for the agent guide.
- Documented why the root README path is reserved for fork owners and how GitHub README precedence supports it.
- Created `main-update` from the upstream-aligned baseline and combined the repository-structure, firmware-CI, and upstream-sync work.
- Corrected the merged documentation index, workflow path, project tree, and CI references.
- Moved CI documentation from software design to `docs/development/`.
- Moved fork-only documentation assets from `assets/docs/` to `docs/assets/`.
- Moved the upstream English/Chinese project READMEs under `docs/` and renamed the documentation catalog to `docs/INDEX.md`.
- Initialized `AGENTS.md`, `CLAUDE.md`, and `CHANGELOG.md`.
- Standardized the initial project README language filenames.
- Added the `docs/`, `assets/`, and `skills/` directory structure.
- Moved the upstream hardware guide into `docs/hardware-design/`.
- Standardized subdirectory README capitalization and introduced fork conventions.
- Allowed fork-owned root README and supplemental documentation content on fork `main`.
- Added and documented the fork-only supplemental-document directory.
- Moved the build CI document to its dedicated CI branch before consolidation.
- Documented clean-`main` reasons, the direct-development exception, and Actions enablement for forks.
- Split the original agent rules into contribution, development, and fork documents with a compact root index.
- Updated software-design and project README references for the new documentation structure.
- Added the documentation catalog and task-triggered routing based on the earlier repository model.
- Added bilingual contribution, code-of-conduct, security, and support documents tailored to this ESP-IDF and fork workflow.
