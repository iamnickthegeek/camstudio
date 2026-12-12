Changelog
=========

##### 2026.12.06 (3.4.0 beta 2)
 * beta 2 includes everything in beta 1 and fixes silent Teams/Zoom/Discord call audio in window recordings (issue #9); CamStudio 3.3.0 remains the stable public download and `latest.txt` is unchanged
 * audio: label the application-local option "Local Audio (no calls)", remove an invalid `IAudioClient::GetMixFormat` call on the process-loopback device, fail the recording cleanly if the audio client cannot initialize, and explain in pre-flight/summary that Teams/Zoom/Discord call audio needs the option off (issue #9)
 * audio: add the opt-in **System audio fallback** setting. With Local Audio on, endpoint loopback runs beside the app stream and the encoder uses it only while the app stream is silent, so Teams/Zoom/Discord call audio is recorded without turning app-local off; the setting is off by default and records all sound on the output device while active

##### 2026.12.06 (3.4.0 beta 1)
 * beta release for testing; CamStudio 3.3.0 remains the stable public download and `latest.txt` is unchanged
 * add the C1 pre-flight check panel: a modeless window opened from the tray menu or the optional “Show Pre-flight Before Recording” setting shows the chosen monitor, window or region with a still preview, live microphone and system-audio meters, free space in the actual output folder, an approximate recording time and the encoder settings that will be used; hotkey recording still starts immediately when the setting is off, and CLI/headless runs never see the panel
 * choose the target in the panel and Start records that target, not the foreground window at click time; windows are enumerated with visible/non-tool/capture-exclusion filters, and the existing region overlay gained a select-only mode so a region can be reviewed before recording
 * add live audio metering without touching the recording path: the panel opens its own preview devices for its lifetime and closes them before any recording; a non-consuming peak snapshot lets the 5-second test confirm the microphone or system source was not silent
 * add the 5-second test: it uses the normal Start/Stop path with a temporary 5-second limit, finalizes the file, writes the C4 manifest, shows the C3 summary, restores the user's limits and keeps the file as `<timestamp>-preflight-test.mp4`
 * show disk free space, the C6 guard and an approximate time estimate that subtracts the guard and states its constant-bitrate assumptions; FLAC is called out as having no fixed bitrate
 * show codec, profile, software/GPU-requested encoder, output resolution, frame rate, bitrate and container from the same settings the encoder uses
 * keyboard and DPI: measured layout and font scaling at 100/150/200%, visible focus, visual tab order, Enter to start and Esc to close; region drawing remains a mouse drag
 * validate monitor, window and region targets, microphone and system-audio meters, unavailable-device recovery, the 5-second test, the C6 refusal, CLI exit codes 0/1/2, a 60 fps run with 0 dropped frames and no new network calls; see `docs/2026-11-30-c1-validation.md`
 * add a post-recording summary (C3): after an interactive stop, a modeless window shows duration, resolution, frame rate, codec, audio sources, dropped frames, dropped audio and size, with Open, Show in folder, Copy path and Delete (confirmed); it never appears for a CLI one-shot or a headless run and does not block one; the window measures its own text and sizes itself at the current monitor DPI, so 4K and 1080p layouts stay tight
 * add a JSON manifest (C4) beside every finished recording as `<name>.mp4.json`: schema version, app version, path, size, SHA-256 of the final file, ISO-8601 UTC start/end, duration, paused time, capture mode, actual video settings and drops, actual audio settings and drops, hardware-encoder and fragmented-container flags, and a result; UTF-8, lowercase hex, written atomically with a temporary file and `MoveFileExW`
 * hash the final `.mp4` with the Windows BCrypt SHA-256 API in streaming chunks, never the `.tmp`; verify with `certutil -hashfile <file> SHA256`
 * a manifest write failure leaves the recording saved, warns quietly (tray balloon, or stderr for CLI) and keeps CLI exit code 0; the summary says the manifest was not written
 * recovered `.tmp.mp4` files get a manifest with `result: "recovered"` and null session values; path, size and hash are filled in
 * document the schema in `docs/recording-manifest.md` and the validation record with screenshots in `docs/2026-11-30-c3-c4-validation.md`
 * tests: 5-minute 1080p60 mic+system, 8-second video-only, CLI one-shot, manifest write failure, recovery after a kill, CLI exit codes 0/1/2 and no new network calls
 * add the C6 disk guard: the start-time check now shows the output folder, free space, required guard and an action, and refuses when the free-space query itself fails; CLI prints to stderr and exits 2
 * warn once during recording at guard + max(512 MB, guard / 2), which is 1 GB with the default 512 MB guard: tray balloon, `Recording - low disk space` title and tooltip, or a stderr line for CLI; restore the title when space recovers
 * at the guard, stop through the normal stop path so the file finalizes, the C3 summary and C4 manifest still appear, and CLI exits 3; a real test stopped at 504 MB free and still finalized
 * query the actual output folder on a 2-second timer, never per frame; a failed query warns once and either continues (folder still present) or stops cleanly (folder gone)
 * validate start refusal, warning, warning clear, guard stop, default thresholds, finalize headroom, true disk-full, recovery, CLI exit codes 0/1/2/3, 1080p60 regression and no new network calls; see `docs/2026-11-30-c6-validation.md`
 * add the C2 recording HUD: it appears in a `STARTING` state within 1 s of the capture hotkey, switches to `REC` when the encoder runs, shows `PAUSED` with a frozen clock, and is destroyed on stop, failed start, guard stop and app close
 * place the HUD on the recorded monitor (the selected monitor, the window's monitor or the region's monitor), never the tray window; the card is bottom-right in the work area and re-lays out at the current monitor DPI
 * exclude both HUD windows with `SetWindowDisplayAffinity(WDA_EXCLUDEFROMCAPTURE)` before they become visible, never a crop or colour key; if the OS cannot exclude them the HUD is suppressed instead of appearing in the recording, so the HUD requires Windows 10 2004 or later
 * add a two-window card: the layered card is click-through outside the controls, while the no-activate button strip keeps Pause/Resume and Stop working without taking focus; Stop uses the existing stop message and pause uses `TogglePauseRecording`
 * show active recording time with pauses excluded, microphone and system meters from the C1 non-consuming peak snapshots, and free space from the C6 two-second check; the HUD also keeps the running peak maximum so the C1 5-second test still detects audio
 * show `Off` for a disabled source, a flat bar for a silent one, `unknown` for a failed disk query and a warning colour at the C6 threshold without duplicating C6's warning or stop logic
 * add `ShowRecordingHUD=1` (default on) to the existing Output Settings group, with load, save and clamp; the HUD uses system colours and high contrast, measures its text and sizes itself at 100-200% and the host's 225%
 * validate 69-110 ms HUD appearance, no idle or post-stop HUD, display affinity `0x11`, HUD absence from monitor/window/region frames with a positive control, pause/resume/stop, click-through, audio meters, disk values, C6 warning and guard stop, C1 panel and 5-second test, C3 summary, C4 manifest, recovery, CLI exit codes 0/1/2/3, no new network calls, and a 0.40% worst-case frame-count change with 0 drops at 1080p60; see `docs/2026-11-30-c2-validation.md`
 * add the C5 local diagnostic report: a tray action next to Settings builds a chosen folder with `README.txt`, `report.txt`, `settings.txt`, `system.txt` and a capped `diagnostics\` tail; the action is disabled while recording, including paused, and nothing is uploaded
 * show the real Windows build with `RtlGetVersion`, the display and system DPI, every DXGI adapter with vendor/device/subsystem ids and the driver version from the display-class registry key (or `unknown`), plus the encoder, audio, capture defaults and disk-guard settings
 * use the standard Windows folder picker (`IFileDialog` with `FOS_PICKFOLDERS`) and an **Include full folder paths and user name** checkbox, off by default; a report subfolder is named `CamStudio-report-YYYYMMDD-HHMMSS` with `-2`, `-3` on collision and is never overwritten
 * keep only the tail of the opt-in diagnostics: `camstudio-runtrace.txt` and the newest `*.mp4.stoptrace.txt` / `*.mp4.diag.txt` sidecars, 2 MB per file and 6 MB total, with a visible truncation marker; diagnostics are never turned on by the report
 * redact the output folder, user profile, settings file, program folder, computer name, user name and microphone device id by default, in the text files and inside the copied diagnostic bytes; opt in to include them as written
 * build the report atomically in a temporary sibling folder, scan it for `.mp4`, `.wav`, `.json`, screenshots and `RECOVERED-RECORDINGS.txt`, then rename it into place; a failure removes the temporary folder and leaves the app running
 * show a completion window with the report path, final size, redaction choice and Open folder / Close; record 2.0 MB reports with diagnostics on, 4.8 KB with diagnostics off, 0 TCP and 0 UDP endpoints, and UI states at 225% and 100%; see `docs/2026-11-30-c5-validation.md`
 * add the C7 tray health tooltip through one text builder: `CamStudio - Ready`, `Recording 00:12:34`, `Paused 00:12:34` and `Problem - <short reason>`; the clock is the C2 QPC active timeline with pauses excluded, refreshing on a 1-second timer only while recording and not paused
 * update the tooltip immediately on start, pause, resume, stop, low-space warning and clear, and problem; send only `NIM_MODIFY`/`NIF_TIP`, so there is no new balloon, no second icon and nothing in the capture or encode path
 * add problem states for a start that never began (`recording did not start`), a write failure or encoder timeout (`recording ended early`), a manifest write failure (`manifest not written`) and a C6 guard stop (`low disk space` or `output folder unavailable`); the first reason wins and clears on the next successful start or a restart, not by opening the tray menu
 * keep C6's threshold, 2-second check, balloon and guard-stop logic; only the tooltip gains the elapsed time and the paused wording, for example `Recording 00:12:34 - low disk space` and `Paused 00:12:34 - low disk space`
 * validate idle, recording, pause/resume/stop, the frozen clock, low-space warning and clear, guard stop, paused low space, start refusal, manifest failure, forced write failure, recovery, CLI exit codes 0/1/2/3, no tray timer in CLI, C1/C2/C3/C4/C6 regressions and 0 TCP/0 UDP; see `docs/2026-12-05-c7-validation.md`

##### 2026.11.27 (3.3.0)
 * version 3.3.0: smoother capture under load, steadier audio sync, and safer defaults
 * adaptive governor: count real drops (encoder refusals and frame-limit skips beyond the chosen rate), recover proportionally, reset the window on a rate change and log the chosen rate; a deliberate fps cap is no longer mistaken for overload, so a 30 fps cap on a 60 Hz desktop still records 30 fps
 * audio: take the 0.5 mix headroom from the configuration instead of whether both streams had a block, removing the 6 dB pump; preserve gaps when the capture ring drops audio or the device skips, so audio no longer creeps ahead of video
 * encoder worker: finish all queued video before audio; the 5-minute 1080p60 mic+system loaded case now writes 299.9 s of video instead of 290.3 s, holds 60 fps with zero sample waits, and cuts audio drops from 2,928 to 1,622. Audio can drop sooner under sustained backpressure
 * timed recordings count their length from the first captured picture, so capture startup no longer shortens a short recording (8 s no-load: 7.30 s -> 7.87 s of video); the remaining ~0.13 s at 30 fps is the encoder B-frame delay documented in `docs/2026-11-27-short-recording-offset.md`
 * CLI one-shots never block on a modal dialog; exit 0 on a normal save, 1 for bad arguments, 2 when recording cannot start, 3 when it ends with a problem. They can run alongside the tray app (separate window class, no tray icon); the startup recovery scan skips files another instance is still recording
 * diagnostics are off by default: no run trace, `.diag.txt` or `.stoptrace.txt` unless "Write diagnostic logs" is enabled in Settings, Diagnostics. The delete action removes the known log files after confirmation; existing files are left alone; `RECOVERED-RECORDINGS.txt` is always kept; enabled traces rotate at 4 MB
 * clamp hand-edited config: fps 1..240 (0 = automatic), width/height to 16384, samplerate to 44100/48000, channels to 1/2; reject empty combo selections; LimitLength=0 and LimitSize=0 mean disabled
 * remove the dead AudioMixMode=1 dual-track option; the microphone is always mixed into the single audio track
 * report each unrecoverable `.tmp.mp4` once in `RECOVERED-RECORDINGS.txt` instead of repeating the summary on every launch
 * keep audio, near-overflow and encoder audio-drop counters in all builds, including when diagnostics are compiled out
 * known issues: 30 fps recordings start with a ~0.13 s encoder B-frame delay (audio leads the first picture; see `docs/2026-11-27-short-recording-offset.md`); under an extreme 5-minute 60 fps load some system audio can still drop; 4K delivery is ~20-30 fps on the Intel UHD 630 test machine because of WGC frame delivery, not the encoder; logoff, true disk-full and AMD hardware remain untested

##### 2026.11.27 (3.2.4)
 * version 3.2.4: stop can no longer hang, and a crash, kill or logoff no longer loses the recording
 * run every encoder and sink-writer call on one owner thread; capture, audio and the update tick only enqueue work, so a stuck encoder can no longer block the window or the stop path
 * bound every stop wait (producers 2 s, audio lock 1 s, audio drain 2 s, encoder join 4 s); if the encoder cannot finish, keep the unfinished file, close the app and tell the user instead of leaving the process hung
 * a stalled encoder now ends the recording early after 8 s of no progress and keeps the file; the app closes if the encoder cannot be finalized
 * write H.264 recordings as fragmented MP4 by default; the file is playable up to its last complete fragment even when finalize never runs, so a crash, Task Manager kill or logoff no longer costs the whole recording
 * recover unfinished `*.tmp.mp4` files at startup: files that contain valid fragments are renamed to `.mp4`, listed in `RECOVERED-RECORDINGS.txt` and shown in one dialog; files that are not crash-safe are left untouched and noted
 * stop no longer drains a full audio queue: queued audio is dropped at stop so the file is finalized within the 4 s budget (the audio tail becomes a gap)
 * give audio and video separate work queues and process video first, so audio backpressure cannot freeze the picture; long mic+system recordings now finish instead of failing at stop
 * reduce the per-audio-block backpressure retry from 8x25 ms to 2x25 ms so audio cannot monopolise the encoder thread
 * log the stop stages, encoder rate changes, audio drops and the queued-item count at stop under capture diagnostics
 * known issues: fragmented MP4 applies to H.264 only (HEVC/AV1 stay standard MP4 and are not crash-safe); under a 5-minute 1080p60 capture with fullscreen 1080p60 playback and both audio streams, the last ~16 s of video can freeze while audio continues; a rename/finalize error in a CLI one-shot can still show a modal dialog and block the script; the adaptive governor's recovery (B7/N1) is unchanged

##### 2026.11.27 (3.2.3)
 * version 3.2.3: two fixes for recordings that were lost on the integrated GPU
 * fill missed frames with a stream tick instead of copying the last frame on the GPU; the copy could block inside the Intel driver while the display was changing, held the encoder lock, and left stop waiting forever
 * rescale the frame schedule when the adaptive governor changes the rate; before, a rate drop rejected every following frame and the recording ended at that point, with no warning
 * log `encoder.rate_change` under capture diagnostics
 * known issue: the adaptive governor only counts frames the encoder refuses, not frames the frame limit rejects, so it rarely lowers the rate; and stop can still hang under sustained heavy encode load (4K capture, or encoding far above the configured frame rate). Both are tracked separately and are not regressions in this release

##### 2026.11.26 (3.2.2)
 * version 3.2.2: report save failures instead of presenting broken files as normal saves
 * only rename the temporary file when the encoder finishes it; otherwise keep the `.tmp` and show its path
 * stop the recording when the video file can no longer be written, instead of counting it as dropped frames
 * fix a crash in the audio resampler when a write fails, caused by returning a freed sample to the pool
 * remove recordings that captured no frames, with a notice, instead of leaving an empty `.mp4`
 * show the "nothing recorded" and "not enough free disk space" notices as dialogs instead of tray balloons

##### 2026.11.26 (3.2.1)
 * fix a divide-by-zero at capture start when the desktop compositor timing query fails
 * fix a divide-by-zero in the statistics used by the size limit before the first frame
 * reject a zero-sized capture area before the encoder starts, instead of copying into a null texture
 * close a stop-time race between the video maintenance tick and encoder shutdown

##### 2026.11.22
 * version 3.2.0: first public source release; supersedes the 3.1 Beta pre-release
 * licence changed to GNU GPL v2 or later; the wcap-derived engine remains public domain under `LICENSE-wcap`
 * add `NOTICE` covering name history, licence scope and affiliation disclaimers
 * add `VERSIONINFO` resource so the binary reports its own version, product and licence
 * rewrite the About disclaimer: correct 2.x release history, remove unsupported copyright claim
 * manifest: `requestedExecutionLevel asInvoker`, `longPathAware`, `supportedOS` for Windows 10/11
 * fix `CAMSTUDIO_GIT_INFO`, which never appended the commit hash to the settings title
 * add a bounds check on the hand-built About dialog template
 * replace the inherited wcap CI workflow with a build-only x64/arm64 matrix

##### 2026.03.08
 * harden post-decoupling audio capture behavior across all source combinations: microphone only, application-local/system audio only, both, or none
 * fix Chrome/YouTube recording hangs by moving periodic encoder maintenance off the UI thread, narrowing video-lock scope, tracking real in-flight video encoder work, and waiting for that work explicitly during stop/finalize
 * improve hotkey stop reliability under heavy capture load by posting stop asynchronously and quiescing background audio/video encode requests before shutdown waits
 * add persistent capture diagnostics: source-selection fields in `*.diag.txt` plus stop/run trace files for shutdown-stage analysis
 * fix initial WASAPI device-timestamp sanity check to compare timestamps in the correct timebase
 * reduce mixed-track clipping by applying headroom when summing microphone and system/application audio
 * bound live audio backpressure/drain waits so Media Foundation `MF_E_NOTACCEPTING` cannot wedge shutdown indefinitely
 * reduce video-maintenance interference during active playback by backing off `Encoder_Update()` unless capture has actually gone stale
 * improve single-track mixed audio handling by polling audio more frequently, widening mic/system alignment tolerance, preserving pending mixed audio across retries, and only advancing mixed output timestamps after accepted submits
 * verify clean finalize for microphone-only and application-local/system-only capture under Chrome/YouTube playback; single-track mixed mic+system capture is improved but may still show mild residual crackle on some wired headset/microphone setups

##### 2026.02.22
 * begin staged rebrand from `wcap/wcap2` to `CamStudio` in user-facing branding text
 * rename build output artifact from `wcap-<arch>.exe` to `camstudio-<arch>.exe`
 * add INI filename migration fallback: when `camstudio-<arch>.ini` is missing, load legacy `wcap-<arch>.ini` and save forward to the new filename
 * align icon resource asset naming to CamStudio (`app.ico`, `record.ico`, `pause.ico`) and update `wcap.rc` references
 * mechanically rename source/header/resource files from `wcap*` to `camstudio*` and update include/build references (no logic changes)
 * rename internal window messages from `WM_WCAP_*` to `WM_CAMSTUDIO_*` and change the window class string to `camstudio_window_class`
 * rename macro family from `WCAP_*` to `CAMSTUDIO_*` across compile flags, constants, and call sites
 * switch INI section writes to `[camstudio]` and add legacy fallback reads from `[wcap]` for one-release migration compatibility
 * run legacy-name cleanup sweep: rename remaining non-migration internal identifiers (`CMD_CAMSTUDIO`, `ID_ABOUT_ORIGINAL_LINK`) and keep only intentional `wcap` attribution/migration references
 * complete final rebrand validation pass for release readiness: startup, settings save/load, update-check link responsiveness, and monitor/window/region hotkey paths
 * preserve selected historical `wcap` references in docs for migration/history context
 * add manual `Check For Updates` hyperlink in Settings (under Shortcuts) instead of adding a new bottom-row button
 * implement async update metadata fetch from `https://camstudio.org/latest.txt` using WinHTTP (non-blocking Settings UI)
 * add update metadata parser (`version`, `description`, `url`) with HTTPS/size/timeout validation and graceful error handling
 * add update-available modal dialog with `View Update` and `Close` actions
 * centralize app version string constant and reuse it in both config-title/about display and update comparison logic
 * add `winhttp` linkage for built-in update checks without external dependencies
 * decouple microphone and system audio capture so recording can run in any combination: system only, microphone only, both, or none
 * extend one-shot CLI audio controls with `--system-audio on|off` and `--mic on|off`; keep legacy `--audio on|off` as a compatibility alias for system audio

##### 2026.02.20
 * add output-folder write preflight before recording starts (create/delete probe file)
 * show clearer startup message when output folder is not writable, including OneDrive/Controlled Folder Access guidance

##### 2026.02.19
 * add delayed-start settings controls in the main Settings dialog for `StartDelaySec` and `ShowStartCountdownOverlay`
 * add centered on-screen delayed-start countdown overlay (large numeric timer on target monitor) while preserving tray countdown text
 * increase top-row settings layout height to keep label/control spacing aligned after adding delayed-start controls

##### 2026.02.18
 * finalize release version as CamStudio `3.1`
 * add CLI one-shot capture mode with args: `--mode`, `--duration`, `--output`, `--audio`, `--minimize`
 * add CLI exit codes for invalid arguments and start failures
 * add `LastPreset` config key and settings quality presets (`Performance`, `Balanced`, `Quality`)
 * apply preset values to existing video controls (width, height, framerate, bitrate) without new runtime paths
 * fix output-path error dialog to show full path (wide-string formatting fix)
 * add output-folder preflight that creates missing directories when possible before recording starts
 * fix mic-mix instability by enforcing monotonic encoded audio timestamps
 * prevent encoder sample-pool deadlock if `WriteSample` fails under release assertions
 * tune realtime audio drain budget to reduce choppy mic/system-audio output
 * fix mixed-audio timing math to use QPC frequency (instead of MF 100ns units)
 * move audio input buffering to owned MF memory buffers so live audio drain can run non-blocking
 * fix `WM_CLOSE` handling so one-shot/automated runs exit cleanly
 * improve hotkey conflict diagnostics by listing which shortcut registrations failed
 * avoid MF audio backpressure busy-loop (`MF_E_NOTACCEPTING`) by draining once and retrying
 * move live audio encode work off the UI timer thread to prevent video timer starvation/freeze
 * keep video timeline advancing during no-frame periods by writing duplicate last-frame samples
 * stabilize mixed-audio playback by using a continuous output timeline instead of per-device timestamp jumps
 * run frame capture callback on background dispatcher thread so UI timers/hotkeys stay responsive under load
 * add wall-clock limit-length fallback in video timer so timed recordings/CLI `--duration` still stop during frame stalls
 * synchronize frame/timer encoder access with a dedicated video encode lock to prevent cross-thread races
 * improve no-frame fill behavior by waiting briefly for reusable video samples before declaring a drop/tick
 * increase realtime audio drain budget and double WASAPI ring-buffer headroom to reduce mic/system audio dropouts
 * fix one-shot timed capture hangs caused by UI starvation during heavy capture periods

##### 2026.02.17
 * add Donate entry in tray right-click menu
 * add Donate button in Settings dialog
 * add modal Donate dialog with selectable crypto options and copy-to-clipboard action
 * refresh About dialog with corrected original wcap author credits, project links, updated copyright notice text, and more proportionate sizing
 * fix runtime About dialog template creation failure when long UTF-8 text exceeds static conversion buffer
 * fix About dialog hyperlink text scaling by deriving link font from dialog font metrics instead of a hardcoded pixel height
 * polish About dialog text layout by tightening spacing and centering the split credit lines
 * reflow About dialog credit/footer content into stacked centered lines (`Based on` -> wcap URL -> author line, plus separate Nick Smith name + URL) to prevent cramped/overlapped text
 * add pause/resume recording hotkey (default Ctrl+Shift+P, configurable)
 * add Pause / Resume shortcut control to settings
 * keep recording timeline continuous when pausing and resuming
 * show PAUSED state in tray title while recording is paused
 * wire microphone device selection in settings and persist selected device id
 * add microphone gain control application during recording (0-200%)
 * clamp configured microphone volume to safe range
 * default to single mixed audio track (system + microphone) for better playback/editor compatibility
 * keep dual-track audio output behind compile-time switch (`WCAP_ENABLE_DUAL_TRACK`) and config key (`AudioMixMode`)
 * align microphone capture format to system audio format for reliable real-time mixing
 * write recordings to `*.tmp.mp4` and atomically finalize to reduce overwrite/corruption risk
 * ensure unique output names even for multiple starts in the same second
 * add free-space startup guard via `EnableDiskGuard` and `MinFreeSpaceMB` config keys
 * add adaptive capture governor to reduce sustained frame drops by lowering effective FPS
 * add adaptive floor config keys: `EnableAdaptiveGovernor`, `MinAdaptiveFps`, `MinAdaptiveBitrateKbps`
 * show current adaptive FPS in tray stats while recording
 * add delayed capture start countdown via `StartDelaySec` (`0..5` seconds)
 * allow canceling pending delayed start by pressing a capture hotkey again
 * show delayed start countdown in tray title

##### 2024.10.18
 * add native arm64 Windows support
 * add AV1 codec for encoding - 8-bit and 10-bit main profile

##### 2024.09.15
 * record application local audio for window capture (Windows 10 "20H1" and up)
 * allow to disable yellow capture border indicator (Windows 11)
 * allow to disable rounded window corners for window capture (Windows 11)
 * resize performance improvements when limiting max width/height
 * option to do gamma correct resize
 * option to improve RGB to YUV color conversion
 * hardcode keyboard shorcut names, GetKeyNameText does not work for all keys
 * raised default size limit from 8MB to 25MB
 * renamed "capture rectangle" to "capture region" in config UI
 * bunch of code cleanup, now doing single-TU build

##### 2023.09.21
 * predefined region capture sizes

##### 2023.09.16
 * check that WASAPI device timestamps are usable, otherwise fall back to stream position

##### 2022.11.06
 * remove notifications on start & stop of capture
 * remove Windows 10 version check on startup, code always assumes Windows 10
 * support for 10-bit HEVC encoding

##### 2021.12.21
 * allow to choose integrated vs discrete GPU to use for encoding
 * keep proper encoded video stream time when no new frames are captured

##### 2021.12.18
 * fixed wrong audio timestamps when encoding audio
 * fixed wrong d3d11 calls to copy texture when size is odd
 * fixed hanging when encoding audio & video with too many dropped frames

##### 2021.12.08
 * fixed compute shaders to work on older D3D11 hardware

##### 2021.12.05
 * allow to selected limited vs full range for YUV conversion

##### 2021.12.04
 * improved resizing and YUV conversion quality
 * improved performance for drawing background for rectangle selection
 * fix crash when child window is in foreground for window capture

##### 2021.10.17
 * allow to configure keyboad shortcuts

##### 2021.10.04
 * option to encode video with HEVC codec
 * option to encode audio with FLAC codec
 * allow limit file length or size
 * allow to choose output folder location
 * customize audio codec channels & samplerate

##### 2021.09.25
 * allow to capture fixed position rectangle area on screen
 * prevent config dialog to be open multiple times

##### 2021.09.20
 * added WASAPI loopback recording
 * audio is encoded using AAC codec
 * fix crash when capturing toolbar window

##### 2021.09.19
 * initial release
