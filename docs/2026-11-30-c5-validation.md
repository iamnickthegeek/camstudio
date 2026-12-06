# C5 local diagnostic report - validation

**Status:** passed on the reference machine, 30 November 2026
**Branch:** `feat/3.4-c5-crash-bundle`, stacked on `feat/3.4-c2-hud`
**Build:** `build.cmd x64` with CamStudio closed, `/W3 /WX`, no warnings
**Version:** unchanged at 3.3.0 (no release was cut)
**Build label:** `v3.3.0-18-g2c80b68`
**Binary SHA-256:** `CAB3A3A9975E6FB6FD55B840C2420B47080F8612C220415CC07AA1F53B1712F6`
(221,696 bytes; also in `build\binary-sha256.txt` in the evidence folder)
GitHub Actions x64 and arm64 builds pass for this branch (run 46538046639,
head `269d729`; an earlier run 46537843624 on `42b814e` also passed).

The raw evidence, including the report folders, file listings, scans, the UI
automation scripts, the test-only hook source, logs and screenshots, is on the
test machine at:

```
C:\DEV\B6TEST\evidence\roadmap-c5-crash-bundle-2026-11-30\
```

The screenshots in this document are resized copies under `docs/images/`.
Test-only hooks are not committed; their source is in
`evidence\hooks\test-hook-source.txt`. Recordings and the built exe are not
committed.

## Entry and UI

- Tray menu: **Create diagnostic report...**, next to **Settings**.
- The item is disabled while recording, including while paused. It is manual
  only: there is no automatic report, no prompt after an unclean shutdown and no
  crash hook.
- The standard Windows folder picker (`IFileDialog` with `FOS_PICKFOLDERS`,
  `FOS_FORCEFILESYSTEM`, `FOS_PATHMUSTEXIST`) chooses the *parent* folder.
- The picker has one checkbox, **Include full folder paths and user name**.
  It is off by default. The folder picker remembers its own last location; the
  report adds no INI key.
- A report subfolder is created as `CamStudio-report-YYYYMMDD-HHMMSS`. An
  existing name gets `-2`, `-3`, and so on. Nothing is overwritten.
- On completion a small window shows the path, the final size, the redaction
  choice and the fact that nothing was uploaded. **Open folder** uses the
  existing `ShowFileInFolder` shell helper; **Close** dismisses the window.
- If creation fails, the app shows the parent folder and the Windows error,
  removes the temporary folder and keeps running.
- CLI one-shots and headless runs never see the action, the picker or the
  completion window.

## What the bundle contains

```
CamStudio-report-YYYYMMDD-HHMMSS\
  README.txt
  report.txt
  settings.txt
  system.txt
  diagnostics\                 (only when WriteDiagnostics=1)
    camstudio-runtrace.txt
    <recording>.mp4.stoptrace.txt
    <recording>.mp4.diag.txt
```

- `README.txt` explains what the report is, what is included, what is
  deliberately excluded and that nothing was uploaded.
- `report.txt` is the plain-language summary: app version and git label,
  local/UTC creation time, real Windows build (RtlGetVersion), display and DPI,
  GPU adapter and driver, encoder and audio settings, capture defaults, disk
  guard and free space, diagnostics state, the redaction choice and the final
  report size.
- `settings.txt` is a selected, sanitized summary of `gConfig`, not a copy of
  the INI. `OutputFolder`, the settings file and `MicrophoneDeviceId` are
  `[redacted]` unless paths were opted in.
- `system.txt` has Windows build, architecture, display, system DPI, every DXGI
  adapter with vendor/device/subsystem ids, driver version, memory and the
  selected GPU encoder preference. Computer and user names are `[redacted]`
  unless paths were opted in.
- `diagnostics\` holds only the tail of the run trace and the newest
  `*.mp4.stoptrace.txt` / `*.mp4.diag.txt` sidecars from the actual output
  folder. Each file is capped at 2 MB and the group at 6 MB. A truncated file
  starts with `[truncated: showing the last ...]`.
- Diagnostics are never turned on by the report. With `WriteDiagnostics=0`
  there is no `diagnostics\` folder and `report.txt` says the logs were off.

### Excluded content

No `.mp4`, `.tmp.mp4`, `.wav`, `.json` manifest, screenshot or
`RECOVERED-RECORDINGS.txt` is copied. The builder scans the finished temporary
folder for those types and extensions before renaming it into place; a match
fails the report and removes the temporary folder.

## Redaction

With **Include full folder paths** off, the builder redacts:

- the output folder and the settings file path;
- the user profile path (so `C:\Users\<name>\...` in a diagnostic log becomes
  `[redacted]\...`);
- the program folder, the computer name and the microphone device id;
- in `system.txt`, the computer name, user name, settings file and program.

It redacts the actual diagnostic bytes, not just the report text. With the box
on, those values are written as-is and `report.txt`, `README.txt` and the
completion window say so.

## File safety

- The report is built in a temporary sibling folder and renamed into place with
  `MoveFileExW`. A failure removes the temporary tree; no half report is left.
- An existing report folder is never reused or overwritten.
- Recordings, manifests, the INI and existing logs are read-only inputs. The
  report never deletes or modifies them.
- The diagnostics tails are opened with sharing flags, so a live trace does not
  block the report.
- The whole report is local. No network call is made.

## Test table

| Test | Result |
|---|---|
| `build.cmd x64`, CamStudio closed, `/W3 /WX` | pass; no warnings |
| Report after a real 5 s monitor recording with `WriteDiagnostics=1` | pass; 6 diagnostic files, 2.0 MB, one truncated |
| Real recording sidecars included | pass; `20261130_230811.mp4.stoptrace.txt` and `.diag.txt` are in the report |
| No recording content | pass; only `.txt` files, 0 forbidden extensions or `RECOVERED-RECORDINGS.txt` |
| Tail marker on a 4.14 MB log | pass; the 2.10 MB copy starts `[truncated: showing the last 2097050 of 4140005 bytes]` |
| Total size under 10 MB | pass; 2,106,296 and 2,106,364 bytes in the two UI reports; 4,825 bytes with diagnostics off |
| `WriteDiagnostics=0` | pass; `Diagnostics: off; no diagnostic logs were included`, 4 files, no `diagnostics\` folder |
| Paths off | pass; output folder, settings file and identity redacted; 0 sensitive path matches in all text files |
| Paths on (checkbox in the picker) | pass; `included as written`; output folder, user name and computer name present as chosen |
| Redacted diagnostic bytes | pass; `C:\Users\<name>` became `[redacted]` in the copied stoptrace/diag files |
| Folder picker cancel | pass; picker closed, no report folder created |
| Unwritable parent | pass; builder exit 1, temp removed, parent empty; the UI path shows the folder and Windows error and keeps the app running |
| Menu item idle | pass; menu state `0x0` (enabled) |
| Menu item while recording | pass; menu state `0x2` (disabled) for Create report, Pre-flight and Settings |
| Recording not disturbed by the check | pass; 2.98 s MP4, manifest `ok`, SHA-256 matched `certutil` |
| Completion window | pass; path, size, redaction choice and no-upload text shown; Open folder and Close work |
| Open folder | pass; Explorer opened the containing `ui-create` folder |
| CLI one-shot exit 0 | pass; file and manifest written, no report UI or folder |
| CLI bad argument exit 1 | pass; no report UI or folder |
| CLI start refusal exit 2 | pass; no report UI or folder |
| CLI guard stop exit 3 | not rerun in C5; C6 covers the same CLI path and C5 does not change it |
| GitHub Actions x64 + arm64 | pass; run 46538046639 on `269d729`, earlier run 46537843624 on `42b814e` |
| No network calls | pass; 0 TCP and 0 UDP endpoints during a report build |
| DPI 225% (host) | pass; completion window 1498x536 at 1171,778, centred, no clipped text |
| DPI 100% (DPI-unaware compatibility run) | pass; completion window 1485x509, no clipped text |
| Keyboard | pass; menu reached and used by keyboard; picker Cancel and completion-window Close return; visible focus on the default Open folder button. Esc in the picker was not separately exercised; it is the standard Windows dialog |
| C3 summary after a normal stop | pass; summary appeared, manifest and file intact |
| C4 manifest after a normal stop | pass; `result: ok`, SHA-256 matched `certutil` |
| C2 HUD during the test recording | pass; recording ran normally with the HUD setting on |
| C6 guard and C1 panel | not changed by C5; quick pass showed the normal recording path unaffected |

### Size measurements

| Case | Files | Bytes |
|---|---:|---:|
| Paths off, diagnostics on, one 4.14 MB log truncated | 10 | 2,106,296 |
| Paths on, diagnostics on, same logs | 10 | 2,106,364 |
| Paths off, diagnostics on, same logs, completion-window run | 10 | 2,107,676 |
| Diagnostics off | 4 | 4,825 |
| Network-run report (diagnostics on) | 10 | 2,107,216 |

The largest case is capped by design at about 6 MB of diagnostics plus a few KB
of text, well under the 10 MB target. Text files are UTF-8 with a BOM.

## Screenshots

| Image | What it shows |
|---|---|
| `docs/images/c5-picker-paths-off.png` | folder picker at the host's 225%, checkbox off |
| `docs/images/c5-picker-paths-on.png` | the include-paths checkbox checked |
| `docs/images/c5-done-225.png` | completion window at 225%, path, size and both actions |
| `docs/images/c5-done-100.png` | 100% layout from the DPI-unaware compatibility run |

## Known gaps

- **200% scaling was not run directly.** Windows scaling changes need a
  sign-out. The completion window was measured and captured at the host's 225%
  (above the 200% target) and at 100% through a DPI-unaware compatibility run.
  The folder picker is a standard Windows dialog and follows the system DPI.
- **Open folder opens the containing folder, not a window titled after the
  report.** `SHOpenFolderAndSelectItems` selected the report folder; Explorer's
  window title was the parent (`ui-create`). This matches the C3 helper.
- **The UI was driven with three test-only hooks** (deterministic picker start
  folder, builder without the picker, completion window without the picker).
  Their source is in the evidence folder and they are not in the committed
  binary. The production code path is the same; the final binary was rebuilt
  without them and the CLI tests were rerun.
- **The production fallback start folder was not exercised end to end.** The
  picker suggests `Documents\CamStudio reports` when it exists and otherwise
  falls back to Documents. On this machine Documents is a OneDrive reparse
  point that refused a new subfolder, so the automated run used a test-only
  start folder. The picker still accepts any writable folder, and the
  unwritable-folder failure path was tested separately.
- **Exit 3 was not rerun.** C6 validated the guard-stop exit 3 on this CLI path
  and C5 did not change it.
- **arm64 runtime behaviour is not tested on this machine.** The local arm64
  toolchain is missing, as in C1/C2/C3/C4/C6. GitHub Actions builds are
  reported after the push.
- **AMD hardware, logoff and multi-monitor remain untested** on this machine.
- **No automatic crash capture.** This slice is the manual report only. A
  minidump/WER handler, automatic unclean-shutdown prompt and zip packaging are
  separate work.
- The tray balloon rendering gap from C6 is unchanged and unrelated.

## Reproduction notes

- Set `WriteDiagnostics=1`, make a short recording that writes a `.stoptrace.txt`
  and `.diag.txt`, then use the tray action and choose a parent folder.
- For a large-log truncation test, put a >2 MB `.mp4.stoptrace.txt` in the
  output folder before creating the report.
- For the unwritable case, deny write permission on the chosen parent with
  `icacls <folder> /deny <user>:(OI)(CI)W` and restore it afterwards.
- Evidence subfolders: `reports`, `screenshots`, `hooks`, `build`, plus
  `inventory-and-scans.txt`, `cli-tests.txt`, `network-test.txt` and the logs.
