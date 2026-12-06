# CamStudio usability roadmap

**Status:** Draft for review
**Last updated:** 5 December 2026
**Applies to:** CamStudio 3.4-3.7 (provisional)
**Owner:** Nick
**Scope:** usability, reliability and accessibility of the desktop app

This document is deliberately non-AI and non-commercial. Captions, transcript
search, redaction, the enterprise CLI and monetisation are separate tracks.

## Purpose

This is the reference for what we are improving, in what order, and how we will
know it worked. It exists so that:

- the public roadmap on the website and the engineering work stay in step;
- a feature is not called "done" because it compiles;
- scope does not quietly grow into a full video editor;
- the reason for each release is written down before implementation starts.

The public summary at the end can be adapted for camstudio.org. The acceptance
criteria stay here.

## How to use this document

- Each release has a goal, a feature list, acceptance criteria and a test plan.
- A feature is only done when its acceptance criteria pass on the reference
  machine and, where available, one lower-end machine; if it is not available,
  the gap is stated in the release notes.
- Items may move between releases. The order of the themes should not.
- If a decision is not listed under "Decisions", it is not settled.

## Non-goals for this roadmap

- AI transcription, captions, transcript search, redaction or summaries.
- Enterprise CLI, fleet management, licensing or pricing.
- Cloud upload, accounts, telemetry or a subscription in the free app.
- A full non-linear video editor.
- Webcam picture-in-picture (revisit after 3.6).
- A standalone dark-mode project (handle through high contrast if needed).
- A settings-dialog redesign. Extend the current dialog for 3.4-3.7; a
  tabbed redesign is a separate future project.

## Principles

1. Reliability before features. A recording that works beats a feature that
   impresses.
2. One clear action per task. If a user has to read a manual to start
   recording, the UI has failed.
3. No new runtime dependencies. Keep the portable single exe and the existing
   Media Foundation and D3D11 stack.
4. No telemetry, no cloud, no account. Anything that would change this is a
   product decision, not a release detail.
5. Every new UI must work at 100-200% DPI and by keyboard.
6. Small, shippable releases. No big-bang rewrite.
7. Test on the reference machine and one lower-end/AMD machine. State what is
   untested rather than implying coverage.

## The problems we are solving

| User problem | What it sounds like | Release |
|---|---|---|
| "Did it record?" | Silent audio, wrong monitor, wrong window, disk full | 3.4 Confidence |
| "I have to set this up every time" | Same region, same audio, same folder, same name | 3.5 Repeatable |
| "I have to edit before I can share it" | Dead air at the start, a mistake in the middle, no cursor emphasis | 3.6 Presentable |
| "I cannot use this" | Tiny text at 4K, mouse-only controls, unlabeled buttons | 3.7 Accessible |

## Release overview

| Release | Theme | Goal | Status |
|---|---|---|---|
| 3.4 | Confidence | Know before, during and after the recording | Planned |
| 3.5 | Repeatable | The second recording takes one click, not five | Planned |
| 3.6 | Presentable | A file that is usable without another editor | Planned |
| 3.7 | Accessible | Works at high DPI, by keyboard and with a screen reader | Planned |

There are no dates or effort estimates attached to individual features. Order
is by dependency and user value. A release ships when its exit criteria are
met, not when a calendar says so.

---

## 3.4 Confidence

### Goal

The user knows the recording will work before starting, can see that it is
working, and gets a clear result afterwards.

This release also closes two known validation gaps: true disk-full behaviour
and a clear low-space path. Logoff and AMD remain test gaps until hardware or a
VM is available.

### Features

| ID | Feature | Priority | Risk | Notes |
|---|---|---|---|---|
| C1 | Pre-flight check panel | Must | Low | Target preview, audio meters, disk and time estimate, encoder, 5-second test |
| C2 | Recording HUD | Must | Low | Recording only; time, pause, levels, disk, stop/pause; excluded from capture |
| C3 | Post-recording summary | Must | Low | Duration, resolution, fps, audio, drops, size, next actions |
| C4 | JSON manifest and SHA-256 | Must | Low | Always written; stable schema beside the MP4 |
| C5 | Local crash-report bundle | Should | Low | Opt-in folder; no upload; no recording content |
| C6 | Disk guard and low-space warnings | Must | Low | Pre-flight refusal, in-recording warning, clean stop |
| C7 | Tray health tooltip | Could | Low | Ready, recording, paused, problem |

Risk is delivery risk, not user risk.

### Acceptance criteria

**C1 - Pre-flight check**

- One panel shows the exact target (monitor, window or region), microphone and
  system-audio levels, free disk space, estimated recording time at the current
  settings, and the chosen encoder.
- A first-time user can start a correct recording in under 60 seconds using
  only this panel.
- A 5-second test produces a playable file and confirms that audio was
  captured.
- A wrong target or silent microphone can be fixed in the panel without
  restarting the app or losing settings.

**C2 - Recording HUD**

- Visible on the recorded monitor within 1 second of the recording starting.
- Only visible while recording; no idle HUD.
- Never appears in the output. Use display-affinity exclusion, not a crop.
- Shows elapsed time, paused state, microphone and system levels, and free
  space.
- Pause, resume and stop work from the HUD. The HUD is click-through outside
  its controls.
- Causes no more than a 1% frame-rate loss at 1080p60 on the reference machine.
- Status: passed on the reference machine, 30 November 2026. See
  `docs/2026-11-30-c2-validation.md` for the test table, screenshots and
  performance runs. The HUD appeared 69-110 ms after the hotkey, was absent at
  idle and after stop, and both windows reported display affinity `0x11`.
  Monitor, window and region recordings had no HUD in extracted frames while a
  test build without exclusion showed it. Pause/resume/stop worked from the
  card and clicks outside the controls passed through. Free space matched the
  output folder and C6 still warned and stopped. Three paired 1080p60 runs
  changed the frame count by at most -0.40% with 0 dropped frames. 100/150/200%
  and the host's 225% had no clipped text, high contrast and CLI exit codes
  0/1/2/3 passed, and there were no new network calls. If the OS cannot exclude
  the HUD it is suppressed, so the HUD requires Windows 10 2004 or later. The
  rest of 3.4 remains open.

**C3 - Post-recording summary**

- Appears within 2 seconds of a normal stop.
- Values match the file: duration, resolution, frame rate, codec, audio
  sources, dropped frames, dropped audio, size.
- Actions: Open, Show in folder, Copy path, Delete. Trim appears here once 3.6
  lands.
- Never blocks a CLI one-shot or a headless run.
- Status: passed on the reference machine, 30 November 2026. See
  `docs/2026-11-30-c3-c4-validation.md` for the test table and screenshots.
  The summary appeared 0.38-1.14 s after stop; all four actions were present,
  Copy path and confirmed Delete were exercised, and Open/Show in folder use the
  existing shell helpers; a CLI one-shot showed no summary; 8 s video-only and
  5-minute 1080p60 mic+system runs were recorded.

**C4 - JSON manifest**

- Always written; no opt-in.
- Valid JSON with a schema version and stable field names.
- Contains output path, SHA-256, start and end timestamps, duration, the
  settings that were actually used, and the result.
- Written atomically. If the manifest cannot be written, the recording still
  saves and the summary says so.
- The hash matches `certutil -hashfile <file> SHA256`.
- Status: passed on the reference machine, 30 November 2026. See
  `docs/2026-11-30-c3-c4-validation.md` for the test table and evidence. The
  manifest parsed with `ConvertFrom-Json`; SHA-256 and size matched `certutil`
  and `ffprobe`; frames matched the packet count; a forced write failure kept
  the recording, warned quietly and left the CLI exit code at 0; recovered
  files get a `recovered` manifest. Schema: `docs/recording-manifest.md`.

**C5 - Crash-report bundle**

- Contains no video, audio, transcript or manifest content.
- Contains app version, Windows build, GPU and driver, relevant settings with
  paths optional, and the last few megabytes of diagnostics.
- The user chooses the folder. Nothing is uploaded.
- Typically under 10 MB in the normal case.
- Status: passed on the reference machine, 30 November 2026. See
  `docs/2026-11-30-c5-validation.md` for the bundle layout, redaction rules,
  test table, size measurements and screenshots. **Create diagnostic report...**
  in the tray menu builds a chosen folder with a readable summary, settings,
  system/GPU/driver details and the capped tail of the opt-in diagnostics. It
  contains no recording content, is disabled while recording, redacts paths by
  default with an explicit opt-in checkbox, writes atomically, never overwrites
  and uploads nothing. The rest of 3.4 remains open.

**C6 - Disk guard**

- The pre-flight refuses to start below the configured free-space guard with a
  clear message and a suggested action.
- During recording, low space produces a visible warning before the guard is
  reached.
- At the guard, recording stops cleanly and the file remains playable.
- A true disk-full test is added to the validation matrix.
- Status: passed on the reference machine, 30 November 2026. See
  `docs/2026-11-30-c6-validation.md` for the thresholds, test table and
  screenshots. The start refusal shows the folder, free space, guard and an
  action; the default warning is 1024 MB for a 512 MB guard; a real 7.5 GB
  scratch volume produced the warning, a guard stop that finalized a playable
  MP4 with a matching manifest hash, and a guard-off true disk-full that kept a
  playable `.tmp` without hanging. A 504 MB free-space guard stop still
  finalized. The tray balloon was posted but Windows did not render it on this
  machine; the tray tooltip and title carried the warning and were captured.
  The rest of 3.4 remains open.

**C7 - Tray health**

- Tooltip states: Ready, Recording 00:12:34, Paused, Problem.
- No new notification spam.
- Status: passed on the reference machine, 5 December 2026. See
  `docs/2026-12-05-c7-validation.md` for the state table, problem triggers, C6
  interaction, test table and evidence. One builder produces
  `CamStudio - Ready`, `Recording 00:12:34`, `Paused 00:12:34` and
  `Problem - <reason>`; the clock is the C2 active timeline with pauses
  excluded, refreshed by a 1-second timer only while recording and not paused.
  Start, pause, resume, stop, low-space warning/clear and the problem states
  update immediately, with no new balloon, second icon or network call. Start
  failure, write failure/encoder timeout, manifest failure and a C6 guard stop
  set the problem state, which clears on the next successful start or a
  restart. The rest of 3.4 remains open.

### Test plan

- First-run task with 5-8 users: start a recording with correct audio and the
  intended target. Measure time and silent-audio rate.
- 1080p60, 5-minute soak with microphone and system audio. No new drops.
- 1-hour soak to check HUD cost and manifest accuracy.
- Low-space and true disk-full simulation.
- HUD exclusion: record a window and a monitor, confirm the HUD is absent.
- Manifest hash compared with `certutil`.
- CLI smoke test: existing flags and exit codes still behave.

### Out of scope

Trim, presets, window picker, accessibility overhaul.

---

## 3.5 Repeatable

### Goal

The second recording takes one click, not five.

### Features

| ID | Feature | Priority | Risk | Notes |
|---|---|---|---|---|
| R1 | Workflow presets | Must | Low | Lecture, Demo, Support clip, Bug report |
| R2 | Last region and region picker | Must | Low | Restore, preview, snap to window |
| R3 | Window picker | Must | Low | Titles, icons, process, search |
| R4 | Naming template and collisions | Must | Low | Tokens, sanitising, -2 suffix |
| R5 | Screenshot hotkey | Should | Low | PNG, clipboard, current target |
| R6 | Chapter hotkey | Should | Low | Marker during recording; chapters.txt |
| R7 | Timestamp overlay | Should | Low | Optional; date/time burned in |
| R8 | Settings export and import | Could | Low | One portable profile file |
| R9 | First-run wizard | Could | Low | Three steps; can be skipped |

R1 sits on top of the existing Performance/Balanced/Quality presets. It does
not replace them.

### Settings approach

Extend the current Settings dialog in place for 3.4-3.7. New controls must meet
the 3.7 DPI and keyboard criteria. Do not redesign the dialog in this roadmap;
a tabbed layout is a separate future project.

### Acceptance criteria

**R1 - Workflow presets**

- Each preset sets a documented combination of frame rate, codec, audio
  sources, capture mode and limits.
- Applying a preset over manual changes shows what will change and asks for
  confirmation.
- Presets can be duplicated and edited.
- The existing quality presets still work.

**R2 - Last region**

- Restores the last region exactly when the monitor layout is unchanged.
- If a monitor has been removed or moved, explains why and asks for a new
  region instead of recording the wrong area.
- Shows a preview of the area before recording.
- Can snap to a window's bounds.

**R3 - Window picker**

- Lists top-level, capturable windows with title, icon and process name.
- Search or filter by title or process.
- Excludes tool windows, own windows and windows excluded from capture.
- Can capture a window that is not in the foreground.

**R4 - Naming**

- Documented tokens such as date, time, mode, target and a user label.
- Invalid filename characters are sanitised.
- Collisions add -2, -3 and so on; nothing is overwritten silently.
- The resulting filename is previewed before saving.
- Long paths are handled.

**R5 - Screenshot**

- Matches the current target: monitor, window or region.
- Saved as PNG beside the recording or in a chosen folder.
- Copied to the clipboard.
- Does not start or disturb a recording.

**R6 - Chapters**

- A hotkey adds a marker with a timestamp during recording.
- Markers are exported as `chapters.txt` beside the video.
- Adding a marker does not drop a frame.
- The file format is documented and stable.

**R7 - Timestamp overlay**

- Optional, with position, size and format.
- Burned into the video on encode.
- Does not breach the performance budget.
- Off by default; available in the Bug report and compliance-style presets.

**R8 - Settings export/import**

- Exports to one file and imports with validation.
- Reports differences before applying.
- Contains no secrets or machine-specific paths unless the user includes them.

**R9 - First-run wizard**

- Three steps: choose a target, check audio, record a short test.
- Can be skipped and reopened from Settings.
- Does not appear in CLI or headless runs.

### Test plan

- 5-8 users record the same task twice: once without presets and memory, once
  with. Measure setup time and wrong-target rate.
- Monitor layout change: unplug a display, restart, confirm a safe prompt.
- Window picker with a non-foreground window and a tool window.
- 50 recordings with the naming template; no overwrite, no invalid path.
- Screenshot and chapter marker during a 1080p60 recording; no dropped frames.
- Settings round-trip between two machines.

### Out of scope

Trim, blur, cursor effects, watermark.

---

## 3.6 Presentable

### Goal

The saved file is usable without opening another application.

### Features

| ID | Feature | Priority | Risk | Notes |
|---|---|---|---|---|
| P1 | Trim start and end | Must | Medium | Preview; fast keyframe default; accurate re-encode opt-in |
| P2 | Cut segments | Should | Medium | Remove a mistake in the middle |
| P3 | Export selection or short clip | Should | Low | MP4 first; GIF optional |
| P4 | Cursor highlight and click pulse | Should | Medium | Visible ring and click feedback |
| P5 | Manual blur or mask regions | Should | Medium | Post-record; draw, preview, apply; user-verified |
| P6 | Watermark or logo overlay | Could | Low | Text or image; position and opacity |
| P7 | Audio balance controls | Could | Low | Microphone and system gain in the HUD |

P1 is the foundation for P2 and P3. Do not build three separate export paths.

### Acceptance criteria

**P1 - Trim start and end**

- Preview shows the in and out points.
- Fast keyframe mode is the default; accurate re-encode is opt-in.
- Fast mode cuts at the nearest keyframe and states the maximum offset.
- Accurate mode re-encodes and states the expected time.
- The original is preserved by default; overwrite requires confirmation.
- Audio and video stay in sync. Fast mode documents the maximum cut offset;
  accurate mode introduces no new offset.

**P2 - Cut segments**

- One or more segments can be removed after preview.
- The output keeps sync and the original is preserved.
- The cut list can be reviewed before export.

**P3 - Export selection**

- Exports the selection as MP4 with a size or quality target.
- Optional GIF export, clearly marked as larger and lower quality.
- Progress and cancel; no partial file left as a normal save.

**P4 - Cursor highlight**

- Ring and click pulse, with colour and size options.
- Visible on light and dark content.
- Can be disabled completely.
- Measured cost stays inside the performance budget.
- Off by default; on in the Demo preset.

**P5 - Manual blur**

- Post-record only; no live blur in this release.
- Draw, move and resize one or more regions.
- Preview shows exactly what will be saved.
- Applied before encode or on export, not as a cosmetic overlay that can be
  removed later.
- Saved file is blurred; original is preserved.
- A short warning tells the user to check the result before sharing.

**P6 - Watermark**

- Text or image, with position, scale and opacity.
- Preview before encode.
- Can be disabled.

**P7 - Audio balance**

- Microphone and system gain visible and adjustable in the HUD.
- Mute toggles per source.
- No clipping introduced.

### Test plan

- Trim a 10-minute 1080p60 recording in both modes; verify sync and offset.
- Cut a middle segment; verify sync and duration.
- Export a 15-second clip; play on Windows, a browser and a phone.
- Cursor highlight on a light document, a dark IDE and a video; measure frame
  rate.
- Blur a name and an account number; verify the saved file, not just the
  preview.
- Watermark at 1080p and 4K; check readability.
- 1-hour recording trim; verify memory and disk behaviour.

### Out of scope

A timeline editor, transitions, multi-track audio, colour correction, captions.

---

## 3.7 Accessible

### Goal

The app is usable at high DPI, by keyboard and with a screen reader.

This release is also the natural non-AI accessibility deliverable if an
accessibility grant is pursued. It does not depend on captions.

### Features

| ID | Feature | Priority | Risk | Notes |
|---|---|---|---|---|
| A1 | Per-monitor DPI and UI scaling | Must | Low | 100-200% at 1080p and 4K |
| A2 | Keyboard-only operation | Must | Low | Tab order, focus, Esc/Enter |
| A3 | Screen-reader names and roles | Must | Low | Narrator first |
| A4 | High-contrast support | Should | Low | Respect the system setting |
| A5 | String externalisation | Should | Low | Translation-ready resources |
| A6 | Reduced motion | Could | Low | Countdown and HUD |

### Acceptance criteria

**A1 - DPI and scaling**

- At 100%, 150% and 200% on 1080p and 4K, no text is clipped or overlapping.
- Every dialog fits on screen at 200%.
- The HUD scales with the monitor and stays on the recorded monitor.

**A2 - Keyboard**

- Every action is reachable without a mouse.
- Tab order follows the visual order.
- Focus is always visible.
- Esc and Enter behave consistently across dialogs.
- Hotkeys do not conflict with the new controls.

**A3 - Screen reader**

- Narrator reads the name, role and state of every control.
- No unlabeled buttons or icon-only controls.
- Errors and warnings are announced, not only drawn.

**A4 - High contrast**

- Follows the Windows high-contrast setting.
- No hard-coded colours that fail contrast in that mode.
- The HUD remains legible.

**A5 - Strings**

- All user-facing strings live in resources.
- No concatenated sentences that cannot be translated.
- A documented process for adding a language.

**A6 - Reduced motion**

- The countdown and HUD respect the system reduced-motion setting.
- No essential information is conveyed only by animation.

### Test plan

- 4K at 200% with the settings dialog, pre-flight panel and HUD.
- Keyboard-only run: start, pause, stop, open settings, change a setting, save.
- Narrator pass over every dialog.
- High-contrast pass.
- 3-5 users including at least one keyboard-only or screen-reader user.
- No regressions in the 3.4-3.6 test matrix.

### Out of scope

Localisation into specific languages (groundwork only), captions, a full theme
system.

---

## Cross-cutting requirements

These apply to every release.

### Performance

- HUD and pre-flight: no more than 1% frame-rate loss at 1080p60.
- Cursor highlight and overlays: measured and documented; no new drops in the
  5-minute soak.
- Trim and export: progress, cancel, and a realistic time estimate.

### Privacy

- No new network calls. Verify with a network monitor on a clean run.
- Manifests, screenshots, chapters and crash bundles stay local.
- Crash bundles are opt-in and contain no recording content.
- Blur is manual and previewed; the documentation says to check the result.

### Compatibility

- Windows 10 1903 or later, x64; arm64 must still compile.
- Reference machine: Intel UHD 630 + GTX 1650, 3840x2160@60.
- One lower-end or AMD machine for each release, or an explicit "untested"
  note.
- 1080p60 is the performance target; 4K is best-effort.

### File safety

- Atomic writes where a file is created.
- Never overwrite the original recording without confirmation.
- A failed manifest, screenshot or chapter export must not fail the recording.
- Recovery scan and `.tmp.mp4` handling still work.

### Documentation

- README feature list updated.
- CHANGELOG entry for each release.
- In-app help or tooltip for every new control.
- Known limitations stated, not implied away.

### No regressions

- CLI flags and exit codes 0/1/2/3.
- `--mode`, `--duration`, `--output`, `--audio`, `--system-audio`, `--mic`,
  `--minimize`.
- Single-instance behaviour for the tray app.
- Portable INI beside the exe.

## Definition of done

A release is done when:

- every Must item passes its acceptance criteria;
- the x64 build is clean and the arm64 build compiles;
- a 5-minute 1080p60 soak passes, plus a 1-hour soak for 3.4 and 3.6;
- the CLI smoke test passes;
- the recovery scan passes;
- the README, CHANGELOG and in-app help are updated;
- Narrator and keyboard checks pass for any new UI;
- a network monitor shows no new calls;
- the reference machine and one lower-end/AMD machine are tested, or the gap is
  stated in the release notes.

## Evidence and pilot

No telemetry. Evidence comes from internal tests and a small consented pilot.

| Release | Participants | Tasks | Measures |
|---|---|---|---|
| 3.4 | 5-8 | First run; three real recordings | Time to start, silent-audio rate, wrong-target rate, summary accuracy |
| 3.5 | 5-8 | Same task twice, with and without presets | Setup time, wrong-target rate, keystrokes |
| 3.6 | 5-8 | Trim, cut, export, cursor, blur | Time to a shareable file, correction time, task completion |
| 3.7 | 3-5, including assistive tech | Keyboard-only and Narrator runs | Task completion, blockers, SUS or UMUX-Lite |

Support tickets and GitHub issues are reviewed before and after each release.
They are not a substitute for the task tests.

## Risks and mitigations

| Risk | Mitigation |
|---|---|
| Raw Win32 UI work takes longer than expected | Keep dialogs small, reuse controls, prototype the HUD and pre-flight first |
| HUD or overlays cost frame rate | Measure early; allow disable; keep the render path out of the encoder |
| Trim re-encode is slow on long recordings | Fast keyframe mode by default; accurate mode opt-in with an estimate |
| Manual blur creates false confidence | Preview, warning, documentation; never call it automatic redaction |
| Cursor highlight distracts | Off by default; on only in the Demo preset |
| Accessibility exposes deep dialog problems | Budget for it; test with Narrator early, not at the end |
| Scope creep into a full editor | Non-goals and release gates; defer to a future document |
| CLI regression from UI changes | Keep the CLI smoke test in the release checklist |
| AMD and logoff remain untested | State it; add hardware or a VM when available |

## Dependencies and sequencing

- C4 (manifest) before P1/P3 and before any future transcript or CLI work.
- C1 (pre-flight) before R1/R3, because both need device and target
  enumeration.
- C2 (HUD) before P4/P6, because overlays share the exclusion and per-monitor
  logic.
- A1 (DPI) before the new 3.6 dialogs, so they are built correctly once.
- R6 (chapters) before any future chapter or transcript search work.
- C3 (summary) is the natural home for the Trim action in 3.6.

## Decisions

### Resolved

| Decision | Resolution |
|---|---|
| Trim default | Fast keyframe cut is the default. Accurate re-encode is opt-in. |
| HUD | Visible only while recording, on the recorded monitor. It can be hidden. |
| Manifest | Always written. It is small and is the foundation for later work. |
| Settings dialog | Extend the current dialog for 3.4-3.7. A tabbed redesign is a separate future project, not part of this roadmap. |
| Blur | Post-record only in this release. No live blur. |
| Crash bundle | A folder is the deliverable. No zip compressor, no upload and no automatic crash handler in this slice. |

### Still open

1. Presets: per-user, per-machine, or stored in the portable INI?
2. Cursor highlight: live or post? (Recommendation: live, measured.)
3. Screenshot: PNG only, or PNG and JPG?
4. Localisation: which languages, and is string externalisation funded in 3.7
   or later?

## Public summary for the website

CamStudio 3.4-3.7 is a usability programme, not a feature race. 3.4 makes
recording trustworthy: a pre-flight check, a recording HUD, a clear
post-recording summary and a machine-readable manifest. 3.5 makes repeat
recordings one click. 3.6 makes the saved file presentable without an editor:
trim, short clips, cursor emphasis and manual blur. 3.7 makes the app usable at
high DPI, by keyboard and with a screen reader. No cloud, no account, no
telemetry, and the portable single exe stays.

## How to change this document

- Open an issue or a pull request against this file.
- Do not change a release's scope silently. Move the item and say why.
- Update the status and the document history.
- Keep the public summary and the detailed sections consistent.

## Document history

- 29 November 2026: first draft, for review before implementation.
- 29 November 2026: removed per-feature effort estimates and release windows;
  releases are now gated by exit criteria.
- 29 November 2026: resolved the five blocking decisions; the Settings dialog
  is extended, not redesigned, in this roadmap.
- 30 November 2026: C3 (post-recording summary) and C4 (JSON manifest) passed
  their acceptance criteria on the reference machine; the rest of 3.4 remains
  open.
- 30 November 2026: C6 (disk guard and low-space warnings) passed its acceptance
  criteria on the reference machine, including a true disk-full test on a
  disposable USB volume; the rest of 3.4 remains open.
- 30 November 2026: C2 (recording HUD) passed its acceptance criteria on the
  reference machine, including display-affinity exclusion from monitor, window
  and region captures, click-through, 69-110 ms appearance and three paired
  1080p60 performance runs; the rest of 3.4 remains open.
- 30 November 2026: C5 (local diagnostic report) passed its acceptance criteria
  on the reference machine: a tray-created folder with app, Windows, GPU/driver
  and settings details plus the capped tail of opt-in diagnostics, no recording
  content, paths redacted by default, atomic and local only; the rest of 3.4
  remains open.
- 5 December 2026: C7 (tray health tooltip) passed its acceptance criteria on the
  reference machine: one tooltip builder with Ready, Recording and Paused
  elapsed time and problem states, the same pause-excluded clock as the C2 HUD,
  a 1-second timer only while recording, and no new balloons or network calls;
  the rest of 3.4 remains open.
- 6 December 2026: CamStudio 3.4.0 beta 1 was cut from `release/3.4-beta` for
  testing; 3.3.0 remains the stable download. C1 remains not done until the
  first-time-user pilot is run with the beta testers.
