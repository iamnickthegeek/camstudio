# Recording manifest

CamStudio writes a JSON manifest beside every recording it finishes. The
manifest is for people who need to check or archive a recording: it records the
file's SHA-256, the times, the exact encoder settings and the drop counters.

This is schema version **1**. Field names and meanings are stable; add fields
in a later schema version rather than renaming these.

## Where and when

- Written after the temporary `.tmp.mp4` has been renamed to its final `.mp4`
  name, so the hash is of the file the user keeps.
- File name: the recording name plus `.json`. For example
  `20261130_101500.mp4` gets `20261130_101500.mp4.json`.
- Always written: there is no setting to turn it off. CLI one-shots get one too.
- Written atomically: a temporary `.json.tmp` file is written, flushed, then
  moved over the final name with `MoveFileExW`. A reader never sees a
  half-written manifest.
- UTF-8, lowercase hexadecimal SHA-256. The file parses with
  `Get-Content file.json -Raw | ConvertFrom-Json`.
- Made locally. Nothing is uploaded.

If the manifest cannot be written, the recording still finishes and saves. The
summary says `Manifest: not written (see warning)`, the app shows a tray
warning, and a CLI run writes a warning to stderr but still exits `0`.

Recovered recordings (a `.tmp.mp4` left by a crash, kill or logoff) also get a
manifest when the startup recovery scan renames them. Their session values are
unknown, so they are `null`; the path, size, hash and `recovered` result are
filled in.

## Verifying the hash

```
certutil -hashfile "C:\Videos\20261130_101500.mp4" SHA256
```

Compare the result with `file.sha256`. `certutil` prints uppercase and spaces;
the manifest uses lowercase without spaces.

## Example

```json
{
  "schema_version": 1,
  "app": "CamStudio",
  "app_version": "3.3.0",
  "result": "ok",
  "file": {
    "path": "C:\\Videos\\20261130_101500.mp4",
    "name": "20261130_101500.mp4",
    "size_bytes": 89137124,
    "sha256": "d5d9a14a75a1758b74592dd27b9c2bd8564d949ad0aad730556fbd20baae15fe"
  },
  "started_at": "2026-11-30T08:50:40.713Z",
  "ended_at": "2026-11-30T08:55:40.881Z",
  "duration_ms": 300869,
  "paused_ms": 0,
  "capture_mode": "monitor",
  "video": {
    "codec": "h264",
    "profile": "high",
    "width": 1920,
    "height": 1080,
    "fps": 60,
    "frames": 17914,
    "dropped_frames": 0,
    "hardware_encoder": false,
    "fragmented": true
  },
  "audio": {
    "codec": "aac",
    "sample_rate": 48000,
    "channels": 2,
    "microphone": true,
    "system_audio": true,
    "dropped_audio": 3361,
    "dropped_audio_encoder": 3361,
    "dropped_audio_capture": 0
  }
}
```

## Fields

| Field | Type | Meaning |
|---|---|---|
| `schema_version` | integer | Manifest schema. Currently `1`. |
| `app` | string | Always `CamStudio`. |
| `app_version` | string | Version that wrote the manifest. |
| `result` | string | `ok`, `stopped_early` or `recovered`. See below. |
| `file.path` | string | Absolute path to the final MP4. |
| `file.name` | string | File name only. |
| `file.size_bytes` | integer | Final file size. |
| `file.sha256` | string | SHA-256 of the final MP4, lowercase hex. |
| `started_at` | string or null | UTC, ISO-8601 with milliseconds and `Z`. |
| `ended_at` | string or null | UTC, ISO-8601 with milliseconds and `Z`. |
| `duration_ms` | integer or null | Playback duration of the file, in milliseconds. |
| `paused_ms` | integer or null | Time spent paused during the recording. |
| `capture_mode` | string or null | `monitor`, `window` or `region`. |
| `video.codec` | string or null | `h264`, `hevc` or `av1`. |
| `video.profile` | string or null | `base`, `main`, `high` or `main10`. |
| `video.width` | integer or null | Encoded width in pixels. |
| `video.height` | integer or null | Encoded height in pixels. |
| `video.fps` | number or null | Encoded stream frame rate. |
| `video.frames` | integer or null | Video samples actually written to the file. |
| `video.dropped_frames` | integer or null | Frames the encoder refused because no sample was free. Intentional frame-rate capping is not counted. |
| `video.hardware_encoder` | boolean or null | The hardware-encoder setting used for this recording. |
| `video.fragmented` | boolean or null | Whether the file is a fragmented MP4. |
| `audio.codec` | string or null | `aac` or `flac`; `null` when there is no audio track. |
| `audio.sample_rate` | integer or null | Encoded sample rate in Hz. |
| `audio.channels` | integer or null | Encoded channel count. |
| `audio.microphone` | boolean or null | Microphone capture actually started. |
| `audio.system_audio` | boolean or null | System/application audio capture actually started. |
| `audio.dropped_audio` | integer or null | Total dropped audio blocks: encoder plus capture ring. |
| `audio.dropped_audio_encoder` | integer or null | Blocks refused by the audio encoder or its queue. |
| `audio.dropped_audio_capture` | integer or null | Blocks lost in the capture ring before encoding. |

### `result`

| Value | Meaning |
|---|---|
| `ok` | A normal stop. The file finalized and was renamed. |
| `stopped_early` | The file was finalized and renamed, but the encoder stalled or a write failed before the stop. The summary is not shown for this case; the existing warnings are. |
| `recovered` | A leftover `.tmp.mp4` was renamed at the next launch. Timestamps, duration, settings and drop counters are `null` because that session never ended normally. |

### Unknown values

Fields that cannot be known are `null`, never zero, empty or a guess. A
recovered recording has `null` for every session field. A video-only recording
has `null` for `audio.codec`, `audio.sample_rate` and `audio.channels`, and
`false` for both audio-source booleans.

### How duration is measured

`duration_ms` is the sink writer's last processed timestamp, raised to the
video capture end when there is no audio. It is not `ended_at - started_at`:
paused time is excluded, and the audio tail may be longer than the last picture.

It normally matches Windows' Length property and is within roughly one second
of `ffprobe`'s `format.duration` (0.88 s on the 5-minute reference run). Two
known encoder behaviours explain the difference: the H.264 B-frame delay at the
start (documented in `docs/2026-11-27-short-recording-offset.md`) and a trailing
audio tail. The manifest reports the container timeline, not a re-scan of the
encoded packets.

### How drops are counted

- A **dropped frame** is a capture frame refused because no encoder video
  sample was free. Frames deliberately skipped by a frame-rate limit are not
  dropped frames.
- A **dropped audio block** is an audio block that never reached the encoded
  track: refused by the encoder, or lost in the capture ring before encoding.
  `dropped_audio` is the sum of the two breakdown fields.

### Hardware encoder

`video.hardware_encoder` is the setting that was applied. Media Foundation's
sink writer does not expose which hardware MFT it selected, so a hardware
setting that silently fell back to software is not distinguishable in the
manifest.

## Compatibility

- Windows 10 1903 or later.
- SHA-256 comes from the Windows BCrypt API; no OpenSSL, no external tool.
- The manifest stays local. CamStudio makes no network call to write it.
