# CamStudio

CamStudio is a free, open-source screen recorder for Windows. It captures your desktop, a single window, or a selected region and saves the result as MP4 using modern codecs such as H.264/AVC, H.265/HEVC, and AV1.

Originally released in 2001, CamStudio has been revived for modern Windows with the V3 line: a completely new capture engine, GPU-assisted encoding, cleaner controls, and a simpler workflow focused on recording without subscriptions, paywalls, or unnecessary complexity.

## Status

- Current release: CamStudio 3.3.0, November 2026 — the adaptive frame rate now reacts and recovers correctly, audio keeps sync under pressure, video is prioritised under load, diagnostics are off by default, and CLI one-shots can run alongside the tray app; 3.2.0 was the first public source release
- Beta: CamStudio 3.4.0 beta 2, December 2026 - pre-flight check, recording HUD, post-recording summary, JSON manifest, local diagnostic report, disk guard, tray health tooltip and the Teams/Zoom call-audio fallback ([beta page](https://camstudio.org/camstudio-3-4-beta))
- Previous: CamStudio 3.1 beta (March 2026); CamStudio 3.0 (March 2025)
- Supported platforms: Windows 10 version 1903 or later, and Windows 11
- Architecture: 64-bit
- Website: https://camstudio.org
- Usability plan: [ROADMAP.md](ROADMAP.md)

## Current Features

- Full screen, active window, and custom region capture
- MP4 output with H.264/AVC, H.265/HEVC, and AV1 encoding
- GPU-accelerated encoding with software fallback
- System audio capture and application-local audio capture
- AAC and FLAC audio encoding
- Configurable output folder and optional "open when finished" behavior
- Pre-flight check panel with a target preview (monitor, window or region), live microphone and system-audio meters, free disk space, an approximate recording time, the encoder settings and a kept 5-second test ([details](docs/2026-11-30-c1-validation.md))
- Recording HUD while a recording is running: `STARTING`/`REC`/`PAUSED`, elapsed time with pauses excluded, microphone and system levels, free space and pause/resume/stop, excluded from the output with display affinity and click-through outside its controls ([details](docs/2026-11-30-c2-validation.md))
- Tray health tooltip with `Ready`, `Recording` and `Paused` elapsed time and a `Problem` reason, using the same pause-excluded clock as the HUD ([details](docs/2026-12-05-c7-validation.md))
- Post-recording summary with duration, resolution, frame rate, audio, drops and size, plus Open, Show in folder, Copy path and Delete
- JSON manifest beside every finished recording with SHA-256, UTC timestamps, the settings actually used and drop counters ([schema](docs/recording-manifest.md))
- Local diagnostic report from the tray menu: a chosen folder with app, Windows, GPU/driver and settings details plus the tail of opt-in diagnostics, no recording content and nothing uploaded ([details](docs/2026-11-30-c5-validation.md))
- Disk guard with a start-time refusal, an in-recording low-space warning and a clean stop before the drive fills ([details](docs/2026-11-30-c6-validation.md))
- Recording limits by duration or file size
- Fragmented MP4 by default for H.264, so a crash, kill or logoff keeps the recording playable; unfinished files are renamed and listed at next launch
- Resolution, frame rate, bitrate, and scaling controls
- Window capture options including client-area-only capture, rounded-corner preservation, and recording border controls
- Lightweight tray-based workflow with a small resource footprint

## Default Hotkeys

| Action | Default hotkey |
| --- | --- |
| Capture current monitor | `Ctrl + F9` |
| Capture active window | `Ctrl + Win + F9` |
| Capture selected region | `Ctrl + Shift + F9` |

Use the same hotkey again to stop the recording.

## Quick Start

1. Download the latest build from https://camstudio.org or from this repository's Releases page.
2. Launch `camstudio-x64.exe`. V3 builds are distributed as a portable executable.
3. Choose your output folder, capture mode, video codec, and audio settings.
4. Start recording with one of the default hotkeys.
5. Press the same hotkey again to stop. CamStudio saves the recording as an MP4 file, shows a summary, and writes a JSON manifest beside it.

## Brief History

- 2001: CamStudio 1.0 is released by RenderSoft as open-source screen recording software.
- Early 2000s: later releases continue under the GPL era while ownership and distribution change around the original product.
- May 2005: CamStudio.org is launched to keep the project available and preserve access to community-used releases.
- 2010s: the 2.x line remains the public face of CamStudio, with 2.7.4 becoming the final 2.7.x release.
- 2024: work begins on a figuring out how to use AI to build a V3 of the project from the ground up for current Windows capture APIs.
- March 8, 2025: "wcap" public domain screen recorder now forms the foundations of CamStudio 3.0 with a complete rebuild based on the Windows Graphics Capture API.
- 2026: the 3.1 cycle focuses on recording controls, audio routing, reliability, diagnostics, and general polish.

## What's New in 3.1

- Pause and resume recording with a dedicated hotkey
- Delayed-start recording with an on-screen countdown
- Quality presets for faster setup
- One-shot command-line capture for repeatable runs and simple automation
- More flexible audio routing: microphone only, system or app audio only, both together, or no audio
- Microphone device selection and microphone gain control
- Safer recording finalization through temporary output files before rename
- Better output-folder checks and clearer startup error handling
- Built-in manual update checks and stronger diagnostic logging
- Better stop/finalize behavior under load, including browser-heavy recording scenarios

Known issue: combined microphone plus system audio is much better than in earlier
builds, but some hardware combinations can still produce mild single-track
crackle.

## Known Issues

- **Teams, Zoom and Discord call audio:** Windows does not expose call audio to
  application-local capture. With **Local Audio (no calls)** enabled, a window
  recording of a Teams/Zoom/Discord call will have a silent audio track even
  though the call is audible. Turn that option off for call recordings;
  CamStudio then records system audio. Monitor and region capture already use
  system audio. This is a Windows limitation, not a headset or permission issue.
- **Optional call-audio fallback:** with **Local Audio (no calls)** on, enable
  **System audio fallback** to run endpoint loopback beside the app stream. If
  the app stream is silent, CamStudio records the output device instead, which
  includes Teams/Zoom/Discord call audio. The fallback records all sound on that
  output device while it is active, so leave it off when app-only audio matters.

## System Requirements

- Windows 10 version 1903 or newer, or Windows 11
- 64-bit processor
- 4 GB RAM minimum, 8 GB recommended
- DirectX 11 compatible graphics hardware with current drivers
- At least 500 MB free disk space for the app, plus additional space for recordings
- Administrator approval may be required on first launch for screen capture permissions

Notes:

- H.264 is the default and most compatible codec.
- H.265/HEVC and AV1 depend on driver and hardware support.
- Some HEVC workflows may require Microsoft HEVC Video Extensions.
- The recording HUD uses `WDA_EXCLUDEFROMCAPTURE`. It appears only on Windows
  10 version 2004 or later; older supported builds record without the HUD
  rather than putting a block in the recording.

## Building From Source

Requires Visual Studio 2019 or newer with the **Desktop development with C++**
workload, which provides `cl.exe`, `rc.exe` and `fxc.exe` (Windows SDK).

```
build.cmd            :: release, host architecture
build.cmd x64        :: release, x64
build.cmd arm64      :: release, arm64
build.cmd debug      :: debug, /Od /Z7 plus AddressSanitizer on x64
```

Output is `camstudio-x64.exe` or `camstudio-arm64.exe` in the repository root.
`build.cmd` locates Visual Studio with `vswhere` and compiles the HLSL shaders
into `shaders/*.h` on every build, so those headers are generated, not tracked.

There is no external dependency beyond the Windows SDK and the Visual C++
runtime. The project is a single translation unit: `camstudio.c` includes the
module headers.

## Contributing

Bug reports, testing feedback, and patches are welcome. If you open an issue, include:

- Your Windows version
- Your GPU and driver version, if known
- The capture mode you used: monitor, window, or region
- The video codec and audio settings you used
- Whether the issue still happens with GPU encoding disabled
- Any diagnostic files or logs available from the build you tested

## Related Links

- Main website: https://camstudio.org
- Changelog: https://camstudio.org/changelog
- 3.1 beta overview: https://camstudio.org/camstudio-3-1-beta
- Legacy releases: https://camstudio.org/legacy

## License

Although the wcap capture engine that CamStudio V3 is built on was released into
the public domain under the Unlicense, the CamStudio-specific code in this
repository is released under the GNU General Public License version 2 or later,
matching earlier CamStudio releases. The public-domain portions remain public
domain and are not restricted by that licence.

See `LICENSE` (GPL v2), `LICENSE-wcap` (public-domain engine) and `NOTICE`
(name history, licence scope and affiliation disclaimers).
