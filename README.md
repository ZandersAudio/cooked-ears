# ZandersCookedEars

[![Quality Gate Status](https://sonarcloud.io/api/project_badges/measure?project=ZandersAudio_cooked-ears&metric=alert_status)](https://sonarcloud.io/summary/new_code?id=ZandersAudio_cooked-ears)

A master-bus utility for DAWs (VST3 / AU / AAX / Standalone), built with
[JUCE](https://juce.com). It estimates how tired and used to your mix your ears
have become, and lets you hear the mix as it was earlier so you can check whether it
actually got better. Put it last on the master: it passes audio through untouched,
bit for bit, except while you are auditioning a snapshot.

The user manual is [`docs/manual/index.html`](docs/manual/index.html): open it in a
browser. It covers installing, every control with its range and default, the Cooked
score, calibration, snapshots and troubleshooting. When you change a control or a
default, update the manual in the same pull request.

```
master bus ──► Cooked Ears ──► output        (bit-transparent while LIVE)
                  │
                  ├─ listening time, loudness, loops, breaks ──► Cooked score (an estimate)
                  └─ rolling FLAC snapshots ──► A/B at the playhead, loudness-matched
```

> **The Cooked score is an estimate.** It is a rough, tunable indication of listening
> fatigue and habituation, built from simple measures of time, loudness, repetition
> and breaks. It is not a medical measurement, it says nothing about hearing damage,
> and a low score does not mean your listening is safe.

## What it tracks

- **Listening time.** Time with audio above the silence threshold (THRESH, default
  -50 LUFS momentary), for this session and for today. It is kept in a small file on
  your machine, so it survives closing the plugin, reopening the project or switching
  projects. When several Cooked Ears instances run at once (two projects, two DAWs),
  only the one that is hearing audio counts, so time is never counted twice. Offline
  bounces and freezes don't count: nobody is listening to them.
- **Loudness.** ITU-R BS.1770 K-weighted loudness, integrated over the time you were
  listening. Uncalibrated, it is shown relative to full scale in LUFS. Calibrated
  (see below), it is shown in dB SPL at your listening position.
- **Loops.** From the host transport: which bars you have heard and how often.
  When the playhead jumps back, Cooked Ears reads that as a loop and tells you, for
  example, *"You've heard bars 17-24 5 times this session."* A bar counts as heard
  once a quarter of it has played in a pass.
- **Breaks.** Silence longer than BREAK minutes (default 10) counts as a break.
  The time since your last break is shown and feeds the score. A silence longer than
  SESSION (default 2 h) starts a new session; NEW SESSION starts one by hand.

## The Cooked score

The score runs from 0 (fresh) to 100 (cooked). It is a weighted average of four
parts, each between 0 and 1:

```
time     = clamp( max( session hours / 3 , today hours / 8 ) )
loudness = clamp( loudness-hours / 4 )
loops    = clamp( log2(1 + N) / log2(64) )       N = plays of the current loop
rest     = clamp( minutes since last break / 90 )

Cooked   = 100 × (Wt·time + Wl·loudness + Wp·loops + Wr·rest) / (Wt + Wl + Wp + Wr)
```

`clamp` limits a value to 0..1. The weights are TIME, LOUD, LOOPS and REST in SETUP
(defaults 25, 30, 20, 25; each 0-100; setting one to 0 leaves that part out).

**Loudness-hours** weigh listening time by level, with the usual 3 dB exchange rate:
an hour at the anchor level is one loudness-hour, each 3 dB louder doubles it and each
3 dB quieter halves it.

```
loudness-hours += 10^((L - anchor) / 10) × seconds / 3600
```

Uncalibrated, `L` is the momentary loudness in LUFS and the anchor is -14 LUFS.
Calibrated, `L` is that loudness plus the calibration offset (dB SPL) and the anchor
is 83 dB SPL. These anchors are reference points for the estimate, not limits.

### Break nudge

When the score rises past NUDGE (default 70), a quiet amber BREAK light and a line of
text appear at the bottom of the plugin. Nothing pops up or stops the audio. OK snoozes
it for 20 minutes; it comes back only after the score has dropped 10 points below
NUDGE and crossed it again. NUDGES in SETUP turns it off.

### Calibration (optional)

1. Play a signal measured at REF on the master (default -20 LUFS; pink noise works
   well).
2. Measure the level at your listening position with an SPL meter (C-weighted, slow).
3. Set SPL to that reading and switch CALIBRATE on.

The offset (`SPL - REF`) is shown in SETUP. Without calibration Cooked Ears never
shows SPL, only relative values.

## Snapshots and A/B

While you listen, the output is recorded in the background as takes: lossless FLAC
(24-bit) with a small JSON file holding the take's timestamps, tempo map, sample rate
and per-bar loudness. A take ends when the transport stops or jumps, so each take is
one pass with its timeline positions. Takes shorter than a second or silent are
discarded. The store is capped by STORE (default 2 GB): when it is full, the oldest
takes are deleted first. Nothing is recorded during offline bounces.

**COMPARE** switches the output from LIVE to a snapshot of the same place in the song,
following the playhead. The source window chooses which:

| Source | Plays |
|---|---|
| **1 HOUR AGO** | the take nearest to an hour ago |
| **SESSION START** | the earliest take of this session |
| **YESTERDAY** | yesterday's take nearest to this time of day |
| **PICKED** | one you pick from the list of takes that cover the playhead |

The arrows step through the sources; clicking the window opens the menu. Only takes
that cover the playhead and share the session's sample rate are used. If none does,
the readout says so and you keep hearing the live mix.

The snapshot is **loudness-matched** to the newest other take at the same bars (up to
±12 dB), so you compare the mix, not the level. Switching uses a 30 ms equal-power
crossfade, so there are no clicks; the readout shows the take's age and the match.
Disk work (writing, reading, deleting) happens on a background thread. The audio
thread never allocates, locks or touches the disk.

## Privacy

All data stays on your machine: nothing is uploaded, and there is no network code.
Everything is kept in one folder:

- macOS: `~/Library/Application Support/Zanders/CookedEars`
- Windows: `%APPDATA%\Zanders\CookedEars`
- Linux: `~/.config/Zanders/CookedEars`

It holds `ledger.json` (the listening ledger), `CookedEars.settings` (SETUP) and
`Snapshots/` (one folder of takes per project). Delete the folder to start over. The
environment variable `COOKEDEARS_DATA_DIR` moves it.

## Hosts

Cooked Ears is built for every major DAW, with Ableton Live, FL Studio, Logic Pro and
Pro Tools in mind: VST3 for Live and FL Studio, AU for Logic (checked with `auval`),
AAX for Pro Tools, and a standalone app. It runs on mono or stereo buses. Loops and
the heat map need the host to report its playhead position, which all of these do
while playing.

## Controls

| Control | What it does |
|---|---|
| **COMPARE** | LIVE or the chosen snapshot, crossfaded. Automatable (parameter *Snapshot*). |
| **Source** | The window beside COMPARE: 1 HOUR AGO, SESSION START, YESTERDAY or PICKED. Arrows step, click for the menu of takes. Automatable (parameter *Source*). |
| **SETUP** | Swaps the meters for the settings below. They are shared by every instance and saved on your machine, not in the project. |
| **THRESH** | Silence threshold for listening time, -70 to -20 LUFS (default -50). |
| **BREAK** | Silence that counts as a break, 1 to 60 min (default 10). |
| **SESSION** | Silence that starts a new session, 30 min to 12 h (default 2 h). |
| **STORE** | Snapshot store size cap, 0.25 to 20 GB (default 2). |
| **TIME / LOUD / LOOPS / REST** | Score weights, 0 to 100 (defaults 25 / 30 / 20 / 25). |
| **NUDGE** | Score at which the break nudge shows, 10 to 100 (default 70). |
| **REF** | Calibration reference loudness, -36 to -6 LUFS (default -20). |
| **SPL** | Measured SPL for REF, 50 to 110 dB (default 79). |
| **NUDGES** | Break nudge on or off (default on). |
| **CALIBRATE** | Use the calibration (default off). |
| **NEW SESSION** | Starts a new session now. |
| **OK** | Snoozes the break nudge for 20 minutes. |
| **Theme** | The switch in the header: Auto, light or dark. |

## Building

JUCE is pulled automatically via CMake `FetchContent` (pinned to `8.0.4`):

```sh
cmake -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --config Release
```

In locked-down / offline environments, point at a local JUCE checkout instead:

```sh
cmake -B build -DJUCE_PATH=/path/to/JUCE
```

Built plugins land under `build/CookedEars_artefacts/`.

### AAX (Pro Tools)

On macOS and Windows the build also makes an AAX plug-in,
`build/CookedEars_artefacts/Release/AAX/ZandersCookedEars.aaxplugin`. Linux has no AAX,
so it builds VST3 and Standalone only. JUCE 8 ships the AAX SDK in its
`juce_audio_plugin_client` module, so there is nothing extra to download.

The AAX offers mono and stereo inserts. Multi-mono and AudioSuite are switched off:
multi-mono would make one instance per channel, each counting the same listening.

Pro Tools only loads AAX plug-ins signed with PACE's wraptool. An unsigned build
(every local build, and every CI build without the signing secrets) loads only in
**Pro Tools Developer**, which Avid gives to members of its AAX developer programme.
To try it, copy the `.aaxplugin` to `/Library/Application Support/Avid/Audio/Plug-Ins`
(macOS) or `C:\Program Files\Common Files\Avid\Audio\Plug-Ins` (Windows) and open
Pro Tools Developer.

#### Signing

The release workflow signs the AAX with PACE's `wraptool` when these repository
secrets are set, and leaves it unsigned (with a notice in the run) when none are:

| Secret | Used for |
|---|---|
| `PACE_ACCOUNT`, `PACE_PASSWORD` | Your PACE / iLok developer account |
| `PACE_WCGUID` | The wrap configuration GUID PACE gives you for Cooked Ears |
| `APPLE_CERTIFICATE_P12`, `APPLE_CERTIFICATE_PASSWORD` | Base64 of your Developer ID Application certificate (`.p12`) and its password (macOS) |
| `APPLE_SIGN_ID` | That certificate's identity, e.g. `Developer ID Application: Name (TEAMID)` (macOS) |
| `WINDOWS_CERTIFICATE_PFX`, `WINDOWS_CERTIFICATE_PASSWORD` | Base64 of your code-signing certificate (`.pfx`) and its password (Windows) |

If only some of a platform's secrets are set the release fails, rather than quietly
shipping an unsigned AAX. `wraptool` comes with PACE's Eden tools and needs iLok
License Manager, neither of which GitHub's hosted runners have, so signed releases
need a runner where they are installed. The workflow looks for `wraptool` on the
`PATH`, at PACE's default macOS location, or at the path in the `PACE_WRAPTOOL`
repository variable. Signing works the same by hand:

```sh
wraptool sign --verbose --account <account> --password <password> --wcguid <wcguid> \
  --signid "Developer ID Application: Name (TEAMID)" \
  --in ZandersCookedEars.aaxplugin --out signed/ZandersCookedEars.aaxplugin
```

On Windows, use `--keyfile <cert.pfx> --keypassword <password>` in place of `--signid`.

## Tests

The core (loudness, loops, score, ledger, snapshots, audition) has a headless,
framework-free test harness, and the processor and editor are tested headlessly too:
the real UI is rendered offscreen in light, dark, SETUP and while auditioning, and at
2x (on Linux this runs under `xvfb-run`):

```sh
ctest --test-dir build --output-on-failure
```

Among them, the null tests feed noise, sines, full-scale and denormal values through
the engine and the processor at 44.1, 48 and 96 kHz and check that every output
sample is bit-identical to its input. Set `COOKEDEARS_RENDER_DIR` to a folder to save
the offscreen renders as PNGs.

`rt_check` (`-DCOOKEDEARS_RT_SANITIZE=ON`, clang 20) runs the processor under
RealtimeSanitizer through listening, recording, a loop and an audition, and
`perf_bench` (`-DCOOKEDEARS_BUILD_BENCH=ON`) times `processBlock`.

## Layout

```
Source/
  PluginProcessor.{h,cpp}  host wrapper: parameters, transport, state, the 10 Hz update
  PluginEditor.{h,cpp}     the rack face: score, stats, timeline, heat map, A/B, SETUP
  EditorParts.h            score display, session timeline, bar heat map, source window, setup panel
  Format.h                 how times, levels and sentences are written on the face
  CookedEarsEngine.h       audio-thread core: passthrough, analysis reports, recording, audition
  KWeighting.h             BS.1770 K-weighting filter and LUFS maths
  LoudnessMeter.h          100 ms hops, 400 ms momentary loudness, the silence gate
  LoopCounter.h            bars heard, loop detection and play counts from the transport
  CookedScore.h            the Cooked score and the break nudge
  Exposure.h               loudness-hours
  ListeningLedger.{h,cpp}  session, today and break times in a file shared by every instance
  SessionModel.{h,cpp}     ties meter, loops, ledger and score together on the message thread
  SettingsSpec.h           every SETUP control: range, default, tooltip
  SettingsStore.{h,cpp}    SETUP saved on disk, shared by every instance
  RecordRing.h             lock-free ring carrying audio and take markers off the audio thread
  SnapshotStore.{h,cpp}    background thread: FLAC takes, the size cap, loading audition clips
  SnapshotTypes.h          take metadata, choosing a snapshot, loudness matching
  SnapshotPlayer.h         plays a clip at the playhead with click-free crossfades
  Transport.h              transport info, block reports and the lock-free report queue
  Paths.h                  where the data lives
  ParamIDs.h               the parameter IDs
  RtSafety.h               realtime-safety annotations for rt_check
  Zanders/                 the shared Zanders look and feel, theme and theme switch
Tests/
  CoreTests.cpp            framework-free core tests, including the engine null test
  PluginTests.cpp          processor + editor: null test, state, listening, offscreen renders, A/B
  rt_check.cpp             RealtimeSanitizer run
  perf_bench.cpp           nanobench timing of processBlock
docs/manual/index.html     the user manual
```

## UI

The editor follows the **Zanders Plugins Designs** system natively in JUCE (no
WebView): a brushed rack panel with screws, engraved legends, recessed readout
windows and LED meters (green, amber, red), built on the shared `Source/Zanders`
look and feel with its Auto / light / dark theme switch. The large readout is the
Cooked score with its meter; beside it the session timeline (minutes of listening,
height by loudness, blue marks for takes) and the heat map of bars by play count
(the current loop outlined, the playhead bar in amber). The LEDs follow the system's
one-meaning rule: green LISTEN, red REC, blue SNAP, amber BREAK. The face is authored
at 600 × 384 and scales up to 2x (resizable, fixed aspect ratio).

## CI

When changes land on `dev` or `main` (or when run by hand), GitHub Actions builds on
Linux/macOS/Windows, runs the unit tests, and validates the VST3 with
[`pluginval`](https://github.com/Tracktion/pluginval) at strictness level 5; the macOS job also validates the AU with `auval`. The macOS and Windows jobs upload the
unsigned AAX as its own artifact (`CookedEars-AAX-macOS` / `CookedEars-AAX-Windows`).
This build doesn't run on pull requests. On every pull request and push, separate
workflows run `rt_check` under RealtimeSanitizer, track `perf_bench` on the
[performance dashboard](https://zandersaudio.github.io/cooked-ears/dev/bench/), and
build and run the unit tests on Linux for SonarCloud's coverage.

When a pull request from `dev` is merged into `main`, the release workflow builds and
tests all three platforms and publishes a GitHub Release containing:

- a Windows x64 ZIP (VST3, AAX and standalone app),
- a Linux x64 tarball (VST3 and standalone app), and
- a universal macOS installer package (Apple Silicon and Intel).

The macOS installer puts the VST3 in `/Library/Audio/Plug-Ins/VST3`, the AU in
`/Library/Audio/Plug-Ins/Components`, the AAX in
`/Library/Application Support/Avid/Audio/Plug-Ins`, and the standalone app in
`/Applications`. On Windows, copy the ZIP's `AAX/ZandersCookedEars.aaxplugin` to
`C:\Program Files\Common Files\Avid\Audio\Plug-Ins`. After installation, restart
your DAW so it scans the newly installed plug-in. The AAX is only PACE-signed when
the signing secrets are set (see [Signing](#signing)).
