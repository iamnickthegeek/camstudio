# Save-failure reporting: test results, 26 November 2026

Batch 3 of the audit plan: B3 and B5 together, plus one crash found while testing
the disk-full path. Released as version 3.2.2.

| Audit item | Change | Commit |
|---|---|---|
| B3 | Check the finalize result; rename only on success, otherwise keep the `.tmp` and show its path | `9b557cb` |
| B5 | Stop the recording when the file can no longer be written, and say so with the path | `fca75d9` |
| — | Fix a use-after-free of an audio sample when a write fails | `af04cc1` |
| — | Show the empty-recording and disk-space notices as dialogs | `735e74e` |

## What changed, in plain terms

- A recording is no longer renamed to `.mp4` unless the encoder actually finished
  it. If finishing fails, the unfinished file stays on disk under its `.tmp` name
  and a dialog gives the full path.
- A refused write (for example, a full disk) now stops the recording instead of
  being counted as a dropped frame. The dialog reports what was saved and where.
- A recording that never captured a single frame is deleted with a notice rather
  than left behind as an empty `.mp4` that will not play.
- The audio and microphone buffers are no longer freed while still referenced by
  their pool when a write is refused.
- The "Nothing was recorded" notice and the "Not enough free disk space" refusal at
  start now use dialog boxes. Tray balloons were not displayed on the test machine,
  so both outcomes were silent.

## Tests and results

**A. Normal recording.** 10 seconds, saved and played, no dialog. Pass.

**B. Stop within about half a second.** Pass.

- Stopped before the capture border appeared: no `.mp4` was left, only its
  diagnostic sidecar. The empty file was removed as designed.
- Stopped just after the border appeared: a 117 KB clip, saved normally.
- At that point the notice was still a tray notification, which the test machine did
  not display. It was changed to a dialog and retested below.

**C. Disk full.** Pass, after fixing the crash described below.

- Recorded 1080p to an exFAT USB stick with 34 MB free until it filled.
- The recording stopped by itself, a dialog with the path appeared, and CamStudio
  stayed running.
- Result: `D:\20261126_174805.mp4`, 36 MB, playable. Finishing the file succeeded,
  so the "keep the `.tmp`" branch was not exercised.
- After the dialog was dismissed, recording was possible again once space was
  freed (test D).

**D. Recovery.** 5 seconds after freeing space. `D:\20261126_175320.mp4`, 1.25 MB,
saved and played. Pass.

**Retest after the dialog change.** Pass.

- Starting a recording on the nearly full stick produced the "Not enough free disk
  space" dialog and nothing started.
- A half-second start/stop produced the "Nothing was recorded" dialog and no file
  was left.
- A 5-second recording then saved and played normally
  (`C:\Videos\Batch 3\20261126_180305.mp4`).

## The disk-full crash

The first disk-full run crashed the program instead of showing the dialog. Windows
Event Log: faulting module `resampledmo.dll`, exception `0xc0000005`. The stop trace
ended at `stop.audio_lock_acquired`, i.e. during the final audio drain.

Cause: when the sink writer refused a sample, the audio and microphone output paths
released the pool's only reference to that sample and then marked it available again.
The next submission handed freed memory to the resampler. The video path already
kept its reference on failure; the audio paths now do the same.

This was a pre-existing bug. It needed a genuine write failure to reach, which is
why the audit never saw it.

## Not exercised

- The case where the encoder also fails to finish the file, leaving a `.tmp`. On the
  test stick there was just enough slack for the file index, so finishing succeeded.
  The branch is implemented and reviewed but has not been reached by hand; a drive
  with zero free space, or a folder removed mid-recording, should reach it.

## Notes for later batches

- Transient notices still use tray balloons: a microphone failure that falls back to
  system audio, and audio capture being unavailable. These do not stop a recording.
- The disk guard was temporarily disabled for test C and restored afterwards.
- Diagnostics are still compiled in, so each recording leaves a `*.diag.txt`
  sidecar, including recordings that are then removed. This goes with B12.

## Re-running the tests

1. `build.cmd x64`, start the new `camstudio-x64.exe`.
2. B: start and stop within half a second. No `.mp4` should remain.
3. C: use a removable drive with little free space and the disk guard off. Expect an
   automatic stop, a dialog with the path, and the program still running.
4. D: free space, record 5 seconds, expect a normal save.
