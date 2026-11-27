# Short-recording startup offset — measurement

**Date:** 27 November 2026
**Branch:** `fix/b7-n1-governor`
**Display:** 1920×1080@60, 30 fps cap, software H.264, fullscreen 1080p60 load
**Requested length:** 5 s (`--duration 5`, one-shot)

## What was measured

| Run | Video start | Video duration | Audio start | Audio duration |
|---|---|---|---|---|
| 5 s video-only, before | 0.1333 s | 4.833 s | — | — |
| 5 s mic+system, before | 0.1333 s | 4.816 s | 0.000 s | 5.163 s |
| 5 s video-only, B-frames off | 0.000 s | 5.049 s | — | — |
| 5 s mic+system, B-frames off | 0.000 s | 4.883 s | 0.000 s | 5.163 s |

Timeline in the trace for the 5 s video-only run:

- `recording.started`
- first capture callback / `encoder.rate_start 30`: **+0.70 s**
- `frame.limit_stop`: +4.99 s from `recording.started`
- file: first video PTS 0.133 s, last 4.93 s, 150 frames at 30 fps

## What the numbers mean

Two separate things are visible:

1. **Capture startup (~0.7 s).** The first WGC callback arrives about 0.7 s
   after `recording.started`. The frame timestamp is backdated, so the media
   timeline still starts at the first frame and the startup delay itself is not
   written as empty time. This is a delay before content, not missing content
   inside the file.
2. **Encoder B-frame presentation delay (~0.13 s at 30 fps, ~0.07 s at
   60 fps).** The encoder is configured with 2 B-frames. The first video PTS is
   0.133 s while audio starts at 0, so audio leads the first picture by four
   frame intervals. This is the offset a viewer notices at the start of a
   short clip. The video stream is also ~0.13–0.17 s shorter than requested
   because its presentation starts at 0.133 and the stop leaves a small tail.

## Fix applied

Timed recordings now count their length from the first captured picture
instead of the moment the button is pressed. `gRecordingMediaStartTime` is set
when the first frame is accepted by the encoder; the frame-limit and the
wall-clock fallback both measure from it (falling back to the button press only
if no picture ever arrives).

Measured with an 8 s request and no load:

| | Before | After |
|---|---|---|
| 8 s video-only | 7.30 s | **7.87 s** |
| 8 s mic+system | 7.53 s | **7.88 s** |

With fullscreen load the first frame timestamp is already backdated, so the
5 s tests were unchanged (4.83 s). The remaining ~0.13 s at 30 fps is the
B-frame presentation delay below.

## Attempted fix that is not viable

Setting `CODECAPI_AVEncMPVDefaultBPictureCount` to 0 removes the delay and the
video starts at 0 (5.049 s duration), but the same build produces **corrupt
H.264**: ffmpeg reports `error while decoding MB 0 0` repeatedly and the run is
classified as failed. That setting is not safe with this encoder, so it was
reverted.

## Recommendation

**Accept the ~0.13 s start offset for now.** It is one-time, equal to the
encoder's B-frame reorder delay, and the rest of the recording stays in sync.
The alternatives are:

- delay the audio by the encoder's reorder delay — needs a reliable per-codec,
  per-encoder delay value; hardware H.264, HEVC and AV1 differ, so a fixed
  4-frame offset could make sync worse;
- disable B-frames — tested, corrupt output;
- post-process an MP4 edit list — possible later, but not a small change.

If short-clip start sync becomes a user complaint, the next step is a
`BPictureCount=1` profile test with the full player matrix, not a blind audio
offset.

## Evidence

`C:\DEV\B6TEST\evidence\b8-startup-offset\` — traces and ffprobe output for
`short5-videoonly`, `short5-micsystem`, `short5-fixed-*` and `bf0-*`.

The temporary B-frame-0 build is in `C:\DEV\B6TEST\b7test\bf0\`; it is a test
binary only and its source change was reverted.
