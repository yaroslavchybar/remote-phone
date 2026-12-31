<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/logo-dark.png">
    <source media="(prefers-color-scheme: light)" srcset="assets/logo-light.png">
    <img src="assets/logo-badge.png" alt="RemotePhone" width="420">
  </picture>
</p>

<p align="center">
  <strong>Mirror and control your Android phone from your desktop, no USB debugging required.</strong>
</p>

**RemotePhone Local** is a fork of [dpk404/remote-phone](https://github.com/dpk404/remote-phone). It uses a native C++ desktop client and adds startup and recovery notifications on Android.

RemotePhone is a two-part system: an Android app that captures and streams your phone's screen, and a client that displays the stream and lets you control the phone with your mouse and keyboard. The client is a desktop app for Linux, macOS and Windows, or a page in your browser.

Unlike scrcpy (which requires ADB/USB debugging), RemotePhone works entirely over WiFi using standard Android APIs.

---

## Features

- **Screen mirroring over WiFi** at up to native resolution and 60 fps, with H.264 hardware encoding
- **Full remote control**: tap, drag, long press, scroll, system keys. On Android 8+ a drag or trackpad scroll moves the phone as your hand moves
- **Keyboard input** into phone text fields, including the PIN pad, with copy and paste between the two clipboards
- **Audio mirroring** with automatic phone speaker muting (Android 10+)
- **No USB debugging**: no ADB, no developer mode needed
- **Approval on the phone** before a computer can see or control the screen, over an encrypted connection
- **Auto-discovery and auto-reconnect** on the local network
- **Wake on input** and **landscape support** that turns the desktop window with the phone
- **Browser client**: mirror and control from a static web page, nothing to install
- **Quick Settings tile** that starts and stops mirroring without opening the app

## Architecture

```
┌──────────────────────┐    WebSocket over TLS (WiFi)     ┌──────────────────────┐
│    Android Phone     │ <------------------------------> │   Desktop Client     │
│                      │                                  │                      │
│  MediaProjection --> │  H.264 video frames ---------->  │  FFmpeg decoder      │
│  MediaCodec H.264    │  Raw PCM audio --------------->  │  Qt audio output     │
│  AudioPlaybackCapt.  │  <-- Touch/key JSON commands --  │  Qt 6 display        │
│  AccessibilityServ.  │                                  │  Mouse/keyboard      │
└──────────────────────┘                                  └──────────────────────┘
```

The browser client takes the desktop client's place, with WebCodecs and Web Audio doing the decoding.

---

## Setup

### Android

Use Android 7 or later. Audio capture requires Android 10 or later. The fork uses `com.remotephone.local` and stores its own pairing information. Stop mirroring in other editions before starting this one because both listen on port 8765.

1. Build from `android/` with JDK 17 and the Gradle wrapper. Use `./gradlew assembleDebug testDebugUnitTest` on macOS or Linux, or `.\gradlew.bat assembleDebug testDebugUnitTest` on Windows. Install the debug APK from `app/build/outputs/apk/debug/` for development. For release builds, use a private signing key with the properties in [the Android build file](android/app/build.gradle.kts), then run `assembleRelease`. Keep that key for future updates.
2. Open the app once and allow notifications. Under **Remote control**, enable the matching Accessibility service. On Android 13 and later, sideloaded apps may need **Allow restricted settings** in Android’s app info menu.
3. In Settings, leave **Ask before a computer connects** on. Turn on **Remember allowed computers** before approving a trusted computer for the first time.

### Startup and recovery

After the first unlock following a reboot, the app can post a **Ready to mirror** notification. Tap it to open Android’s screen-sharing request. The app never saves or replays capture permission. Disable the prompt under **Settings → Startup and recovery**.

During a live session, the phone can rebuild a failed encoder up to three times per minute. If capture cannot continue, or Android restarts the interrupted foreground service after process death, the app offers a fresh sharing request by notification. Intentional stops and revoked screen sharing end the session. Android may defer or suppress recovery if the app is force-stopped, notifications are blocked, or background execution is restricted.

The desktop reconnects after a transport failure, with delays from 1 to 10 seconds. A rejection or explicit disconnect stops retries. If the phone’s IP address changes, choose **Scan again**.

### Streaming efficiency

With version 2.5.2 on both devices, minimizing the desktop window or hiding a browser tab pauses video for that viewer. Audio stays connected. The phone releases its encoder after five seconds without a visible viewer and rebuilds it when a viewer returns. The Android sharing session and its notification remain active. Tap **Stop** on the phone to end sharing.

The default video bitrate scales with the encoded size, from 4 to 20 Mbps. The clients can skip outdated pictures when the network or display falls behind. Lower bitrate targets can soften fine detail during fast motion.

### Desktop

Build with a C++17 compiler, CMake 3.22+, Qt 6.4+ (Widgets, Network, WebSockets, Multimedia and SVG), and FFmpeg development libraries (avcodec, avutil and swscale). Tests use Qt Test. Node runs the optional web fingerprint check.

```sh
cmake -S . -B build/native -DCMAKE_BUILD_TYPE=Release
cmake --build build/native --config Release --parallel
ctest --test-dir build/native -C Release --output-on-failure
```

On Windows, use an x64 Visual Studio developer shell and pass `-DCMAKE_PREFIX_PATH=<Qt kit>` and `-DFFMPEG_ROOT=<FFmpeg shared SDK>` when configuring. Put both SDK bin directories on PATH for tests. Install with `cmake --install build/native --config Release --prefix dist`, then run `windeployqt --release --no-ffmpeg dist/RemotePhone.exe`. The install step copies the linked FFmpeg DLLs. Keep Qt’s TLS, Windows audio, platform and SVG plugins alongside the executable.

Run **RemotePhone** from the build directory or app bundle. Use `--connect HOST` and optionally `--port PORT` for a direct connection. `--verify` exits after the first decoded frame or fails after 25 seconds. `--verbose` reports video dimensions.

### Browser

Open [web/index.html](web/index.html) or serve the web directory on a trusted host. See [the web guide](web/README.md) for certificate setup.

## Usage

1. **On your phone:** open RemotePhone, tap **Start mirroring** and grant the screen capture permission
2. **On your computer** open RemotePhone. It tries the last address first and scans on first use. Choose a phone, or enter the address shown in the Android app and click **Connect to address**.
3. **Back on the phone:** tap **Allow** on the connection request, which shows as a notification and as a card on the app's main screen. The picture shows up at once
4. **To finish:** tap **Stop mirroring** in the app, or **Stop** on its notification

The **Mirroring** tile does steps 1 and 4 without opening the app. Add it once in the Quick Settings editor, then tap it to start (Android still asks for the screen capture permission) and tap it again to stop.

The Connect page lets you disable automatic connection or the once-per-launch GitHub release check.

### Who may connect

Every decision is made on the phone; the desktop never asks anything.

- A computer gets neither video nor control until you tap **Allow**. Deny, or no answer within a minute, closes the connection and the desktop shows why.
- Allow lasts for the current mirroring session. With **Remember allowed computers** on in the app's Settings, it lasts until you tap **Forget** next to that computer.
- Settings also has **Ask before a computer connects** (on by default; off lets any computer on the network watch and control the phone) and **Allow several computers at once** (off by default).
- While mirroring, the app's main screen lists every computer that is watching, each with a **Disconnect** button that also ends its approval for this session. **Stop mirroring** closes every connection.

### Your own certificate

The phone serves a certificate it made itself, so a browser asks you to accept it once. If you run your own certificate authority, the phone can serve a certificate from it instead:

1. Issue a certificate whose subject alternative names include the address you type for the phone (its IP or a hostname; list every address it is reached at, one certificate can carry several), and export it with its private key as a PKCS#12 file (`.p12` or `.pfx`):
   `openssl pkcs12 -export -inkey phone.key -in phone.pem -certfile ca.pem -out phone.p12`
2. Copy the file to the phone. In the app's Settings, tap **Import** under Certificate and enter the file's password.
3. Stop and start mirroring. Each computer is asked for once more, because its saved approval belongs to the old certificate, and the web client needs the new certificate's fingerprint.

**Remove** goes back to the built-in certificate. The imported key stays in the app's private storage and is left out of backups. Delete the `.p12` file from the phone once it is imported, and keep the key private: whoever holds it can pose as the phone.

Some phones (seen on Android 11 and on an Android 13 custom ROM) cannot read the encryption current OpenSSL writes. If the app says it cannot read the file, add `-keypbe PBE-SHA1-3DES -certpbe PBE-SHA1-3DES -macalg sha1` to the export command.

### Controls

| Input | Action |
|-------|--------|
| Left click | Tap |
| Click + drag | Drag (live on Android 8+, a swipe on release on Android 7) |
| Hold click (> 0.5s) | Long press |
| Scroll wheel / two-finger scroll | Scroll |
| Two-finger swipe right / right click / middle click / Escape | Back |
| Home key | Home |
| F2 / F5 / F6 | Recent apps / Notifications / Quick Settings |
| F10 | Lock screen (Android 9+) |
| F11 | Fullscreen toggle |
| Typing, Delete, Enter | Go to the focused text field |
| Backspace | Delete character (or Back if no text field) |
| Ctrl+A / C / X / V (Cmd on macOS) | Select all / Copy / Cut / Paste. Copy and cut also land on the desktop clipboard, and paste types what is on it |

Back, Home, Recents, Alerts and Lock are also buttons under the picture.

### Typing

On Android 13+ typing goes through the phone's real input pipeline with nothing to set up, including text fields inside web pages. On Android 12 and older, enable and select the **RemotePhone Local Keyboard** (the Remote typing row under Setup opens the settings) for the same result; without it, typing falls back to accessibility text actions, which some apps and browsers ignore. On a PIN pad such as the lock screen, digits press the matching on-screen buttons and Enter presses the confirm button.

Copy and cut reach the desktop clipboard on Android 13+. On Android 10 to 12 that needs the RemotePhone Local Keyboard selected.

### Audio

Click the speaker button above the picture in the desktop client, or switch on **Mirror audio too** in the phone app; each side follows the other. The phone speaker is muted while audio is streamed. Requires Android 10+ and a stereo output that supports 44.1 kHz PCM.

The first time, turn it on in the phone app: Android asks for the record audio permission there, which it requires for capturing the phone's own sound. The microphone is never recorded. Until the permission is given, the client's speaker button switches back off.

Android only hands over the sound of apps that allow it. Calls, and apps that opt out of capture, stay silent on the computer.

---

## Protocol

WebSocket over TLS on port **8765**, with a self-signed certificate the phone keeps in its keystore, or one you imported. H.264 video and PCM audio go to the client, and JSON commands come back. The message formats, the handshake and the encoder settings are in [PROTOCOL.md](PROTOCOL.md).

## Known Limitations

- **Lock screen and secure screens** (banking apps, DRM content) display as black. This is an Android security restriction on MediaProjection. You can still type your PIN from the keyboard.
- Both devices must be on the **same WiFi network**.
- Some device manufacturers restrict the AccessibilityService or MediaProjection. On some phones, system Settings and a few protected apps can show a black picture or switch remote control off while they are open. The indicator at the top of the client shows **Control off** until control returns.
- Clearing the app's data on either side, or reinstalling, makes a remembered computer ask for approval again.

## License

MIT
