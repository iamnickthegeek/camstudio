# C3 post-recording summary and C4 JSON manifest - validation

**Status:** passed on the reference machine, 30 November 2026
**Branch:** `feat/3.4-c3-c4`
**Build:** `build.cmd x64` with CamStudio closed, `/W3 /WX`, no warnings.
GitHub Actions x64 and arm64 builds pass for this branch (run 46397996312).
**Binary SHA-256:** `F1F5776A081EDF436C3712308AA7963733D78DAF8616138E258686060E402634`
**Version:** unchanged at 3.3.0 (no release was cut)

This is the validation record for C3 and C4. The full raw evidence, including
the recordings, traces, manifests, ffprobe output and the test harness, is on
the test machine at:

```
C:\DEV\B6TEST\evidence\roadmap-c3-c4-2026-11-29\
```

The screenshots in this document are copies of the final evidence. The
recordings and the built exe are not committed to the repository.

## What was tested

| Test | Result |
|---|---|
| x64 release build | pass, no new warnings |
| GitHub Actions build matrix (x64 + arm64) | pass, run 46397996312 |
| Summary appears after an interactive stop | pass, 0.36-1.14 s after stop |
| Summary values match the file | pass (see below) |
| Open / Show in folder / Copy path / Delete | present; Copy path and confirmed Delete exercised; Open and Show use the existing shell helpers |
| Summary at 100% and 200% scaling | pass, text-measured layout at 599x271 and 1279x647 |
| CLI one-shot never shows the summary and does not block | pass, exit 0, no summary window |
| JSON manifest written beside the final MP4 | pass |
| SHA-256 matches `certutil -hashfile <file> SHA256` | pass |
| Manifest write failure keeps the recording and exit code 0 | pass |
| Recovery after a kill writes a `recovered` manifest | pass |
| Existing CLI exit codes | 0 normal, 1 bad arguments, 2 cannot start; 3 unchanged |
| No new network calls | pass |

## 5-minute 1080p60 microphone + system audio

File: `20261130_092010.mp4`
Size: 89,137,124 bytes (85.0 MB)
SHA-256: `2e8d214b2d9656ed949417f9924a9256f55d252bca9b7f7199d860c08dac82f8`

| Value | Summary | Manifest | ffprobe / Windows |
|---|---|---|---|
| Duration | 00:05:00 | 300,869 ms | 299.988 s / Windows 5:00 |
| Resolution | 1920x1080 | 1920x1080 | 1920x1080 |
| Frame rate | 60 fps | 60 | - |
| Codec | H.264 (High) | h264, high | h264 |
| Audio | Microphone + system audio (AAC, 48.0 kHz, stereo) | aac, 48000 Hz, 2 channels, microphone true, system audio true | aac, 48000 Hz, 2 channels |
| Frames | - | 17,914 | 17,914 packets |
| Dropped frames | 0 | 0 | - |
| Dropped audio | 3,361 | 3,361 (encoder 3,361 + capture 0) | - |
| Size | 85.0 MB | 89,137,124 bytes | 89,137,124 bytes |
| SHA-256 | - | `2e8d...82f8` | `certutil` match |

The manifest duration is 0.88 s longer than ffprobe's format duration. It
follows the container/movie timeline and matches Windows' Length property. The
difference is the documented H.264 B-frame and audio-tail behaviour, not a
rescan of the encoded packets. See
[`recording-manifest.md`](recording-manifest.md#how-duration-is-measured).

![5-minute microphone and system audio summary](images/c3-summary-5min-audio.png)

## 8-second video-only

File: `20261130_091921.mp4`

- Duration 8,216 ms (summary 00:00:08; Windows 8 s; ffprobe 8.016 s)
- 1920x1080, H.264 High, 60 fps, 443 frames
- `audio.codec`, `audio.sample_rate` and `audio.channels` are `null`
- `microphone` and `system_audio` are `false`
- `dropped_audio` is 0
- SHA-256 matched `certutil`

## Summary layout at 100% and 200%

The window measures its text with the dialog font, sizes itself in pixels at
the current monitor DPI, and centres itself. This removed the large empty area
that fixed dialog units left at 200% scaling.

| Display | Scale | Window |
|---|---|---|
| 1920x1080 | 100% | 599x271 |
| 3840x2160 | 200% | 1279x647 |

![Summary at 1080p](images/c3-summary-1080p.png)

![Summary at 4K](images/c3-summary-4k.png)

## CLI one-shot

Command shape:

```
camstudio-x64.exe --mode monitor --duration 5 --audio on --mic on --minimize --output <file>
```

- exit code 0
- manifest written
- no summary window was ever created
- JSON parsed with `ConvertFrom-Json`
- size 688,760 bytes matched ffprobe
- 151 video frames matched 151 packets
- SHA-256 matched `certutil`
- audio fields: `aac`, 48000 Hz, 2 channels, microphone true, system audio true

## Manifest write failure

Interactive: a directory was created at the manifest path while recording. The
MP4 still saved (2,581,004 bytes), the app kept running, and the summary ended
with:

```
Manifest: not written (see warning)
```

CLI: the process still exited 0, the MP4 saved (477,547 bytes), and stderr
contained:

```
CamStudio: warning: The recording was saved, but its JSON manifest could not be written:
C:\Videos\B6\c3c4\cli-manifestfail.mp4.json
```

The diagnostic trace also contained `manifest.write_failed`.

![Manifest write failure in the summary](images/c3-summary-manifest-failure.png)

## Recovery after a kill

A fragmented H.264 recording was started with the hotkey, killed after 8 s, and
left as an 892,045-byte `.tmp.mp4`. After 12 s the app was relaunched. The
recovery scan:

- renamed the file to `.mp4`
- wrote `<name>.mp4.json` with `result: "recovered"`
- filled in path, name, size and SHA-256 (matched `certutil`)
- left start/end, duration, capture mode, video and audio values `null`
- showed the existing "Recovered Recordings" dialog
- appended the normal line to `RECOVERED-RECORDINGS.txt`

The recovered file decoded with ffprobe as H.264, 1920x1080, 8.0 s.

## Network

A 20-second CLI recording owned no TCP or UDP endpoint at any 500 ms sample.
A source scan finds only the existing, user-triggered `Check For Updates`
WinHTTP code in `camstudio_config.h`. The new code uses BCrypt and local file
APIs only.

## Known gaps

- **Local arm64 build is unavailable on this machine.** `build.cmd arm64` fails
  before compiling the new code because the local Visual Studio install lacks
  the arm64 libraries (`LNK1181: cannot open input file 'libvcruntime.lib'`,
  plus an unknown `/arch:armv8.1` option). The GitHub Actions arm64 build
  passes for this branch; arm64 runtime behaviour was not exercised on this
  machine.
- AMD/lower-end hardware and logoff remain untested, as before.
- Pause was not exercised; `paused_ms` is recorded but its value was not
  separately measured.
- Window and region capture modes were not repeated; `capture_mode` comes from
  the same hotkey path that starts the recording.
- `video.hardware_encoder` records the setting that was applied. Media
  Foundation does not expose which hardware MFT the sink writer selected.
- Duration may differ from ffprobe's format duration by up to about one second
  on a long recording (0.88 s here). It matches the container timeline and
  Windows' Length property.
- The true disk-full path and CLI exit code 3 were not re-created; the
  existing finalize/write-failure paths that raise 3 are unchanged.
