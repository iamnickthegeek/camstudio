# Crash-path fixes: test results, 26 November 2026

Four defects from `C:\DEV\AUDITS\camstudio-3.2.0-audit.md` were fixed, one commit
each, with no other code changes. Tested on the release build and merged into `main`
the same day. `main` was at `1c5d938` (`v3.2.0`) before the merge.

| Audit item | Defect | Commit |
|---|---|---|
| B1 | Divide-by-zero at capture start when the compositor timing query fails | `34437fb` |
| B11 | Divide-by-zero in the statistics used by "Limit Size" before the first frame | `57d7da4` |
| B16 | Zero-sized capture area reaching the encoder, then a null-texture copy | `d76a8ae` |
| B2 | Stop-time race between the video maintenance tick and `Encoder_Stop` | `e829b6c` |

## How it was built and tested

- `build.cmd x64` (release). Clean at `/W3 /WX`.
- The tested binary was kept as `camstudio-x64-not-scratch.exe`.
- Capture diagnostics are still enabled in release builds (B12, not fixed here), so
  every test left `camstudio-runtrace.txt` beside the executable and a
  `*.diag.txt` next to each recording. Those files are the evidence quoted below.
- 57 recordings were made across Parts A–F of the test sheet plus three repeats.
  56 finished with a normal save; the one exception is described under "Stop stall".

## Results by defect

**B11 — size limit.** Three recordings with Limit Size at 5 MB. Two stopped by
themselves at 5.39 MB and 5.62 MB; the small overshoot is expected because the size
is checked between frames. The first attempt recorded 6.2 MB because the new value
had not been applied with OK — normal dialog behaviour, not a defect. No crash on
the first frame, which was the old failure.

**B16 — empty capture area.** Monitor, window and region captures all started and
stopped normally. Minimising the captured window during recording produced black
video and no crash, which is what Windows' capture API does. The failing case itself
(Windows cannot report the window's bounds) cannot be produced by hand; the guard is
insurance and needs a deliberately broken build to exercise.

**B1 — compositor timing.** A 30-second recording started normally and stayed in
sync to about 99.9%. The fallback path (60/1) only runs when the timing query fails,
which cannot be forced from outside the program; it needs a test build that returns
failure on purpose.

**B2 — stop-time race.** Stops were exercised from every angle:

- 13 starts followed by a stop within about a second (monitor, window, region);
- 5 ten-second recordings stopped four different ways;
- 4 pause/resume scenarios, including stopping while still paused;
- 4 recordings under load (fullscreen playback, program switching, large file copy);
- 5 tray-icon exits while recording, which stop and close the program;
- 15 starts and stops back to back without waiting;
- 3 repeats of the heavy-load case.

No crash, no frozen window, and no lost recording except the stall below. In 56 of
57 sessions the log shows the stop found no video work still running, which is the
state the fix is meant to guarantee.

## Stop stall, 26 Nov 14:26 (one occurrence, not reproduced)

One recording froze at stop and had to be closed with Task Manager. The unfinished
file is `C:\Videos\20261126_142607.tmp.mp4` (5,208,193 bytes) and has been kept.

The log ends at:

```
stop.video_encoder_wait_begin
stop.video_encoder_wait_counts total=2 frame=1 update=1
```

That is: stop had quiesced capture and was waiting for two video jobs, one frame and
one maintenance tick, that never finished. No diagnostics were written and the file
was never renamed, so the stall was inside the encoder call itself, not in the save
or rename steps.

Why this is not the B2 race: the two jobs had already been recorded as running before
stop looked, which is exactly what the old code could miss. The old build would have
waited in the same place, or freed memory underneath the job. The same signature
appears once in an earlier session in `camstudio-runtrace.txt`, so the condition is
intermittent and predates this work.

It did not recur in three repeats using Alt-Tab focus changes. The original run
minimised and maximised windows, which changes what the display is doing more
abruptly; that is the first thing to try if it ever needs reproducing.

**Belongs with:** B10/B4 (stop handling and crash recovery). The likely fix is a time
limit on the stop wait, then save what exists and tell the user where it is. A
5 MB file with no index is not currently recoverable (B3/B4).

## Other observations from testing, not fixed in this batch

- **Empty files look saved.** Recordings stopped within about a second often contain
  no frame yet and finish as a 0-byte `.mp4` that is still renamed as if complete.
  This is the batch 3 problem (B3 + B5).
- **Countdown overlay sometimes invisible.** The 3-second start delay still ran; only
  the on-screen countdown was missing, most likely hidden behind a fullscreen window.
  Cosmetic.
- **Clicking with microphone plus system audio.** Matches B8 (gain switches by 6 dB
  when one audio source briefly has no data). Disappears with a single source.
- **Crash while recording the screen with the Microsoft Video app playing an MP3.**
  Seen once, not reproduced. Useful details for next time: crash at start or at stop,
  audio set to the whole computer or one application, and whether a `.tmp.mp4` was
  left behind.
- **Diagnostics still on.** `camstudio-runtrace.txt` and per-recording `*.diag.txt`
  are still produced in release builds (B12).

## Re-running the important tests

1. `build.cmd x64`, then start the new `camstudio-x64.exe`.
2. B11: tick Limit Size, set 5 MB, press OK; record until it stops by itself; expect
   roughly 5.5 MB and no crash.
3. B16: record monitor, window and region; minimise the captured window mid-recording
   and confirm black video rather than a crash.
4. B2: at least 20 starts stopped within a second, 3 tray exits while recording, and
   15 back-to-back starts and stops; confirm every file is saved and no `.tmp.mp4`
   is left behind.
