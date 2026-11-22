CamStudio
=========

Simple and efficient screen recording utility for Windows (formerly wcap).

Current build artifacts use CamStudio executable naming: `camstudio-x64.exe` or `camstudio-arm64.exe`.
Legacy `wcap` references are retained below for historical migration context.

**WARNING**: Windows Defender or other AV software might report false positive detection

Rebrand And Migration Notes
===========================

 * executable naming is now `camstudio-<arch>.exe`
 * on first run, if `camstudio-<arch>.ini` is missing, CamStudio can load legacy `wcap-<arch>.ini` and save forward to the new filename
 * settings are now written under INI section `[camstudio]` with fallback reads from legacy `[wcap]` during migration
 * historical `wcap` references are intentionally retained in docs/changelog for attribution and migration context

Features
========

 * press <kbd>Ctrl + PrintScreen</kbd> to start recording current monitor (where mouse cursor currently is positioned)
 * press <kbd>Ctrl + Win + PrintScreen</kbd> to start recording currently active window
 * press <kbd>Ctrl + Shift + PrintScreen</kbd> to select & record fixed region on current monitor
 * press <kbd>Ctrl + Shift + P</kbd> to pause/resume recording (default, configurable in shortcuts)
 * press any of previous combinations to stop recording
 * right or double-click on tray icon to change settings
 * if a shortcut cannot be registered, startup/settings warning lists which shortcut(s) conflicted
 * capture processing runs off the UI thread so stop/pause hotkeys remain responsive under heavier load
 * tray menu and settings include a **Donate** button with copyable crypto donation addresses
 * About dialog includes corrected original wcap author credits and direct links to the wcap project and Nick Smith
 * About dialog text handling supports longer legal/copyright notice content reliably
 * About dialog hyperlinks now match dialog text scaling while remaining underlined/clickable
 * About dialog credits are presented as stacked centered lines (wcap URL/author line and separate Nick Smith name/link) to avoid cramped text
 * settings include a manual underlined `Check For Updates` hyperlink that fetches update metadata from `https://camstudio.org/latest.txt`
 * video encoded using [H264/AVC][], [H265/HEVC][] or [AV1][], with 10-bit support for HEVC and AV1
 * audio encoded using [AAC][] or [FLAC][]
 * optional microphone capture with selectable input device and adjustable mic volume (0-200%)
 * by default microphone and system audio are recorded into a **single mixed audio track** for broad editor/player compatibility
 * system audio and microphone capture are independently selectable (system only, microphone only, both, or none)
 * recordings are written through a temporary file and finalized to avoid accidental overwrite and improve crash safety
 * disk space guard can block recording start when free space is below configured minimum (`EnableDiskGuard`, `MinFreeSpaceMB` in `.ini`)
 * optional adaptive governor can lower effective capture fps under heavy drop conditions (`EnableAdaptiveGovernor`, `MinAdaptiveFps`, `MinAdaptiveBitrateKbps`)
 * optional delayed start countdown before capture (`StartDelaySec`, range `0..5`) with tray text plus centered on-screen countdown overlay (`ShowStartCountdownOverlay`, cancel by pressing a capture hotkey again)
 * CLI one-shot capture mode with `--mode`, `--duration`, `--output`, `--system-audio`, `--mic`, `--minimize`
 * limit-length/`--duration` stop is enforced by wall-clock fallback even if frame callbacks stall temporarily
 * quality presets (`Performance`, `Balanced`, `Quality`) in settings, mapped to existing video fields
 * for window capture record full window area (including title bar/borders) or just the client area
 * window capture can record **application local audio**, no other system/process audio included
 * options to exclude mouse cursor from capture, disable recording indication borders, or rounded window corners
 * can limit recording length in seconds or file size in MB's
 * can limit max width, height or framerate - captured frames will be automatically downscaled
 * when limiting max width/height - can perform **gamma correct resize**
 * optional **improved color conversion** - adjust output YUV values to better match brightness to original RGB input

Details
=======

CLI One-Shot Mode
=================

Run CamStudio from command line for one-shot capture:

```
camstudio-x64.exe --mode monitor --duration 30 --output "C:\Recordings\clip.mp4" --system-audio on --mic on --minimize
```

Supported CLI flags:

 * `--mode monitor|window|region` (required)
 * `--duration <seconds>` (optional, `0..86400`; when omitted, recording stops manually)
 * `--output <file-or-folder>` (optional)
 * `--system-audio on|off` (optional)
 * `--mic on|off` (optional)
 * `--audio on|off` (optional, legacy alias for `--system-audio`)
 * `--minimize` (optional)

Exit code is non-zero on invalid arguments or capture start failure. Timed CLI capture also uses wall-clock fallback to stop even when frame delivery stalls.

Quality Presets
===============

Settings dialog includes three lean presets that update existing video controls:

 * `Performance`: `1280x720`, `30 fps`, `4000 kbit/s`
 * `Balanced`: `1920x1080`, `60 fps`, `8000 kbit/s`
 * `Quality`: `2560x1440`, `60 fps`, `12000 kbit/s`

Preset selection is stored as `LastPreset` in `.ini`. Individual field values remain authoritative.

Manual Update Check
===================

Open Settings and click the `Check For Updates` link (under Shortcuts). CamStudio runs the check asynchronously and keeps the Settings dialog responsive.

Update metadata is fetched from `https://camstudio.org/latest.txt` and should contain:

```
version=3.2
description=Short release summary text
url=https://camstudio.org/download/3-2/
```

If a newer version is found, CamStudio shows a dialog with the version/summary and a `View Update` button that opens the provided URL in your default browser.

CamStudio (formerly wcap) uses [Windows.Graphics.Capture][wgc] API available since **Windows 10 version 1903, May 2019 Update (19H1)** to capture
contents of window or whole monitor. Captured texture is submitted to Media Foundation to encode video to mp4 file with
hardware accelerated codec. Using capture from compositor and hardware accelerated encoder allows it to consume very
little CPU and memory.

You can choose in settings to capture only client area or full size of window - client area will not include title bar and
borders for standard windows style. Recorded video size is determined by initial window size.

By default hardware encoder is enabled, you can disable it in settings Make sure your GPU drivers are updated if something is
not working with hardware video encoding. Then video will be encoded using [Microsoft Media Foundation H264][MSMFH264]
software encoder. You might want to explicitly use software encoder on older GPU's as their hardware encoder quality is not great.

Audio is captured using [WASAPI loopback recording][] and encoded using [Microsoft Media Foundation AAC][MSMFAAC] encoder, or
undocumented Media Foundation FLAC encoder (it seems it always is present in Windows 10 and 11).

Recorded mp4 file can be set to use fragmented mp4 format in settings (only for H264 codec). Fragmented mp4 file does not
require "finalizing" it. Which means that in case application or GPU driver crashes or if you run out of disk space then
the partial mp4 file will be valid for playback. The disadvantage of fragmented mp4 file is that it is a bit larger than
normal mp4 format, and seeking is slower.

You can use settings dialog to restrict max resolution of video - captured image will be scaled down to keep aspect ratio
if you set any of max width/height settings to non-zero value. Similarly framerate of capture can be reduced to limit
maximum amount of frames per second. Setting it to zero will use compositor framerate which is typically monitor refresh
rate. Lower video framerate will give higher quality video for same bitrate and reduced GPU usage. If you notice too many
dropped frames during recording, try reducing video resolution and framerate.

Capture of mouse cursor can be disabled only when using Windows 10 version 2004, May 2020 Update (20H1) or newer.

On Windows 11 you can disable yellow recording borders, or rounded window corners.

HEVC Software Encoding
======================

HEVC encoding in software (on CPU) will require installing HEVC Video Extensions from Windows Store. It will support only
8-bit encoding. You can get direct download to installer package without using Windows Store application with following steps:

1) open https://store.rg-adguard.net/
2) search `https://www.microsoft.com/store/productId/9n4wgh0z6vhq` for `Retail` channel
3) download & run .appxbundle package it gives you

Creating gif from mp4
=====================

If you want to create gif file out of recorded mp4 file, you can use following .bat file:

    ffmpeg.exe -hide_banner -nostdin -loglevel fatal -stats -y -i %1 -filter_complex "[0]fps=15,split[v0][v1];[v0]palettegen=stats_mode=full[p];[v1][p]paletteuse" %~n1.gif

Or to create new palette every frame for more colors, but larger file size:

    ffmpeg.exe -hide_banner -nostdin -loglevel fatal -stats -y -i %1 -filter_complex "[0]fps=15,split[v0][v1];[v0]palettegen=stats_mode=single[p];[v1][p]paletteuse=new=1" %~n1.gif

Put this line in `make_gif.bat` file, place [ffmpeg][] executable next to it and then simply drag & drop .mp4 file on top of it.
Change `fps=15` to desired gif fps (or remove to use original video fps). Check the [paletteuse][] filter arguments for
different dither methods.

Building
========

To build the binary from source code, have [Visual Studio][VS] installed, and simply run `build.cmd`.

License
=======

This is free and unencumbered software released into the public domain.

Anyone is free to copy, modify, publish, use, compile, sell, or distribute this software, either in source code form or as
a compiled binary, for any purpose, commercial or non-commercial, and by any means.

[wcap-x64.exe]: https://raw.githubusercontent.com/wiki/mmozeiko/wcap/wcap-x64.exe
[wcap-arm64.exe]: https://raw.githubusercontent.com/wiki/mmozeiko/wcap/wcap-arm64.exe
[wgc]: https://blogs.windows.com/windowsdeveloper/2019/09/16/new-ways-to-do-screen-capture/
[MSMFH264]: https://docs.microsoft.com/en-us/windows/win32/medfound/h-264-video-encoder
[VS]: https://visualstudio.microsoft.com/vs/
[WASAPI loopback recording]: https://docs.microsoft.com/en-us/windows/win32/coreaudio/loopback-recording
[MSMFAAC]: https://docs.microsoft.com/en-us/windows/win32/medfound/aac-encoder
[ffmpeg]: https://ffmpeg.org/
[paletteuse]: https://ffmpeg.org/ffmpeg-filters.html#paletteuse
[H264/AVC]: https://en.wikipedia.org/wiki/Advanced_Video_Coding
[H265/HEVC]: https://en.wikipedia.org/wiki/High_Efficiency_Video_Coding
[AV1]: https://en.wikipedia.org/wiki/AV1
[AAC]: https://en.wikipedia.org/wiki/Advanced_Audio_Coding
[FLAC]: https://en.wikipedia.org/wiki/FLAC
