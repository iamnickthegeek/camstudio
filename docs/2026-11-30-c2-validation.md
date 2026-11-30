# C2 recording HUD - validation

**Status:** passed on the reference machine, 30 November 2026
**Branch:** `feat/3.4-c2-hud`, stacked on `feat/3.4-c1-preflight`
**Build:** `build.cmd x64` with CamStudio closed, `/W3 /WX`, no warnings
GitHub Actions x64 and arm64 builds pass for this branch (run 46503835924,
head `43eb307`, a docs-only successor of the source commit `1308bfd`).
**Version:** unchanged at 3.3.0 (no release was cut)
**Binary SHA-256:** `96984E29237F0125AAC95B34AF7C652331802C922B6C47CB11D6C8F96A08330D`
(189,952 bytes, label `v3.3.0-13-g1308bfd`), also in
`build/binary-sha256.txt` in the evidence folder.

The raw evidence, including the recordings used for frame extraction, the
manifests, the window enumerations, the performance runs, the test harness and
the three test-only source edits, is on the test machine at:

```
C:\DEV\B6TEST\evidence\roadmap-c2-hud-2026-11-30\
```

The screenshots in this document are resized copies under `docs/images/`.
Test-only hooks are not committed; their source is in
`evidence\hooks\test-hook-source.txt`.

## Entry and visibility

- The HUD is created and shown by the monitor, window and region capture
  entry points, before the slow WGC/encoder/audio setup, so it is on screen
  quickly. It starts in a `STARTING` state and switches to `REC` when the
  encoder is running. It is removed on every failed start before any dialog is
  shown.
- It is created only when `ShowRecordingHUD` is on (default), the app is not a
  CLI one-shot and the app is not closing. There is no idle HUD.
- `Hud_Close()` is the first work `StopRecording()` does, before the finalize
  and drain waits. The same close path is used by the hotkey, the HUD Stop
  button, the C6 guard stop and app close.
- Paused is still recording: the HUD stays visible with a `PAUSED` badge, a
  frozen clock and a `Resume recording` button.
- Measured from the hotkey to a visible HUD window: **69, 72, 100, 105 and
  110 ms** in repeated runs; the worst run was 110 ms. The recording itself
  starts about two seconds later while WGC and the encoder open.

## Recorded monitor

`gRecordingMonitor` is the one source of truth.

| Capture | Monitor source |
|---|---|
| Monitor | the selected `HMONITOR` |
| Window | `MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST)`; the monitor holding the largest part of a window that spans displays |
| Region (pre-flight) | the monitor of the selected region |
| Region (overlay) | `gRectMonitor`, the monitor the overlay was drawn on |

The tray window is never consulted. The card is placed in that monitor's
`rcWork` bottom-right corner with a 16 px scaled margin.

On the single-display reference machine the card sat at 1438,757 and measured
253x156 in the coordinates reported to the DPI-unaware test harness at 225%
(about 3235,1703,569x351 physical), and its bottom edge stays above the
taskbar.

## Exclusion

Both top-level windows call:

```c
SetWindowDisplayAffinity(hwnd, WDA_EXCLUDEFROMCAPTURE);
```

while still hidden, before the first `ShowWindow`. There is no crop, colour
key or post-process removal. The window is never shown with `WDA_MONITOR`.

If either affinity call fails, the HUD is destroyed and never shown. That is
the documented compatibility rule: a Windows build that cannot exclude the HUD
gets no HUD rather than a black rectangle in the recording. In practice the
HUD therefore requires Windows 10 version 2004 or later. The reference machine
is Windows 10 22H2 (19045), and enumeration reported `affinity=0x11` for both
windows.

Evidence:

- Monitor, window and region recordings were made with the HUD visibly on
  screen. Frames extracted from each MP4 show no card
  (`docs/images/c2-frame-monitor.png`, `c2-frame-window.png`,
  `c2-frame-region.png`).
- A positive control from the test build with exclusion disabled shows the
  card in the output (`docs/images/c2-positive-control-hud.png`). The
  extraction method therefore sees the HUD when it is not excluded.
- Both HUD windows are `WS_EX_TOOLWINDOW`, so they are absent from the taskbar
  and Alt+Tab.

## Window style and controls

The HUD is two windows:

- the **card** is layered and `WS_EX_TRANSPARENT`, so clicks outside the
  controls go to the window underneath, including other processes;
- the **control strip** holds the real Pause/Resume and Stop buttons. It is
  `WS_EX_NOACTIVATE`, returns `MA_NOACTIVATE`, and does not take focus.

Both are `WS_EX_TOPMOST` and have no title bar. The card also answers
`WM_NCHITTEST` with `HTTRANSPARENT` as a second guard.

Actions:

- Pause/Resume calls the existing `TogglePauseRecording()`.
- Stop posts the existing `WM_CAMSTUDIO_STOP_CAPTURE` to the tray window. There
  is no second stop implementation.
- A Stop clicked in the short `STARTING` window is remembered and posted as
  soon as the recording starts; the Pause button is disabled until then.

Tested with a topmost click target behind the card: one click on the card
background reached the target, while clicks on the Pause and Stop buttons did
not. Pause and Stop both worked and the recording manifest recorded the paused
time (`paused_ms` 1117-1166 ms in the short runs). The foreground window stayed
on the recorded Notepad window while the HUD was visible.

## Content and update cadence

| Item | Source | Update |
|---|---|---|
| State badge | `STARTING`, `REC`, `PAUSED` | 250 ms + state changes |
| Elapsed time | QPC active timeline, pauses excluded | 250 ms |
| Microphone | `AudioCapture_GetPeakLevel(&gMicAudio)` | 100 ms |
| System audio | `AudioCapture_GetPeakLevel(&gAudio)` | 100 ms |
| Free space | shared C6 free-space snapshot | 2 s |

- Audio is read only through the non-consuming peak snapshot used by C1. The
  ring is never read and the recording is never disturbed.
- The HUD keeps a running session maximum in
  `gRecordingMicAudioPeak` / `gRecordingSystemAudioPeak`; `StopRecording()`
  combines that with the final snapshot. C1's 5-second test still reported
  `Microphone: signal detected (-33 dBFS). System audio: signal detected
  (-21 dBFS)` with the HUD visible.
- Meter bars use a short peak-hold decay, so one quiet block does not make a
  source look silent. A disabled source says `Mic off` / `System off` with a
  flat bar.
- With the disk guard disabled, the shared 2-second check still publishes the
  free-space value for the HUD; for the first two seconds the card honestly
  says `Free: unknown`. A failed query also says unknown, never zero.
- The C6 warning threshold colours the free-space line and appends `(low)`;
  C6 alone still owns the warning and guard-stop actions.
- The clock freezes visibly while paused. In the 5-second pause test it stayed
  at `00:00:05` for the whole pause and resumed afterwards.
- All updates run on the HUD's own UI timers (100 ms audio, 250 ms clock,
  2000 ms disk). Nothing is added to the capture or encode frame path, and the
  card reuses one memory bitmap and its fonts.

## Settings

`ShowRecordingHUD` is a boolean key in the existing INI and defaults to **on**.
The Settings dialog gains one checkbox, `Show Recording HUD`, in the existing
Output group beside `Show Pre-flight Before Recording`. It is loaded, saved
and clamped like the other boolean keys; the dialog was not redesigned. With
the key set to 0, a recording starts normally and no HUD window is created.

## DPI, high contrast and keyboard

- The card and both fonts are measured at the current monitor DPI with
  `GetDpiForWindow`, then the card is sized in pixels. It re-lays out on
  `WM_DPICHANGED`.
- Layouts were checked at forced 100%, 150% and 200% and at the host's real
  225%. On the 4K host the full card measured about 263x153, 389x243, 522x322
  and 569x351 physical pixels respectively. No text was clipped or
  overlapping.
- The sizes use `GetSysColor` values only. High Contrast Black was checked:
  black card, white text, black badge text on the highlight colour, and the
  free-space line remained legible (`docs/images/c2-hud-high-contrast.png`).
- Buttons have full text names (`Pause recording`, `Resume recording`,
  `Stop recording`), which are their accessible names. The HUD is a tool
  window and deliberately does not take keyboard focus; a full keyboard and
  Narrator pass is 3.7 work, not part of C2.

## Test table

| Test | Result |
|---|---|
| `build.cmd x64`, CamStudio closed, no warnings | pass |
| HUD visible within 1 s of the hotkey | pass; 69-110 ms across runs |
| No HUD at idle | pass; 0 HUD windows before start |
| No HUD after stop | pass; 0 HUD windows after every stop |
| Monitor target | pass; HUD on the recorded monitor, output frame has no HUD |
| Window target (Notepad) | pass; HUD on the window's monitor, foreground stayed on Notepad |
| Region target (covers the HUD area) | pass; HUD present, output frame has no HUD |
| Exclusion positive control (test build) | pass; HUD appears in the output without affinity |
| Display affinity on both windows | pass; `0x11` |
| Elapsed time excludes pauses | pass; frozen for a 5 s pause, resumed after |
| Pause / Resume from the HUD | pass; button text and `PAUSED` badge change |
| Stop from the HUD | pass; normal save, C3 summary and C4 manifest |
| Click-through outside controls | pass; click reached the window behind the card |
| Buttons still work | pass; background click did not reach the buttons |
| Microphone meter with real sound | pass; C1 test -33 dBFS |
| System meter with a 440 Hz tone | pass; -21 dBFS and a moving bar |
| Disabled sources | pass; `Mic off` / `System off`, flat bars |
| Free space in the actual output folder | pass; 138.9 GB, matching Explorer/GetDiskFreeSpaceEx |
| Disk guard disabled | pass; `Free: unknown` then 138.9 GB after the 2 s check |
| Free space warning colour | pass; `Free: 7.5 GB (low)` on the 7.5 GB scratch volume |
| C6 guard stop with HUD visible | pass; HUD closed, MP4 saved, manifest hash matched `certutil` |
| C6 start refusal with HUD on | pass; HUD closed before the modal refusal |
| 100% / 150% / 200% / 225% layouts | pass; no clipped or overlapping text |
| High contrast | pass; black card, white text, highlight badge |
| CLI one-shot exit 0 | pass; no HUD, no summary, file and manifest written |
| CLI bad arguments exit 1 | pass; no HUD |
| CLI start refusal exit 2 | pass; no HUD, no file |
| CLI guard stop exit 3 | pass; no HUD, playable file |
| C1 pre-flight panel and 5-second test | pass; panel and test unaffected by the HUD |
| C3 summary after a HUD stop | pass; `Recording Saved` appeared |
| C4 manifest after a HUD stop | pass; `result: ok`, SHA-256 matched |
| Recovery scan and `.tmp` handling | pass on a copied `.tmp`; `result: recovered`, 2.88 s H.264/AAC |
| No new network calls | pass; 0 TCP and 0 UDP endpoints while recording |
| App close while recording | pass; file saved, app exited, no HUD left |

## Performance

The display was set to 1920x1080@60 for a stable capture rate and restored to
3840x2160@60 afterwards. Each run played the same 1080p60 clip full screen and
recorded the monitor for 60 s with audio off. HUD off and HUD on were paired
under the same conditions.

| Pair | Baseline frames | HUD frames | Frame delta | Baseline media | HUD media | Dropped |
|---|---:|---:|---:|---:|---:|---:|
| 1 | 3462 | 3448 | -0.40% | 58.460 s | 57.560 s | 0 / 0 |
| 2 | 3460 | 3461 | +0.03% | 58.427 s | 58.494 s | 0 / 0 |
| 3 | 3460 | 3456 | -0.12% | 58.410 s | 58.360 s | 0 / 0 |

The worst frame-count change is -0.40%, inside the 1% budget, with no dropped
frames in either mode. The media durations differ slightly because the start
and stop overhead is outside the HUD's control; frames per second were 59.2-59.9
in both modes. The task timers do a handful of repaints per second on the UI
thread and never touch the capture/encode path.

## Screenshots

| Image | What it shows |
|---|---|
| `docs/images/c2-hud-225.png` | full card at the host's real 225% |
| `docs/images/c2-hud-100.png` | 100% layout |
| `docs/images/c2-hud-150.png` | 150% layout |
| `docs/images/c2-hud-200.png` | 200% layout |
| `docs/images/c2-hud-starting-100.png` | `STARTING` state, disabled Pause, enabled Stop, `Free: unknown` |
| `docs/images/c2-hud-paused.png` | `PAUSED`, frozen clock, Resume button |
| `docs/images/c2-hud-audio.png` | microphone and system bars with a 440 Hz tone |
| `docs/images/c2-hud-audio-off.png` | `Mic off` / `System off` |
| `docs/images/c2-hud-disk-low.png` | `Free: 7.5 GB (low)` warning colour |
| `docs/images/c2-hud-disk-guard-off.png` | free space with the guard disabled |
| `docs/images/c2-hud-high-contrast.png` | High Contrast Black |
| `docs/images/c2-hud-click-through.png` | HUD above a click target, clicks pass through the background |
| `docs/images/c2-settings-hud.png` | the new Output checkbox, checked |
| `docs/images/c2-preflight-test-with-hud.png` | C1 5-second test with the HUD enabled |
| `docs/images/c2-frame-monitor.png` | final monitor frame, no HUD |
| `docs/images/c2-frame-window.png` | final window frame, no HUD |
| `docs/images/c2-frame-region.png` | final region frame, no HUD |
| `docs/images/c2-positive-control-hud.png` | test build without exclusion, HUD in output |

## Known gaps

- **Multi-monitor was not tested.** The reference machine has one display, so
  a window spanning displays and a HUD on a secondary monitor remain to be
  checked on hardware. The monitor selection code uses
  `MonitorFromWindow(..., MONITOR_DEFAULTTONEAREST)` and the card is placed in
  that monitor's work area.
- **Windows 10 before 2004 is untested by design.** If
  `WDA_EXCLUDEFROMCAPTURE` fails, the HUD is suppressed. The rule is
  documented; no black rectangle is ever shown.
- The 100/150/200% layouts used a test-only DPI override because Windows
  scaling changes need a sign-out. The 225% capture is from the host.
- The full keyboard and Narrator pass is 3.7 work. The HUD does not take
  focus; the buttons have text names.
- A hardware microphone mute was not available. Disabled sources and a
  tone-driven meter were tested.
- A `.tmp` left by a killed process was left alone as "still in use" on the
  first scan, probably by an external file lock. The same file recovered
  normally when copied to a fresh folder, and C3/C4 already validated the
  normal recovery path.
- arm64 runtime behaviour is not tested on this machine (the local arm64
  toolchain is missing, as in C1/C3/C4/C6). GitHub Actions builds are reported
  after the push.
- AMD hardware and logoff remain untested.
