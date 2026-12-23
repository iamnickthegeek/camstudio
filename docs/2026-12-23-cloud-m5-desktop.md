# M5 Beta Desktop Build — Validation Note

**Date:** 23 December 2026
**Branch / worktree:** `feat/cloud-upload` in `C:\DEV\wcap2-cloud` (based on `release/3.4-beta` commit `6a8009b`)
**Version:** `3.4.0-beta3` (only on this branch; protected branches and release lines unchanged)
**Cloud service:** production `https://share.camstudio.org`

## What changed for M5

Only the service address and the beta label changed:

- `camstudio_cloud.h`: default `CAMSTUDIO_CLOUD_ORIGIN` is now `https://share.camstudio.org` (still overridable with a `/D` define for local tests).
- `camstudio.h`: `CAMSTUDIO_VERSION` / `CAMSTUDIO_VERSION_W` = `3.4.0-beta3`.
- `camstudio.rc`: `FileVersion`, `ProductVersion` and `OriginalFilename` label `3.4.0-beta3`.

No upload, resume, tray, dialog, CLI, capture, encoder, manifest or INI behaviour changed. No telemetry, auto-upload or background sync was added. The desktop still sends only the video, title, description, size, duration and resolution, stores its refresh token only in Windows Credential Manager, and keeps upload state under `%LOCALAPPDATA%\CamStudio\cloud\`.

## Local verification (x64)

- `build.cmd x64` with `/W3 /WX` succeeded: `camstudio-x64.exe`, 291,840 bytes, SHA-256 `272ADCEF1A9F459EA10A886A7AE48F99AE2C7BDE2802F72F3CA542EE26421126`.
- CLI exit 0: `--mode monitor --duration 3 --audio off --minimize --output test-output\cli-exit0.mp4` exited 0; MP4 + manifest written, manifest `result: ok`, `app_version: 3.4.0-beta3`, no `%LOCALAPPDATA%\CamStudio\cloud` directory and no network/cloud state created.
- CLI exit 1: `--bogus` exited 1.
- CLI exit 2: disk-guard start refusal (INI `MinFreeSpaceMB` above free) exited 2 with no output file.
- CLI exit 3: real low-space guard stop during a recording exited 3 with a finalized MP4.
- INI backup restored unchanged after the guard tests; no test-output or filler files kept.
- Binary string check: the x64 exe contains `https://share.camstudio.org` and does not contain the old staging hostname.

## CI

GitHub Actions `build.yml` on `feat/cloud-upload` is run after pushing this commit; x64 and arm64 run IDs are recorded in the cloud M5 validation report and HANDOVER.
