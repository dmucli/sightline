# Sightline

Head tracking for the Mac. Turn your head and the view in your flight sim or game follows. Sightline works with
any of three trackers:

- a **NaturalPoint TrackIR 5** camera, driven natively (NaturalPoint only ships TrackIR software for Windows; this is
  an independent macOS reimplementation, written from a reverse-engineering study of TrackIR 5.5.3);
- **AirPods** with spatial-audio head tracking: no camera, no clip. See [AirPods](#airpods);
- **opentrack data**, from a phone app such as SmoothTrack or from opentrack on another computer: the fallback when
  you have neither of the others. See [opentrack and phone apps](#opentrack-and-phone-apps).

What it gives you:

- **Menu-bar app**: switch tracker, start/stop, pause and recenter (global hotkeys), live view, a curve editor for
  each axis, TrackIR profile support, open at login.
- **X-Plane 11/12 plugin**: your head moves the pilot's view in the 3-D cockpit. No opentrack, no network setup.
- **opentrack output** (UDP), for any other app that opentrack supports.
- **Windows games under Wine/CrossOver**: drop-in `NPClient.dll` / `NPClient64.dll`, so games that support TrackIR
  see a normal TrackIR, whichever tracker you use.
- No kernel extension and no third-party libraries: it talks to the camera directly over USB.

> Sightline was called *TrackIR for macOS* before version 0.4. See [Upgrading from TrackIR for
> macOS](#upgrading-from-trackir-for-macos).
>
> Unofficial project, not affiliated with or endorsed by NaturalPoint. TrackIR is a trademark of NaturalPoint, Inc.
> No NaturalPoint code or data is included here. Use it with your own TrackIR hardware and software.
> Rights holders with concerns: please see [Legal](#legal).

## What you need

- A Mac with macOS 12 or later (Apple Silicon or Intel).
- A **TrackIR 5** camera and a **TrackClip** (reflective) or **TrackClip PRO** (LED). An ordinary webcam will not
  work, because the TrackIR camera finds the markers in hardware.
- Or, instead of the camera: AirPods with spatial-audio head tracking and macOS 14 or later. See [AirPods](#airpods).
- Or: a phone app that sends opentrack data (such as SmoothTrack), or opentrack on another computer. See
  [opentrack and phone apps](#opentrack-and-phone-apps).
- The Xcode Command Line Tools (`xcode-select --install`). That is all the project needs to build. For AirPods
  you need tools from Xcode 15 or later (they include the macOS 14 SDK).
- Optional: NaturalPoint's free Windows installer `TrackIR_5.5.3.exe` from naturalpoint.com, for TrackIR's own
  profiles (recommended) and for older TrackIR 5 revisions. See step 2.

## Status

| | |
|---|---|
| TrackIR 5, current model (USB id 131d:0159) | Works: tested on a real camera (123 frames/s) |
| Menu-bar app, axis check, opentrack output | Works |
| X-Plane plugin | Works: tested in X-Plane 12.4.3 on Apple Silicon. X-Plane 11 should work but is untested |
| Older TrackIR 5 (131d:0157 / 0158) | Implemented, untested |
| Wine/CrossOver `NPClient.dll` | Works: tested in DCS under CrossOver (with AirPods). Also verified against NaturalPoint's own DLL in an emulator |
| AirPods head tracking | Works: tested with AirPods (3rd generation), in flight, with drift correction. Builds on [AirTracker](https://github.com/crippler95/airtracker) |
| opentrack / phone input | New: passes the automated tests (including real network packets), not yet tried with a phone app |
| TrackIR 4 and older | Not supported |

## Install

### 1. Download, or build

**Download:** on the [Releases page](https://github.com/dmucli/sightline/releases), get
`Sightline-app.zip` (and `Sightline-xplane-plugin.zip` or `Sightline-NPClient-dlls.zip` if you need
them). Unzip it and move *Sightline* to your Applications folder. It runs on Apple Silicon and Intel Macs.

The download is not notarised by Apple, so the first time macOS refuses to open it. Open it once, then go to System
Settings › Privacy & Security, scroll down and click **Open Anyway**. (Or, in Terminal:
`xattr -dr com.apple.quarantine /Applications/Sightline.app`.) You only need to do this once per version.

**Build** it yourself instead (this needs the Xcode Command Line Tools):

```sh
git clone https://github.com/dmucli/sightline.git
cd sightline
make app        # the menu-bar app: build/Sightline.app
make xplane     # the X-Plane plugin (downloads the X-Plane SDK into build/ the first time)
```

Move `build/Sightline.app` to your Applications folder. The app is built and signed on your own Mac, so it
opens without Gatekeeper warnings.

### 2. Import TrackIR's profiles (recommended)

TrackIR's camera data and its stock profiles (Default, Flying, Smooth, …) belong to NaturalPoint, so they are not
included. Copy them from the official installer instead. Nothing from the installer is ever run.

```sh
brew install sevenzip msitools
tools/extract-trackir.sh ~/Downloads/TrackIR_5.5.3.exe ~/TrackIR5
build/sightline extract-fpga ~/TrackIR5/TrackIR5.exe
```

This puts the profiles and camera data in `~/Library/Application Support/Sightline/`. The current TrackIR 5
also works without this step, with 1:1 curves and without the camera's authenticity check.

### 3. Plug in the camera and start the app

Plug in the TrackIR (a USB hub is fine), put the clip on and open **Sightline**. A target icon appears in
the menu bar, and the camera's lights come on. Choose **Live View** to see the markers and the six axes move.

### 4. Check your axes (once)

Choose **Run Axis Check in Terminal…** from the menu and follow the prompts. Have a tape measure ready. The check
takes about two minutes:

- it measures jitter while you hold still;
- it asks for the real camera-to-clip distance, to correct the lens scale;
- it asks you to turn, look up, tilt, slide, rise and lean, and fixes any axis that moves the wrong way.

The results are saved, and the app picks them up. Switch **Tracking** back on in the menu afterwards.

## Using the menu-bar app

| Menu item | What it does |
|---|---|
| Head tracker: TrackIR 5 / AirPods / opentrack / Automatic | Which tracker moves the view. *Automatic* uses the camera while it is plugged in, else the AirPods while they send motion, else opentrack data. Switching takes about a second |
| Tracking | Turns tracking on or off |
| Pause (F9) | Freezes the view where it is; press again to resume |
| Recenter (F12) | Makes your current head position the centre |
| Live View… | The camera image (markers), or a sight that follows the AirPods or opentrack data, and the six output axes |
| Profile | Choose a profile (Default, Flying, …), import a `.xml`, or edit the curves |
| Settings… | Clip type, IR lights, smoothing, marker threshold, curves, opentrack output, hotkeys |
| Run Axis Check in Terminal… | The guided check from step 4 |
| Open at Login | Starts the app when you log in |

**Hotkeys** work in every app, including full-screen games. On a Mac keyboard, press `fn` with the F-key unless
*Use F1, F2, etc. keys as standard function keys* is on in System Settings › Keyboard. You can change both keys in
Settings › Output & Keys.

**Curves** (Settings › Curves): each axis has a curve of *speed* against head angle. The point at the centre sets
the dead zone, and the higher a point, the faster the view turns at that head angle. The red line shows your
current head position and the resulting view angle. Changes apply immediately. **Save Profile As…** writes a
TrackIR-compatible `.xml`.

**Clip type**: with a TrackClip PRO, choose it in Settings › Camera and switch the camera's IR lights off.

**If the view shakes while you hold still**, raise *Smoothing* in Settings › Camera (try 0.5). The filter adapts:
it smooths heavily when you are still and lightly when you move, so quick glances stay responsive.

**If tracking is jumpy**, open the Live View. It should show exactly three green dots. Extra grey dots are
reflections or other infrared sources (sunlight, glasses, shiny surfaces). Remove them, or raise the marker
threshold in Settings › Camera.

## AirPods

AirPods can replace the TrackIR camera. They measure how your head turns (yaw, pitch and roll), but not leaning or
sliding, so X, Y and Z stay at zero. You don't need a clip, a camera or a line of sight.

You need macOS 14 or later and AirPods that support spatial-audio head tracking: AirPods (3rd generation), AirPods
4, AirPods Pro, AirPods Max or Beats Fit Pro.

1. Connect the AirPods to the Mac and make them the audio output (Control Centre › Sound). They only send motion
   while they are the Mac's output, so if the status says "waiting for motion", play some audio.
2. In the menu-bar menu, under **Head tracker**, choose **AirPods**. The first time, macOS asks for access to
   *Motion & Fitness*: allow it. If you said no, turn it on in System Settings › Privacy & Security › Motion &
   Fitness.
3. Look straight at the screen and press **Recenter** (F12).
4. Open the **Live View**. The green sight follows your head. If an axis moves the wrong way, tick its *Invert* box
   in Settings › AirPods.

To switch back and forth quickly, pick a key for *Switch tracker key* in Settings › Output & Keys. Avoid keys your
game uses (DCS uses most F-keys for views). The key switches to the next tracker in the order TrackIR, AirPods,
opentrack, skipping the TrackIR while no camera is plugged in, and leaves Automatic.

**Automatic** (under Head tracker in the menu) uses the TrackIR camera while one is plugged in, and the AirPods
otherwise. Unplug the camera and the AirPods take over within a few seconds; plug it back in and the camera takes
over again. The view recentres on each change, so look at the screen when you plug or unplug. If the AirPods send
nothing for 2 seconds and opentrack data is arriving, Automatic switches to that (see below), and back to the AirPods
once they have sent motion for a second.

**Neck model** (Settings › AirPods): your head turns about your neck, so your eyes move a few centimetres when you
look around or down. With this on, the view moves that little bit too, which feels more natural than pure rotation.
It is not leaning: AirPods cannot measure that.

The profile, smoothing, X-Plane plugin, Wine `NPClient.dll` and opentrack output all work the same with AirPods, so
DCS under CrossOver sees normal TrackIR either way.

Tips:

- AirPods report about 25 times a second. The app smooths between readings, so the view moves without steps.
- AirPods have no compass, so the yaw drifts slowly. *Learn the drift while my head is still* (Settings › AirPods,
  on by default) measures that drift whenever you hold your head still and removes it all the time. It takes a
  minute or two of flying to learn, and it never pulls a held look to the side back to the centre. For what is left,
  set *Centre pull* (try 0.3 °/s): while your head is still and within 15° of the centre, the view eases back to it.
  Recenter always fixes drift straight away.
- To see how much your AirPods drift, tick *Write a drift log*. Every 10 s it adds a row to
  `~/Library/Logs/Sightline/airpods-drift.csv` (raw and corrected yaw, learned drift in °/min, how much of the
  time your head was still), and each Recenter records how far off the view was. The Live View log shows a summary
  every minute.
- Turn off automatic switching on your iPhone (Settings › Bluetooth › your AirPods › Connect to This iPhone › When
  Last Connected to This iPhone) so the AirPods don't jump to the phone mid-game.
- AirPods tracking is in the menu-bar app only. `sightline` on the command line uses the camera or opentrack data.

## opentrack and phone apps

No TrackIR and no AirPods? Sightline can take its head pose from anything that sends opentrack's *UDP over network*
data. That covers phone apps that track your face with the phone's camera, such as **SmoothTrack** (iPhone and
Android), and **opentrack** itself running on another computer with any of its trackers. Unlike AirPods, these can
send leaning and sliding too (X, Y and Z).

With a phone app:

1. Put the phone on a stand in front of you, facing you, on the same Wi-Fi as the Mac.
2. In Sightline, open **Settings… › opentrack / Phone**. Set *Head tracker* to **opentrack / phone (UDP)** and tick
   **Accept data from other devices**.
3. The tab shows *This Mac's address*, for example `192.168.1.20:4242`. In the phone app's settings, send to that
   address and port.
4. Start tracking in the phone app. The first time, macOS may ask whether Sightline can accept incoming connections
   or find devices on your local network: click **Allow**. The status line on the tab then reads *Receiving … Hz*.
5. Look straight at the screen and press **Recenter** (F12). Sightline keeps its own centre, so you don't need to
   reach for the phone.
6. Open the **Live View**. If an axis moves the wrong way, tick its *Invert* box on the same tab. Apps don't all use
   the same directions, so this is normal.

With opentrack on another computer, choose *UDP over network* as opentrack's output, and enter the Mac's address
and port 4242. Set opentrack's curves to 1:1 and its filter to none, and let Sightline's profile and smoothing do
that work, so the two don't stack.

An app on the Mac itself can send to `127.0.0.1:4242`. Leave *Accept data from other devices* off in that case:
then nothing on the network can reach the port.

Tips:

- Wi-Fi adds a little delay. Put the Mac and the phone on the same router, and keep the phone app in front.
- If the data stops for more than half a second, games see the tracker as lost, as when the TrackIR clip leaves the
  camera's view (X-Plane goes back to its normal view). Tracking carries on as soon as the data comes back.
- Port 4242 is also what Sightline's own opentrack output sends to by default. Don't point both at the same port on
  the same Mac: Sightline would read its own output. If they clash, it turns the output off while the opentrack input
  is in use, and the settings tab says so.

## X-Plane

1. Copy the folder `build/xplane/Sightline` into `X-Plane 12/Resources/plugins/` (X-Plane 11 works the same).
2. Start the menu-bar app, then X-Plane. In the 3-D cockpit view, the pilot's head follows yours.
3. The plugin's menu is under **Plugins › Sightline**: *Head tracking* (on/off), *Pause*, *Recenter* and a
   status line.

Notes:

- The same actions are X-Plane commands, `sightline/toggle`, `sightline/pause` and `sightline/recenter`. Bind them
  to keys or joystick buttons in X-Plane's settings. The old `trackir_macos/…` names still work.
- Tracking starts from wherever X-Plane's head is when it takes over. While it is on, it controls the view, so
  keyboard and mouse view moves are overridden. To adjust your seat position, switch *Head tracking* off, move the
  view, then switch it back on.
- The plugin does nothing in outside views and in VR.
- How far the view turns for a given head movement is set by the profile. TrackIR's *Default* profile turns the
  view about 6× your head angle, so you can look behind you while still seeing the screen.

## Other outputs

**opentrack**: in Settings › Output & Keys, tick *Send opentrack “UDP over network” data* (default
127.0.0.1:4242). In opentrack, choose the input *UDP over network*. (To receive opentrack data instead, see
[opentrack and phone apps](#opentrack-and-phone-apps).)

**Windows games under Wine/CrossOver**:

1. `make npclient` (needs `brew install mingw-w64`).
2. Copy `build/wine/NPClient.dll` and `NPClient64.dll` into the bottle, e.g. `C:\TrackIR\`.
3. In the bottle's registry, set `HKEY_CURRENT_USER\Software\NaturalPoint\NATURALPOINT\NPClient Location` to
   `C:\TrackIR\` (with the trailing backslash).
4. Keep the menu-bar app running. Games find it through `Z:\tmp\Sightline.bridge`.

## Command line

The app bundles `sightline`, which can also be used on its own (from `build/`):

```sh
sightline list                    # is the camera detected?
sightline run --verbose           # track in the terminal (Ctrl-C to stop)
sightline run --profile ~/Library/Application\ Support/Sightline/Profiles/flying.xml --udp 127.0.0.1:4242
sightline run --source network --network-lan   # track with a phone app instead of the camera
sightline check                   # the guided axis check
sightline recenter                # recenter a running tracker
sightline --help                  # all options
```

Settings are shared with the app, in `~/Library/Application Support/Sightline/settings.ini`. Command-line options
override them for one run. Only one program can use the camera at a time, so quit the app (or switch Tracking off)
before running `sightline run`.

## Upgrading from TrackIR for macOS

- **Settings and profiles** move from `~/Library/Application Support/TrackIR-macOS` to `…/Sightline` by themselves
  the first time Sightline starts.
- **App**: quit the old app, delete `TrackIR-macOS.app` and use `Sightline.app`. Turn *Open at Login* on again in
  the menu, and allow Sightline in System Settings › Privacy & Security › Motion & Fitness if you use AirPods.
- **X-Plane**: delete `Resources/plugins/TrackIR-macOS` and copy in `build/xplane/Sightline`. Your key and
  joystick bindings for the `trackir_macos/…` commands keep working.
- **Wine/CrossOver**: run `make npclient` and copy the new `NPClient.dll` and `NPClient64.dll` over the old ones.
  The old DLLs look for the old bridge file and will not see Sightline.

## Troubleshooting

| Problem | What to try |
|---|---|
| `no NaturalPoint (131d) devices found` | Check System Information › USB lists a device with vendor id 0x131d. Try another port or hub |
| The camera's lights stay off | Normal until the app or `sightline run` starts it |
| Lots of markers / pose jumps around | The camera faces something bright or reflective, or is lying face down. Check the Live View |
| Clip not found at the edges of your movement | Lower the marker threshold, or move the camera so you stay inside its view |
| An axis moves the wrong way | Run the axis check. To flip an axis only for one profile, use *Inverted* in Settings › Curves |
| X-Plane plugin status says "tracker not running" | Start the menu-bar app and make sure Tracking is ticked |
| AirPods: "not connected, or not the Mac's audio output" | Pick the AirPods as the output in Control Centre › Sound |
| AirPods: "waiting for motion" | Play some audio through them. Check that spatial audio head tracking works in Control Centre |
| opentrack: "Waiting for opentrack data" | Check the address and port in the phone app or opentrack match Settings › opentrack / Phone. For another device, tick *Accept data from other devices*, and make sure the phone is on the same Wi-Fi (not a guest network) |
| opentrack: "cannot listen on port 4242" | Another program uses the port, often opentrack on the same Mac. Quit it, or choose another port in Sightline and in the sender |
| opentrack: the firewall blocks the phone | System Settings › Network › Firewall › Options: allow incoming connections for Sightline. Also check Privacy & Security › Local Network |
| AirPods: "Motion & Fitness access is off" | System Settings › Privacy & Security › Motion & Fitness: turn on Sightline. After a rebuild of the app you may need to turn it off and on again |

## Building and testing

```sh
make              # build/sightline
make app          # build/Sightline.app (includes sightline)
make xplane       # build/xplane/Sightline/mac_x64/Sightline.xpl (Intel + Apple Silicon)
make test         # unit and integration tests, with camera emulators
make xplane-test  # loads the plugin into a fake X-Plane and drives it
make npclient     # Wine DLLs (brew install mingw-w64)
make dist         # zip files for a release in build/dist (needs mingw-w64 too)
make verify VENDOR=~/TrackIR5   # byte-exact comparison with your own copy of the vendor binaries under an
                                # x86 emulator (python3 -m venv .venv && .venv/bin/pip install pefile unicorn)
```

GitHub builds and tests every pull request on a Mac (`.github/workflows/build.yml`). To publish a version, create a
release on GitHub (Releases › Draft a new release, with a tag such as `v0.4.0`) and publish it: the same workflow
builds the downloads for Apple Silicon and Intel and attaches them to the release a few minutes later.

```
src/protocol/   camera USB protocols (TrackIR 5 "secure" protocol, older FPGA-based cameras), frame decoding
src/vision/     marker blobs, lens model, TrackIR's pose solver, recentring
src/output/     profile curves, NPClient bridge, opentrack UDP
src/usb/        USB through Apple's IOUSBHost framework
src/motion/     AirPods head tracking (CoreMotion), ported from AirTracker
src/net/        opentrack UDP input (phone apps, opentrack)
src/app/        tracking engine, settings, command-line tool
src/macapp/     menu-bar app (Cocoa)
xplane/         X-Plane plugin
wine/           NPClient.dll replacement for Wine/CrossOver
tools/          installer extraction, emulator-based verification against the vendor binaries
tests/          unit tests, camera emulators, fake XPLM
docs/           PROTOCOL.md: the reverse-engineered protocol and algorithms
```

## How it works

```
TrackIR camera ──USB──▶ sightline engine ──▶ /tmp/Sightline.bridge ──▶ X-Plane plugin
 (finds the IR markers)   (pose + profile)                          └──────▶ NPClient.dll (Wine games)
                     ▲                     └──▶ UDP ──▶ opentrack
AirPods ──CoreMotion─┤ (or)
phone app ─────UDP───┘ (or opentrack on another computer)
```

The camera reports the bright infrared spots it sees, not video. The engine finds the clip's three markers, solves
the head pose with the same method TrackIR uses, applies the profile curves, and publishes the result.
[docs/PROTOCOL.md](docs/PROTOCOL.md) documents everything that was recovered: the camera handshake and command
protocol, the frame formats, the lens and pose model, and the game-side shared-memory interface.

## Legal

- This is an independent implementation for interoperability with TrackIR hardware the user owns. It contains no
  NaturalPoint code, firmware, keys or profiles. The tools above copy what is needed from the user's own copy of
  NaturalPoint's installer, on the user's own machine.
- The X-Plane SDK is downloaded at build time and is under its own licence (Laminar Research / Sandy Barbour and
  Ben Supnik).
- Released under the [MIT licence](LICENSE).
- The AirPods support is ported in part from [AirTracker](https://github.com/crippler95/airtracker) (MIT licence).
  Its notice is in [THIRD_PARTY_NOTICES.md](THIRD_PARTY_NOTICES.md).
- **Rights holders:** if you represent NaturalPoint or another rights holder and have a concern about anything in
  this repository, please [open an issue](https://github.com/dmucli/sightline/issues) and it will be looked at
  promptly, including removing material where appropriate.
