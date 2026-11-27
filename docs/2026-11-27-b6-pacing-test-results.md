# B6 frame-schedule rescale: test results, 27 November 2026

B6 of the audit plan: the frame schedule kept its units when the adaptive
governor changed the rate, so a rate drop froze the recording. This measures the
fix on the integrated GPU.

| Audit item | Change | Commit |
|---|---|---|
| B6 | Rebuild the frame schedule when the governor changes rate | `5c4107d` |
| — | Base: fill missed frames with a stream tick instead of a GPU copy | `7071ed5` |

`5c4107d` is the original B6 commit rebased onto `fix/fill-tick`; the patch body
is unchanged and the rebase was clean.

## What changed, in plain terms

`gRecordingNextEncode` is the time of the next frame the encoder is allowed to
take, counted in "frame times at the current rate". When the governor lowered
the rate, the stored value stayed in the old, larger units, so the gate
rejected every frame until the clock caught up.

The fix notices the change, rebuilds the schedule at the current frame and logs
`encoder.rate_change old->new` under capture diagnostics. The first frame
initialises the schedule without logging.

## How it was measured

Two builds from the same tree, differing only by the B6 line:

| Build | Branch | Contains |
|---|---|---|
| control | `diag/b6-hook-before` (`8557621`) | fill-tick, rate-change logging, test hook |
| fixed | `diag/b6-hook-after` (`58be483`) | the above plus the B6 rescale |

Both carry the same test-only hook, which lowers the rate once to
`MinAdaptiveFps` 20 s into the recording and logs
`b6test.forced_rate_drop`. The hook exists because the governor does not lower
the rate by itself in a normal recording (finding 1 below), so without it B6
cannot be reached at all. **Neither diag branch is for merging.**

Test conditions, identical for both runs:

- 1920×1080 display at 60 Hz, 30 fps limit, software encoder, `MinAdaptiveFps=15`
- mic and application audio on
- a 1080p 60 fps recording played fullscreen with sound as load, window
  switching every 7 s
- 75 s one-shot recording via `--mode monitor --duration 75 --audio on --mic on`
- separate folders so the INI and run trace cannot mix:
  `C:\DEV\B6TEST\control`, `C:\DEV\B6TEST\after`

The 4K display had to be dropped to 1080p for the test: at 3840×2160 the capture
path delivers only about 17 callbacks per second, below the 30 fps gate, so the
gate never rejects a frame and the governor never acts (finding 4).

## Results

`20261127_092131.mp4` (control) and `20261127_092308.mp4` (fixed). Both runs
recorded 599 frames in the first 20 s — the two builds are identical up to the
rate change — and then:

| | control (no rescale) | fixed |
|---|---|---|
| rate change | 30 -> 15 fps at t=19.97 s | 30 -> 15 fps at t=19.97 s |
| frames after the change | **1** — the boundary frame at 19.98 s, none after | **887** |
| frame rate after the change | 0 | 15 fps, climbing as the governor recovers |
| video length | **19.98 s** | 69.89 s |
| recording length | 76 s | 75.3 s |
| file size | 14.0 MB | 43.4 MB |

**B6 is real and the fix removes it.** The control recording simply ends at the
moment the rate drops; the remaining 56 seconds of the session are not in the
file, and nothing warns the user. The fixed build keeps recording at the new
rate, so the result is a choppier but complete video, which is the intended
behaviour.

One correction to the audit note: the freeze is not
`elapsed × (old/new − 1)` seconds, it is **permanent**. `FrameTime` is an
absolute performance-counter value rather than time since the recording began,
so the shortfall does not shrink as the clock advances — the gate never
re-opens. The formula only holds against a relative time base.

## Findings while measuring

These are separate from B6 and are not fixed.

1. **The governor almost never lowers the rate.** Only frames the encoder
   refuses (`Encoder_NewFrame` fails) count as drops; frames the schedule gate
   rejects do not. Run `20261127_090857.mp4`: 48 capture callbacks per second
   over the recording, but only 1904 of 3645 captured frames reached the file —
   and the governor still saw no drops and left the rate at 30 for the whole
   run. B6 is therefore only reachable when the encoder genuinely fails or audio
   pressure clamps the rate. Counting gate rejections as drops would make the
   governor do what it was written for, and would make B6 much more common.

2. **A rate drop truncates the recording, it does not freeze the picture.** The
   maintenance path's gap fill only runs when capture callbacks stop; while the
   gate is rejecting frames the callbacks keep arriving, so no stream ticks are
   sent either (`video_stream_ticks=0` in the control run). The file ends where
   the drop happened.

3. **Stop still hangs under sustained heavy encode load** on the fill-tick build.
   Two runs ended with

   ```
   stop.video_encoder_wait_counts total=2 frame=1 update=1
   ```

   and no further trace lines, leaving a `.tmp` file:

   - `20261127_090019`, 3840×2160 capture, audio on: the file stopped growing
     after about 1.3 MB, the last heartbeat was 9 s in, and stop waited forever.
   - `20261127_091804`, 1920×1080, audio on, encoder running at roughly 60 fps
     because a rising rate change had unlocked the gate: same signature, 3.3 MB
     `.tmp`.

   Not reproduced by a 20 s video-only run at 1080p (`total=0`) or by the
   1080p30 audio runs. Hypothesis, not confirmed: the maintenance path still
   blocks inside `Encoder_Update` while holding the encoder lock — now in
   `SendStreamTick` rather than the GPU copy — when the H.264 encoder's queue is
   full. Fill-tick fixed the driver-side copy, but the lock is still held across
   a call that can block. This needs its own investigation.

4. **4K capture cannot be measured with this gate.** At 3840×2160 the capture
   path delivers about 17 callbacks per second. The 30 fps gate then never
   rejects anything, the governor never acts, and encoding runs below the
   target rate. Measure on a 1080p display.

5. **Diagnostics gaps (B12 family).** Both were found here and are fixed on
   `fix/diag-trace-path` (`2cccf12`), after this measurement was taken.
   - `GetStopTracePath` passed a `WCHAR*` to the `StrFormat` macro, which sizes
     the buffer with `_countof`. On a pointer that is 4 characters, so the path
     truncated to `C:\V` and **no `.stoptrace.txt` had ever been written**. The
     path is now built once per recording into its own buffer, which also stops
     it splitting across two files at the rename.
   - `WriteCaptureDiagnosticsSidecar` was only called inside the audio block, so
     a recording without audio produced no `.diag.txt` at all. It is now written
     unconditionally, between the audio drain and the audio capture stop.
   - Both of the above are why the run trace (next to the exe) was the only
     usable trace for this measurement, and why it was rotated between runs.

6. **Audio congestion on this machine.** The fixed run logged 357 overflow
   events and lost the last 5.4 s of its timeline; the earlier 1080p run
   `20261127_090857.mp4` logged 857 and lost 12.5 s of 76 s. Related to B8, but
   worth noting that it also costs video time.

## Evidence

| Item | Path |
|---|---|
| Control recording + trace | `C:\Videos\B6\control\20261127_092131.mp4` (+ `.diag.txt`, `.runtrace.txt`) |
| Fixed recording + trace | `C:\Videos\B6\after\20261127_092308.mp4` (+ `.diag.txt`, `.runtrace.txt`) |
| No-rate-change run (finding 1) | `C:\Videos\B6\control\20261127_090857.mp4` |
| 4K stop-stall run (finding 3) | `C:\DEV\B6TEST\evidence\control-4k-stall-*` |
| 1080p 60 fps stop-stall (finding 3) | `C:\DEV\B6TEST\evidence\control-hook-v2-*` |
| Harness | `C:\DEV\B6TEST\run-b6.ps1`, `analyze-b6.ps1`, `set-display.ps1` |

Analyser output for the two measured runs:

```
control  t= 19.971s  30 -> 15 fps ... frames: 1 in the 10 s after the drop (0.1 fps)
         video ends at t=19.981 s; recording ran 76 s
         RESULT: FROZE at the drop.

fixed    t= 19.965s  30 -> 15 fps ... frames: 166 in the 10 s after the drop (16.6 fps)
         video ends at t=69.893 s; recording ran 75.3 s
         RESULT: kept recording through the drop. No B6 freeze.
```

## Next steps

- Merge `fix/fill-tick`, then `fix/b6-pacing-rescale` into `main`.
- Give finding 1 (governor drops) and finding 3 (stop stall under heavy encode)
  their own audit items; neither is covered by B6.
- Fix the stop-trace path and the audio-only sidecar in the B12 pass.
- The repo INI still holds last night's test values (`MinAdaptiveFps=15`,
  `CaptureMicrophone=1`, output folder `C:\Videos\Batch 4`); restore them before
  release.
