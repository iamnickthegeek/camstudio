# C1 pre-flight check panel - validation

**Status:** implemented and technically validated on the reference machine, 30
November 2026. C1 is **not marked done** in `ROADMAP.md` because the
first-time-user timing criterion has not yet been run with a real user.
**Branch:** `feat/3.4-c1-preflight`, stacked on `feat/3.4-c6-disk-guard`
**Build:** `build.cmd x64` with CamStudio closed, `/W3 /WX`, no warnings.
GitHub Actions x64 and arm64 builds pass for this branch (run 46466929484).
**Version:** unchanged at 3.3.0 (no release was cut)
**Binary SHA-256:** `95359422E5589B6806E99CFD0F398ADEEB6E09CCC52F3E03294D862A4762BDB0`
(180,224 bytes), also in
`C:\DEV\B6TEST\evidence\roadmap-c1-preflight-2026-11-30\build\binary-sha256.txt`.

The raw evidence, including the test recordings, manifests, `ffprobe` and
`certutil` output, logs, scripts and screenshots, is on the test machine at:

```
C:\DEV\B6TEST\evidence\roadmap-c1-preflight-2026-11-30\
```

The screenshots in this document are resized copies under `docs/images/`.
Recordings and the built exe are not committed.

## What the panel does

Entry points:

- Tray menu: **Pre-flight check...**. The item is disabled while recording.
- Optional Settings checkbox: **Show Pre-flight Before Recording** in Output.
  It is off by default, so normal hotkey recording still starts immediately.
- With the setting on, a capture hotkey opens the panel on that mode instead of
  starting capture. The panel's Start button then records the chosen target.
- CLI one-shots and headless runs never create or wait for the panel.

The selected target is stored in the panel and is the target Start uses. It is
not the foreground window at the moment Start is clicked.

### Target and preview

| Mode | Enumeration | Default | Preview |
|---|---|---|---|
| Monitor | `EnumDisplayMonitors` + `GetMonitorInfoW` | monitor under the cursor | GDI `BitBlt` still of the monitor |
| Window | `EnumWindows`, visible, titled, non-tool, not cloaked, not capture-excluded, not CamStudio | foreground window when capturable | `PrintWindow(PW_RENDERFULLCONTENT)`, falling back to a screen still |
| Region | existing region overlay, in select-only mode | none; the user draws a region | monitor still with the selected area outlined |

The preview is one still frame, not a live mirror. The panel hides for the
instant of a monitor/region still so it cannot photograph itself. No WGC
session is left open while the panel is idle.

### Audio levels

The panel opens its own microphone and system-audio WASAPI capture instances
only while it is visible. A 100 ms timer drains and discards that preview data
and reads a peak updated by the capture thread. Reading the peak does not consume
the ring, so a recording is never disturbed.

- The microphone meter is scaled by the configured `MicrophoneVolume`.
- A flat source is held for two seconds before the text changes, so one quiet
  frame is not called silent.
- Microphone: `No sound detected - check the microphone`.
- System audio: `No audio playing`, which is not treated as a fault.
- An unavailable device says so and can be changed in the panel; the change is
  saved to the INI.
- Preview devices are closed on hide, Start, the 5-second test and Close.
  Opening them while the panel is visible shows the Windows microphone-in-use
  indicator, as expected for a pre-flight check.

### Disk and time estimate

The panel uses the C6 helpers and the actual output folder:

```
free    = GetDiskFreeSpaceExW(output folder)
guard   = DiskGuardBytes() when the disk guard is enabled, otherwise 0
usable  = max(0, free - guard)
kbit/s  = VideoBitrate + AudioBitrate when AAC audio is on
seconds = usable * 8 / (kbit/s * 1000)
```

The panel shows the folder, free space, guard, and an approximate time such as
`about 40 h 29 min`. It states that the estimate assumes a constant video
bitrate, includes the configured AAC audio bitrate, ignores container overhead
and any file-size limit, and that a length limit may stop earlier.

FLAC has no fixed bitrate in the encoder, so the panel says the estimate uses
video bitrate only and may overestimate. It does not invent a FLAC rate.

On this machine at the time of the test:

| Settings | Free | Guard | Estimate |
|---|---:|---:|---:|
| 8000 kbit/s video + 160 kbit/s AAC | 142,346 MB | 512 MB | about 40 h 30 min |
| 20000 kbit/s video + 160 kbit/s AAC | 142,345 MB | 512 MB | about 16 h 23 min |

The final 5-second test file was 365,071 bytes over 5.08 s, about 575 kbit/s. The
encoder is VBR, so the actual file was well below the configured ceiling. The
estimate is a capacity ceiling, not a promise of the encoded size.

### Encoder

The panel reports the values `Encoder_Start` will use:

- codec and profile from `gConfig`
- `GPU encoder requested` or `software encoder`
- output resolution from the same `Encoder_ComputeOutputSize` helper used by
  the encoder (never a second set of defaults)
- configured maximum frame rate, or automatic display rate
- video bitrate and whether the container is fragmented MP4

Media Foundation does not expose which hardware MFT was selected, so a silent
fallback to software is reported as a requested hardware setting, matching the
manifest wording.

## 5-second test

The Test button uses the normal Start/Stop path:

1. Temporarily sets a 5-second duration limit and disables the size limit.
2. Closes the panel and its preview devices.
3. Starts the normal capture path for the chosen target.
4. Stops after five seconds through the normal timer.
5. Finalizes and renames the file, writes the C4 manifest, and shows the C3
   summary.
6. Restores the user's limit settings and reopens the panel with a short result.

The test file is kept as `<timestamp>-preflight-test.mp4` and cannot overwrite a
normal recording. The result line states the file name, whether the microphone
and system sources started and moved, whether the manifest was written, and that
the test file is kept.

Example from the final build:

```
20261130_165028-preflight-test.mp4
H.264 High, 1920x1080, 30 fps, 127 frames, 0 dropped frames
AAC, 48 kHz, stereo, microphone true, system audio true, 0 dropped audio
duration 5.017 s, SHA-256 matched certutil
```

## DPI and keyboard

The panel is a modeless runtime dialog that measures its own text and scales its
layout and font from the monitor DPI, following the C3 summary pattern.

- At 100%, 150% and 200% the panel measured 714x456, 1057x659 and
  1400x845 pixels; with the test result at 200% it was 1400x961. The 200%
  layout fits inside a 1080p work area.
- The host display runs at 225%; the final panel at 225% with the test result
  measured 1573x1047 and is shown in
  `docs/images/c1-panel-225-test.png`.
- Windows requires sign-out to change display scaling, so the 100/150/200
  measurements used a test-only DPI override in the harness. The override is not
  in the committed source; the actual 225% capture is from the final binary.
- Tab order is Mode, Target, Select region, Refresh, Microphone, Mic device,
  System audio, Settings, Test, Start, Close.
- Focus opens on Mode; Enter starts the default Start action from the combos or
  the panel; Esc closes. Focus is visible on the standard controls.
- Region drawing itself uses the mouse because it is a drag on the overlay;
  after the region is chosen, Start and Esc are keyboard actions.

## Test table

| Test | Result |
|---|---|
| `build.cmd x64`, CamStudio closed, no warnings | pass |
| Panel shows target, mic/system levels, disk, estimate and encoder | pass |
| Monitor target, default under cursor | pass; manifest `capture_mode` `monitor` |
| Window target chosen in the panel (Notepad), recorded without restart | pass; manifest `capture_mode` `window`, 1920x854 |
| Region chosen through the overlay, recorded without restart | pass; manifest `capture_mode` `region`, 800x500 |
| Target change does not use the foreground window at Start | pass; all three modes recorded the selected target |
| Microphone meter moves with ambient sound | pass; `-29` to `-39 dBFS` observed |
| System-audio meter moves with a real 440 Hz tone | pass; `-11 dBFS` captured |
| Flat microphone after two seconds is labelled, not called from one frame | pass; gain 0% and unavailable-device cases |
| Unavailable microphone can be fixed in the panel | pass; selected Default microphone and the meter returned |
| Preview devices close before recording | pass; 5-second test had 0 dropped audio |
| 5-second test file is playable and has an audio stream | pass; `ffprobe` H.264 + AAC, 5.16 s |
| Manifest audio fields match the test | pass; microphone true, system audio true, 0 dropped |
| C3 summary appears after the test | pass |
| Test file is kept and named `-preflight-test` | pass |
| User limit settings are restored after the test | pass; INI unchanged after the run |
| Disk estimate at 8000 and 20000 kbit/s | pass; 40 h 30 min and 16 h 23 min shown |
| C6 guard still prevents start from the panel | pass; refusal showed folder, free space, guard and action |
| CLI one-shot never shows the panel | pass |
| CLI exit codes 0 / 1 / 2 | pass; 0 saved, 1 bad arguments, 2 cannot start |
| Keyboard Tab order and visible focus | pass; order logged in evidence |
| Enter starts and Esc closes | pass |
| 100% / 150% / 200% layouts | pass; no clipped or overlapping text |
| Panel at the host's actual 225% | pass |
| Normal hotkey start/stop and C3 summary | pass |
| 60 fps short recording after closing the panel | pass; 457 frames, 0 dropped frames, 0 dropped audio |
| No new network calls while the panel is open | pass; 0 TCP and 0 UDP endpoints |
| Settings checkbox present and readable | pass; Output group |

## Screenshots

| Image | What it shows |
|---|---|
| `docs/images/c1-panel-100.png` | panel at 100% |
| `docs/images/c1-panel-150.png` | panel at 150% |
| `docs/images/c1-panel-200.png` | panel at 200% |
| `docs/images/c1-panel-225-test.png` | final panel at the host's 225%, with the 5-second test result |
| `docs/images/c1-target-window.png` | window target and still preview |
| `docs/images/c1-target-region.png` | region target and outlined still preview |
| `docs/images/c1-system-audio.png` | system-audio meter moving with the test tone |
| `docs/images/c1-mic-unavailable.png` | unavailable microphone message |
| `docs/images/c1-mic-fixed.png` | microphone fixed by choosing the default device |
| `docs/images/c1-guard-refusal.png` | C6 guard refusal reached from the panel |

## Known gaps

- **First-time-user timing is not measured.** The panel is designed to be one
  window and the internal keyboard run starts a correct recording, but the
  roadmap criterion is a first-time user under 60 seconds. No user pilot was
  run, so C1 is not marked done.
- The 5-minute 1080p60 soak was not repeated for C1. A short 60 fps run
  produced 457 frames, 0 dropped frames and 0 dropped audio; the 5-minute
  microphone + system run from C3/C4 remains the long-run reference.
- The 100/150/200 layouts were measured with a test-only DPI override because
  Windows scaling changes need a sign-out. The host's actual 225% layout was
  captured from the final binary.
- A hardware microphone mute was not available to the harness. Flat-meter
  behaviour was exercised with 0% microphone gain and with an unavailable
  device; both show a flat bar and the two-second message. The real mute path
  should be checked on the next machine.
- Region selection is a mouse drag on the overlay by design. The rest of the
  panel is keyboard-operable.
- AMD hardware, logoff and a different-DPI laptop remain untested, as in C3,
  C4 and C6.
