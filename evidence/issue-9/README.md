# Issue #9 evidence — 3.4 port

Test-only. Not linked into CamStudio.

This worktree contains the 3.4 port of the approved Option A changes:

- `camstudio_audio_capture.h`: same process/endpoint start cleanup as 3.3.x;
  no `GetMixFormat` on the process-loopback client; checked `Initialize` and
  `GetService` with cleanup.
- `camstudio.c`: pre-flight shows `No app audio - try Local Audio off` when the
  app-local preview is silent; the 5-second test summary shows
  `System audio: silent (calls need Local Audio off)` and the normal
  post-recording summary adds
  `No app audio - for calls, turn Local Audio off.` for window capture with
  Local Audio on.
- `camstudio_config.h`: option label is `Local Audio (no calls)`.
- `README.md`, `CHANGELOG.md`: same known issue and workaround.

## Test harness

`app-audio-path-test.c` includes the real `camstudio_audio_capture.h` and
exercises `AudioCapture_Start` directly:

```
build-app-audio-test.cmd
app-audio-path-test.exe badhwnd   # start must return false, no crash
app-audio-path-test.exe media     # process loopback must capture
app-audio-path-test.exe comm      # process loopback is silent (Windows limit)
app-audio-path-test.exe endpoint  # endpoint loopback must capture
```

Results on the reference Windows 10 22H2 machine:

```
badhwnd.started=0
media:    peak=0.25000000
comm:     peak=0.00000000
endpoint: peak=0.44939065
```

End-to-end recordings on the 3.4 build:

- monitor capture with a tone inside the window: AAC 48 kHz stereo,
  mean -24.6 dB, max -15.2 dB, exit 0.
- window capture of ffplay with Local Audio on: AAC 48 kHz stereo,
  mean -24.1 dB, max -20.9 dB, exit 0.
- CLI bad mode: exit 1.

The opt-in silence-aware fallback is not implemented in this port. It is the
next stage after Windows 11 + Teams + Bluetooth validation.
