# C7 tray health tooltip - validation

**Status:** passed on the reference machine, 5 December 2026
**Branch:** `feat/3.4-c7-tray-health`, stacked on `feat/3.4-c5-crash-bundle`
**Build:** `build.cmd x64` with CamStudio closed, `/W3 /WX`, no warnings
**Version:** unchanged at 3.3.0 (no release was cut)
**Build label:** `v3.3.0-23-g956a9ba`
**Binary SHA-256:**
`40C526F35FED58E9B75BBBD6C6ECC65B0AA77A483870C797683A3E75A347AA54`
(222,720 bytes), also in `build\binary-sha256.txt` in the evidence folder.
GitHub Actions x64 and arm64 builds pass for this branch (run 47506456350,
head `3e9f340`).

The raw evidence, including the exact tooltip log, test-only hook source, build
logs, recordings, manifests, `certutil` output and network samples, is on the
test machine at:

```
C:\DEV\B6TEST\evidence\roadmap-c7-tray-health-2026-12-05\
```

The screenshots in this document are copies under `docs/images/`. Test-only
hooks are not committed; their source and the exact diff are in
`evidence\hooks\test-hook-source.txt` and `evidence\hooks\c7-hook.diff`.

## What it does

One function, `Tray__TooltipText`, builds every tray tooltip. `UpdateTrayTitle`
is still the only call that sends `NIM_MODIFY` with `NIF_TIP`, so there is one
text source, not a set of scattered strings.

| State | Tooltip | When |
|---|---|---|
| Idle | `CamStudio - Ready` | no recording and no problem |
| Recording | `Recording 00:12:34` | recording, not paused |
| Paused | `Paused 00:12:34` | recording paused, clock frozen |
| Low space | `Recording 00:12:34 - low disk space` | C6 warning threshold crossed |
| Low space, paused | `Paused 00:12:34 - low disk space` | paused while the warning is active |
| Problem | `Problem - <short reason>` | one of the triggers below |

`szTip` is 128 wide characters. Every string is built with `_TRUNCATE`, and
the longest current reason is short (`recording did not start`, 24 characters).
The idle state includes the app name, as the design guidance allows; the
required word `Ready` is present.

### Clock

The tray and the HUD use the same active recording timeline:

- `Recording__ActiveMilliseconds()` is the old C2 `Hud__ActiveMilliseconds`
  logic moved to one shared function: QPC, `AdjustRecordingTime`, minus
  `gRecordingPausedTime`, with `gRecordingPauseStartTime` frozen while paused.
- `Recording__FormatElapsedClock()` is the one formatter used by both
  `Hud__UpdateClock` and `Tray__TooltipText`.

There is no second clock and no capture or encode path work. The tray uses a
1-second timer (`CAMSTUDIO_TRAY_HEALTH_TIMER`, id 7) only while a recording is
running and not paused. It is killed on pause and on every stop path, restarted
on resume, and never runs at idle. CLI one-shots and headless runs return before
the timer, tooltip or problem state is touched.

The timer only calls the same `NIM_MODIFY`/`NIF_TIP` update; it does not post a
balloon.

## Problem states

The model uses only failures that already have a user-visible warning. No new
balloon was added.

| Trigger | Reason shown | Source |
|---|---|---|
| A capture start returns without a recording (no target, excluded/tool window, D3D/device failure, output folder/disk refusal, encoder not started) | `recording did not start` | `ExecuteCaptureHotkey`, `Preflight__StartPosted`, `CaptureRegion`, and the modal start refusals in `StartRecording` |
| A recording ends with a write failure, an encoder timeout or a failed finalize | `recording ended early` | the existing `NoteRecordingProblem` branches in `StopRecording` |
| The C4 manifest cannot be written | `manifest not written` | `Recording__WarnManifestFailure` |
| C6 guard stop at the free-space guard | `low disk space` | `StopRecordingForDiskGuard` |
| C6 guard stop because the output folder disappeared | `output folder unavailable` | the same function, folder-missing branch |
| Startup recovery of a `.tmp.mp4` | no tooltip problem | the existing recovery dialog and `RECOVERED-RECORDINGS.txt` remain the only signal |

- The first reason wins. A later, smaller failure cannot hide the guard stop or
  the write failure that actually ended the session.
- A problem survives a normal stop. It is cleared only by the next successful
  recording start or by an app restart. Opening the tray menu does not clear it.
- A start refusal is now set before the existing modal dialog is shown, so the
  tooltip is already `Problem - recording did not start` while the dialog is
  open.
- There is no timeout and no persistence in the INI.

## C6 interaction

C6's warning threshold, 2-second free-space timer, `NIIF_WARNING` balloon,
64 MB hysteresis and guard-stop path are unchanged. Only the tooltip text
changed:

| State | Before C7 | After C7 |
|---|---|---|
| Warning | `Recording - low disk space` | `Recording 00:12:34 - low disk space` |
| Warning, paused | `Recording (PAUSED) - low disk space` | `Paused 00:12:34 - low disk space` |
| Warning cleared | `Recording` / `Recording (PAUSED)` | `Recording 00:12:34` / `Paused 00:12:34` |
| Guard stop | `Recording - low disk space` | `Problem - low disk space` |

The words `low disk space` are kept. The guard stop still posts the existing
warning and still stops through the normal `StopRecording()` path, so the file
is finalized, hashed, given a manifest and shown in the C3 summary. No extra
balloon is posted for the problem state.

## No notification spam

- No new `ShowNotification` call. C7 only sends `NIM_MODIFY` with `NIF_TIP`.
- No second tray icon.
- No balloon for Ready, Recording or Paused.
- C3, C4 and C6 warnings and balloons are untouched.
- The tray menu and its actions are unchanged.

## Test table

| Test | Result |
|---|---|
| `build.cmd x64`, CamStudio closed, no warnings | pass |
| Idle tooltip | pass; hook log `add_icon ... text=CamStudio - Ready` |
| Tooltip rendered on hover | pass; `CamStudio - Ready` shown for the live icon in the hidden-icons overflow (`docs/images/c7-tray-tooltip-ready.png`). The visible camera icon was a stale dead icon |
| Start | pass; `Recording 00:00:00`, then 00:00:01, 00:00:02 each second |
| Pause | pass; `Paused 00:00:07`, clock frozen for 8.8 s, no timer refreshes |
| Resume | pass; continued at `Recording 00:00:07` |
| Stop | pass; timer stopped, tooltip `CamStudio - Ready`, C3 summary and C4 manifest written |
| Low-space warning | pass; `Recording 00:00:02 - low disk space` at the C6 warning threshold |
| Low-space clear | pass; `Recording 00:00:08` after free space recovered |
| Guard stop | pass; `Problem - low disk space`; summary, playable MP4 and manifest hash matched `certutil` |
| Paused while low on space | pass; `Paused 00:00:02 - low disk space`, frozen for the pause |
| Start failure (unwritable output folder) | pass; `Problem - recording did not start` while the existing dialog was open; next successful start cleared it |
| Manifest write failure | pass; `Problem - manifest not written`; the 520,865-byte MP4 saved |
| Forced write failure (test hook) | pass; `Problem - recording ended early`; manifest `result: stopped_early`; SHA-256 matched `certutil` |
| Recovery of a `.tmp.mp4` | pass; renamed, `recovered` manifest, dialog and `RECOVERED-RECORDINGS.txt`; tooltip stayed Ready and no problem was added |
| CLI exit 0 | pass; file and manifest written, no tray/tooltip log |
| CLI bad arguments exit 1 | pass; no tray/tooltip log |
| CLI start refusal exit 2 | pass; no tray/tooltip log |
| CLI guard stop exit 3 | pass on the hook build; file finalized, no tray/tooltip log |
| No tray timer in CLI/headless | pass; hook log mtime and length unchanged across a CLI run |
| No new network calls | pass; 0 TCP and 0 UDP endpoints over 20 samples |
| C1 pre-flight panel | pass; panel opened, tooltip stayed Ready, no timer started |
| C2 HUD | pass; both HUD windows present during the recording |
| C3 summary after a normal stop | pass |
| C4 manifest and SHA-256 | pass; hash matched `certutil` |
| C5 diagnostic report action | not rerun; menu and action are unchanged |
| C6 warning, clear and guard stop | pass; see above |
| 100/150/200% DPI | not applicable; the tooltip is OS-drawn text and C7 adds no window |
| High contrast | not applicable; no new colours or window |
| GitHub Actions x64 + arm64 | pass, run 47506456350 |

## Evidence highlights

Idle and recording state, read from the test-hook log:

```
2026-12-05 09:30:26.129 event=add_icon rec=0 paused=0 problem=- text=CamStudio - Ready
2026-12-05 09:30:57.995 event=refresh rec=1 paused=0 problem=- text=Recording 00:00:00
2026-12-05 09:30:58.992 event=refresh rec=1 paused=0 problem=- text=Recording 00:00:01
2026-12-05 09:31:05.269 event=timer_stop rec=1 paused=1 problem=- text=
2026-12-05 09:31:05.281 event=refresh rec=1 paused=1 problem=- text=Paused 00:00:07
2026-12-05 09:31:14.125 event=refresh rec=1 paused=0 problem=- text=Recording 00:00:07
2026-12-05 09:31:32.500 event=timer_stop rec=1 paused=0 problem=- text=
2026-12-05 09:31:32.925 event=refresh rec=0 paused=0 problem=- text=CamStudio - Ready
```

Low-space warning, clear and guard stop:

```
09:31:56.674 event=refresh rec=1 paused=0 problem=- text=Recording 00:00:02 - low disk space
09:32:02.684 event=refresh rec=1 paused=0 problem=- text=Recording 00:00:08
09:32:10.699 event=set_problem rec=1 paused=0 problem=low disk space text=low disk space
09:32:10.700 event=refresh rec=1 paused=0 problem=low disk space text=Problem - low disk space
09:32:11.010 event=refresh rec=0 paused=0 problem=low disk space text=Problem - low disk space
```

Paused low space:

```
09:32:40.759 event=timer_stop rec=1 paused=1 problem=- text=
09:32:40.778 event=refresh rec=1 paused=1 problem=- text=Paused 00:00:02 - low disk space
09:32:49.561 event=timer_start rec=1 paused=0 problem=- text=
09:32:49.569 event=refresh rec=1 paused=0 problem=- text=Recording 00:00:02 - low disk space
```

The tray icon in the recording state:

![Tray icon while recording](images/c7-tray-recording.png)

Guard stop: the existing warning and stop are unchanged, the file still
finalizes and the summary still appears.

![Guard stop summary](images/c7-guard-stop-summary.png)

A normal stop after the change:

![Normal summary](images/c7-normal-summary.png)

### Tooltip rendering

The first hover tests targeted a stale camera icon left on the taskbar by
force-killed test instances, so no tooltip appeared. The live icon was in the
hidden-icons overflow. Opening the overflow and hovering the live icon showed
`CamStudio - Ready`:

![Tray tooltip in the hidden-icons overflow](images/c7-tray-tooltip-ready.png)

The OS does render tray tooltips: the built-in volume icon and a plain .NET
`NotifyIcon` test both showed theirs. The stale icon has no owning process and
therefore no tooltip until Explorer is restarted. The exact tooltip strings were
also read with the test-only hook, which logs what `Tray__TooltipText` passed to
`Shell_NotifyIconW` at every state change and timer tick. The production binary
rebuilt without the hook is the one whose SHA-256 is above.

## Known gaps

- **The test machine accumulated stale notification-area icons.** Force-killed
  validation runs cannot call `NIM_DELETE`, so dead camera icons remained on the
  taskbar and had no tooltip. This is an environment artifact, not a C7 defect:
  the live icon's tooltip rendered once the live icon was hovered, and a normal
  Exit/Explorer restart clears the dead entries.
- **`Starting...` was not added.** The existing capture path has no tray state
  before the encoder runs (the HUD has its own `STARTING` badge), so the
  roadmap's conditional item was left at the current behaviour. Idle stays
  Ready until the recording actually starts.
- **The write-failure trigger was forced with a test-only marker** that sets the
  existing `gRecordingWriteFailed` flag and posts the normal stop. A true
  disk-full run remains the C6 evidence, not a second fill of a real volume.
- **Exit 3 was tested on the hook build.** C6 validated the same CLI guard-stop
  path on the production source; C7 does not change the exit-code code.
- **C5 was not rerun.** Its tray action and menu entry are unchanged.
- **arm64 runtime behaviour is not tested on this machine.** The local arm64
  toolchain is missing, as in C1/C2/C3/C4/C5/C6. GitHub Actions builds are
  reported after the push.
- **AMD hardware, logoff and multi-monitor remain untested** on this machine.
- **DPI and high contrast are not new surfaces for C7.** The tooltip is drawn by
  the shell; C7 adds no window, font or colour.

## Decisions recorded

| Question | Decision |
|---|---|
| Idle text | `CamStudio - Ready`; the app name is kept and the required word is present |
| Problem reasons | `recording did not start`, `recording ended early`, `manifest not written`, `low disk space`, `output folder unavailable` |
| How long a problem lasts | until the next successful recording start or an app restart; no timeout |
| Low-space time | yes, the tooltip includes the elapsed time and keeps `low disk space` |
| Paused low-space wording | `Paused 00:12:34 - low disk space`, replacing `Recording (PAUSED)` |
| Recovery `.tmp` problem | no; the recovery dialog and list remain the signal |
| `Starting...` | not added; no existing tray state before the encoder |

## Reproduction notes

- Build with `build.cmd x64` and CamStudio closed.
- Start a recording with the configured monitor hotkey. In the test config the
  shortcuts were the existing Alt+Ctrl combinations.
- Pause with the configured pause hotkey; the timer log stops and the clock
  freezes. Resume and it continues from the same value.
- For low space, the test-only C6 disk hook takes a decimal byte count or
  `fail <error>` in `camstudio-diskspace-hook.txt` next to the exe. Validating
  the real threshold logic used 900 MB (warning), 2 GB (clear) and 400 MB
  (guard stop) against the default 512 MB guard.
- For a start refusal, deny write on the output folder with
  `icacls <folder> /deny <user>:(OI)(CI)W`, start, dismiss the existing dialog,
  then remove the deny and start again to confirm the problem clears.
- For a manifest failure, create a directory at `<recording>.mp4.json` while the
  `.tmp.mp4` is recording. The MP4 still saves and the tooltip changes after the
  normal stop.
- Evidence subfolders: `build`, `tooltip`, `pause`, `disk`, `problem`, `cli`,
  `network`, `regression`, `hooks`.

