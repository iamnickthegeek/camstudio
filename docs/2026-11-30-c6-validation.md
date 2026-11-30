# C6 disk guard and low-space warnings - validation

**Status:** passed on the reference machine, 30 November 2026
**Branch:** `feat/3.4-c6-disk-guard`, stacked on `feat/3.4-c3-c4`
**Build:** `build.cmd x64` with CamStudio closed, `/W3 /WX`, no warnings.
**Version:** unchanged at 3.3.0 (no release was cut)
**Binary SHA-256:** `03C028FE80F35BC15E61B7B07BDC97F1CE50D1413DEF4CCCF1EDED092DCA7745`
(154,112 bytes), also in
`C:\DEV\B6TEST\evidence\roadmap-c6-disk-guard-2026-11-30\build\binary-sha256.txt`.
GitHub Actions x64 and arm64 builds pass for the code commit (run
46429825926, before the final title-restore polish; a fresh run is recorded
after the final push).

This is the validation record for C6. Raw evidence, including the test-only
hook source, traces, screenshots, recordings, ffprobe output and `certutil`
output, is on the test machine at:

```
C:\DEV\B6TEST\evidence\roadmap-c6-disk-guard-2026-11-30\
```

The scratch volume was the 7.5 GB USB drive `D:`. It held 7.37 GB of disposable
filler at the start of the session; the filler was removed with the owner's
permission. No system drive was filled. Test-only hooks are not in the
repository; their source is in `evidence\hooks\disk-hook-source.txt`.

## How it behaves

### Thresholds

| Value | Formula | Default |
|---|---|---|
| Guard | `MinFreeSpaceMB` | 512 MB |
| Warning | guard + `max(512 MB, guard / 2)` | 1024 MB |
| Clear | warning + 64 MB hysteresis | 1088 MB |

The warning line is a documented margin above the guard. 512 MB covers the
finalize/rename headroom plus several 2-second checks; for a large configured
guard, half the guard keeps the warning proportional. The 64 MB hysteresis stops
the title and warning flapping when free space moves around the line.

The guard is active only when `EnableDiskGuard=1` **and** `MinFreeSpaceMB > 0`.
With `EnableDiskGuard=0` or `MinFreeSpaceMB=0` there is no start refusal, no
warning and no guard stop; the existing encoder write-failure path still handles
a truly full disk.

### Start

The check runs on the actual output folder, not the system drive and not the
configured folder when a CLI `--output` points elsewhere. Each of these refuses
to start:

- free space below the guard: shows the folder, free space, required guard and
  "free some space or choose another output folder";
- `GetDiskFreeSpaceExW` fails: shows the folder and the Windows error and asks
  the user to check the folder or choose another one.

Interactive gets the existing message box. A CLI one-shot gets the same text on
stderr, no modal, and exits **2**.

### During recording

A 2-second timer (`CAMSTUDIO_DISK_GUARD_TIMER`) queries the recording's output
folder. There is no per-frame disk call. The timer starts with the recording and
is killed on every stop path.

- One warning per crossing: a tray balloon (`NIIF_WARNING`), the tray title and
  tooltip `Recording - low disk space` (or `Recording (PAUSED) - low disk
  space`), and a clear stderr line for CLI.
- When free space recovers above warning + 64 MB, the title is restored to
  `Recording` / `Recording (PAUSED)`.
- At the guard, the warning is shown once more and the recording stops through
  the normal `StopRecording()` path. The file is finalized, renamed, hashed and
  given a manifest; the C3 summary still appears. The guard itself is the
  finalize headroom.
- A CLI guard stop exits **3**, the existing "ended with a problem" code. The
  manifest `result` stays `ok` because the file finalized normally; schema 1 has
  no stop-reason field and was not changed. The stderr warning and exit code are
  the machine-readable signals.
- A failed query is reported once. If the folder still exists, recording
  continues (the encoder write path is still authoritative). If the folder has
  disappeared, recording stops cleanly.

## Test table

| Test | Result |
|---|---|
| `build.cmd x64`, CamStudio closed, no warnings | pass |
| Start refusal, interactive, guard above free space | pass; folder, free space, required guard and action shown |
| Start refusal, CLI, guard above free space | pass; clear stderr, exit 2, no file, no modal |
| Start refusal when the free-space query fails | pass (test hook); exit 2, error 5 shown, no file |
| Real-volume low-space warning before the guard | pass; tooltip `Recording - low disk space` at 7630 MB free, guard 7500 MB |
| Default thresholds 512 MB / 1024 MB | pass (test hook); warning at 900 MB, traced `warn_bytes=1073741824`, `guard_bytes=536870912` |
| Warning clears and the title returns | pass; 1500 MB after a warning, tooltip back to `Recording` |
| Query failure while the folder exists | pass (test hook); one stderr warning, recording continued, exit 0 |
| Guard stop, interactive | pass; summary appeared, MP4 decoded, manifest hash matched `certutil` |
| Guard stop, CLI | pass; exit 3, clear stderr, MP4 decoded, hash matched |
| Finalize headroom at the default 512 MB guard | pass; stopped at 504 MB real free, file finalized and decoded |
| True disk-full with the guard off | pass; `encoder.write_failed`, `.tmp` kept and decoded, error dialog, no hang |
| Recovery scan and `.tmp` handling | pass; renamed to `.mp4`, `recovered` manifest, dialog, hash matched |
| Normal recording and stop | pass; summary and manifest, hash matched |
| CLI exit codes 0 / 1 / 2 / 3 | pass; 0 normal, 1 bad args, 2 refusal, 3 guard stop |
| 10 s 1080p60, C6 vs C3/C4 baseline | pass; 245 vs 229 frames, 0 dropped frames both (WGC-limited on the 4K display) |
| Final rebuilt binary smoke | pass; normal exit 0 and guard stop exit 3, MP4 decoded, hash matched |
| No new network calls | pass; 0 TCP/UDP endpoints over a 10 s recording |
| Guard disabled with `MinFreeSpaceMB=0` | pass; exit 0, no disk trace lines |
| GitHub Actions x64 + arm64 | pass, run 46429825926 |

## Evidence highlights

### Start refusal

![Start refusal](images/c6-preflight-refusal.png)

CLI output (from the same run):

```
CamStudio: warning: Not enough free disk space to start recording.

Folder: D:\c6\out
Free space: 7.5 GB (7636 MB)
Required: 195.3 GB (200000 MB) (disk guard)

Free some space on this drive, or choose another output folder in Settings.
```

Exit code 2, no output file, no modal.

### Warning before the guard

![Low disk space tooltip](images/c6-warning-tooltip.png)

The tooltip carries the persistent state; the balloon is posted at the same
time. After free space recovered, the title returned to normal:

![Warning cleared](images/c6-warning-cleared.png)

**Known gap:** on this machine Windows did not render the tray balloon itself.
The code posts it with `NIIF_WARNING`; the tooltip and title change were captured
and are the visible warning evidence. This looks like a system notification
setting rather than an app failure, but it was not proven either way.

### Guard stop

![Guard stop summary](images/c6-guard-stop-summary.png)

Real-volume guard stop at a 7625 MB guard: the MP4 was 8,239,785 bytes,
56.7 s, H.264 1920x1080 30 fps, decoded clean, and its manifest SHA-256
`93b6177e...aced` matched `certutil`.

The default 512 MB headroom test stopped at 504 MB real free. The 251,987-byte
MP4 finalized, decoded clean and its manifest hash
`cbc1bce8...ca11` matched `certutil`.

The final rebuilt binary was smoke-tested again: a normal 3-second run exited 0,
and a guard stop at 7630 MB exited 3 with a 411,767-byte MP4, a clean decode
and manifest hash `d7ceeb97...980e` matching `certutil`.

### True disk-full, guard off

![Disk-full error](images/c6-disk-full-error.png)

The 7.5 GB volume was filled to 0.2 MB free during a recording. The app logged
`encoder.write_failed`, stopped, kept
`D:\c6\out\20261130_125154.tmp.mp4` (9,132,318 bytes), and explained that it
plays up to the point where it stopped. ffprobe decoded 27.7 s of H.264/AAC
from the `.tmp`; the process did not hang. The file was recovered as a normal
`.mp4` by the startup scan in the separate recovery test.

### Normal stop after the change

![Normal summary](images/c6-normal-summary.png)

A normal 8-second recording still produces the C3 summary. Its MP4 decoded
clean and its manifest hash matched `certutil`.

## Performance

A 10-second 1080p60 run on the final build produced 245 frames with 0 dropped
frames. The C3/C4 build under the same conditions produced 229 frames with 0
dropped frames. The desktop is 3840x2160@60 and WGC delivered about 23-25
frames/s to the 1080p encode in both runs, which is the known 4K-delivery limit
from `docs/2026-11-27-n5-4k-delivery.md`, not a C6 regression. The disk timer
does one `GetDiskFreeSpaceExW` call every two seconds outside the frame path.

## Known gaps

- The tray balloon was not rendered by this Windows installation. The tooltip
  and title change were captured; the balloon call is in place. Windows 11
  notification settings for classic tray icons should be checked on the next
  machine.
- Pause combined with low space was not exercised. The title has the paused
  form and the timer keeps checking while paused.
- A folder removed mid-recording was not exercised, because renaming a folder
  that contains the open `.tmp` does not simulate a clean disappearance. The
  query-failure branch with the folder still present was tested.
- A network-share output folder can block the free-space query on the UI
  thread. It was not tested; the query is one call every two seconds and is not
  in the frame path. An unreachable share should be given a worker thread in a
  later pass if it becomes a reported problem.
- CLI true disk-full with the guard disabled was not run; the interactive path
  was used. The existing CLI write-failure dialog gap from 3.2.4 is unchanged,
  and the guard path avoids it.
- arm64 runtime behaviour was not tested on this machine (the local arm64
  toolchain is missing, as in C3/C4). GitHub Actions builds are reported after
  the push.
- AMD hardware and logoff remain untested.
- A guard stop is a normal save in the manifest (`result: ok`). Schema 1 has no
  stop-reason field; CLI exit 3 is the signal for scripts. Adding a reason
  belongs in a later schema version.

## Reproduction notes

- Set `EnableDiskGuard=1`, `MinFreeSpaceMB=512`, `WriteDiagnostics=1` and point
  `OutputFolder` at the scratch volume.
- The low-space and guard tests can use a guard just above the current free
  space on a scratch volume, or the test-only hook described in
  `evidence\hooks\disk-hook-source.txt` to inject a free-space value or a
  `GetDiskFreeSpaceExW` failure.
- The true disk-full test needs a disposable volume. Fill it with
  `fsutil file createnew` until only a few MB remain, then record with
  `EnableDiskGuard=0`. Never do this on the system drive.
- Evidence subfolders: `build`, `preflight`, `warning`, `guard-stop`,
  `disk-full`, `cli`, `regression`, `hooks`, `scratch-setup`.
