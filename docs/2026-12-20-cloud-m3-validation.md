# M3 Reliable Desktop — Validation Report (Desktop)

**Date:** 20 December 2026
**Branch / worktree:** `feat/cloud-upload` in `C:\DEV\wcap2-cloud` (based on `release/3.4-beta` commit `6a8009b`; version unchanged at `3.4.0-beta2`)
**Build:** `build.cmd x64` (MSVC `/W3 /WX`, no warnings), final SHA-256 `5E1E9A7F21DC45CA6F44281AB5FCD5488C598B066477A06E6F56BFC053F6C6C5`
**Cloud staging:** `https://camstudio-cloud-staging.holy-tree-3583.workers.dev` (see cloud repo `docs/2026-12-20-cloud-m3-validation.md` for cloud-side evidence)

## 1. What changed

All new desktop behaviour is in `camstudio_cloud.h` with small hooks in `camstudio.c`:

- **Persistent job state** in `%LOCALAPPDATA%\CamStudio\cloud\`: `state.json` (current unfinished job) and `history.json` (last 20 finished videos with links/local path), written atomically via temp file + `MoveFileExW(MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH)`. Fields include job/video id, phase, local path, size, last-write time, duration, dimensions, title, description, visibility, allow-download, parts done/total, created-at, last error, share/embed URLs. **No tokens, credential blob or email are written.**
- **Resume protocol:** on launch (posted prompt after the window exists; no network at startup) or when opening the dialog, an unfinished job prompts **Resume upload / Discard**; nothing uploads until Resume. Resume verifies the local file exists with the same size + last-write time, calls `GET /api/desktop/uploads/:id`, trusts `uploaded_parts` from the server and uploads only missing parts. Parts remain idempotent. On `409 active_upload_exists` the worker fetches the active upload and adopts it only when size, normalised title and description match; otherwise it shows **Upload blocked** with a **Cancel other upload** action. Failed pre-create shows **Try again** (back to form); failed mid-upload shows **Resume upload / Discard** for the same video id; processing failure (`failed`/`rejected`/`deleting`) shows **Delete from cloud**; cancel shows **Try again**.
- **Close/exit prompts:** closing the cloud dialog keeps the upload running (only cancels an active sign-in). `WM_CLOSE` and tray Exit are intercepted while an upload worker is active: **Stay open** (default), **Exit and resume next launch** (persist paused state, stop worker without cancel, exit), **Cancel upload and exit** (best-effort `/cancel` with short timeouts, clear state, exit). `WM_QUERYENDSESSION` persists paused state/returns TRUE; `WM_ENDSESSION` exits through normal destroy. `Cloud__Shutdown` signals pause (not cancel), waits bounded 0.5–2 s per worker and leaves the lock/Winsock allocated if any worker is still alive so nothing is freed under a live thread.
- **Tray:** fixed menu gains **Upload latest recording…** (disabled while recording/CLI, when no latest normally saved recording exists and no active cloud job; enabled for an active/unfinished job to open its status view). Latest recording comes from the current session's normal save or, after restart, the newest `history.json` entry whose file still exists and matches size/mtime. Tooltip builder keeps Problem > Recording/Paused > Ready precedence and appends upload state only when Ready (` - Uploading N%`, ` - Making web copy`, ` - Uploaded`, ` - Upload failed`, ` - Upload paused`), truncated safely within 128 chars.
- **Account UI:** dialog shows signed-in email and live quota from `/api/desktop/me` (`N of 20 videos, X.X GB of 5 GB used`). **Sign out** revokes the desktop session server-side on a background thread, cancels any unfinished paused upload (after confirmation), deletes the Credential Manager target, clears memory tokens, paused job state, quota line and state file. Re-sign-in works without restart.
- **Failure/retry UX:** pre-create network/4xx errors keep form values and offer Try again; mid-upload errors persist failed state and offer Resume/Discard; processing failures offer Delete from cloud; cancelled uploads offer Try again. Refresh token rotation is serialised (`gCloudAuthLock`) because the upload worker and `/me` fetch can otherwise race on the single-use refresh token.
- **Dialog polish:** added Sign out, Resume upload, Discard, Try again / Cancel other upload controls; fixed bottom-row slots for every state; all controls created with accessible labels/static text; default pushbutton and focus updated per state; title edit limited to 120 chars and description to 2000 chars; Public requires the extra confirmation checkbox (enabled only when Public is selected). Summary stays six buttons (Open, Show in folder, Copy path, Upload…, Delete, Close) at `cx=412` DLU; summary layout unchanged (text-measured at current DPI).
- Cloud create API now honours `visibility` and `allow_download` (see cloud report). No CLI, capture, encoder, disk-guard, manifest or INI settings were changed; `Cloud__SetLatestRecording` is guarded to interactive normal saves.

## 2. Verification results

### A. Staging end-to-end (final x64 build)

- Seeded temporary staging test user/session; no email sent; refresh token written UTF-8 to Credential Manager.
- Recorded 4 s synthetic clip → **Recording Saved** summary → **Upload…** → signed in, quota displayed.
- Uploaded **unlisted**: progress → dialog closed while uploading → tray tooltip `CamStudio - Ready - Uploaded`; reopened via tray **Upload latest recording…** to Ready view.
- **Copy link** matched the staging `/v/<id>` URL; **Copy embed** copied our-domain iframe snippet. Share page `200` + `noindex` + title; embed `200` with `frame-ancestors *`; thumbnail proxy `200 image/jpeg`. `history.json` had 1 entry; `state.json` absent.
- **Delete from cloud** → share page `404`, history entry removed, dialog back to form.
- Second upload with **Public + confirmation + Allow viewers to download**: staging D1 `visibility=public, allow_download=1, status=ready`; share page `content="index,follow"` + `og:image` proxied thumbnail; `/download/<id>` `200 attachment video/mp4`; thumbnail `200`.
- Staging API checks: over-2 GiB `413`, over-60 min `413`, unauthenticated `401`, visibility/download flags reflected in create/status and defaults unlisted/off. All test rows/sessions/user/allowlist/videos deleted; public video deleted through `/cancel` (R2+Bunny cleanup). Cleanup check `users=0 videos=0 sessions=0`.

### B. Local Worker + test proxy (deterministic faults)

| Check | Result / evidence |
|---|---|
| State file written atomically; no secrets | `state.json` written after create/parts/failure; contains only job/file/metadata fields, no token or email |
| Launch Resume/Discard prompt; nothing uploads before Resume | prompt text shown with file/title; proxy log **0 requests** before choice; Resume while signed-out still **0 upload requests** |
| Manual-code desktop sign-in (local Worker) | one-time code accepted (lowercase/no-hyphen input), dialog `Signed in as admin@example.test`, quota line shown |
| Loopback desktop sign-in (local Worker) | authorize page → loopback callback `200 Signed in`; dialog `Signed in as admin@example.test`; both paths also worked earlier in M2 with same code path |
| Resume after restart / server resync | 4-part 50.8 MB synthetic: server had parts 1–2; `GET` listed `uploaded_parts`, only parts 3–4 `PUT`; forced-kill test with local state `parts_done=1` vs server `[1,2]` still uploaded only parts 3–4 |
| Dropped connection | 4 dropped `PUT parts/3` → clear interrupted message + Resume upload/Discard; state `phase=failed, parts_done=2`; restart resumed 3–4 then complete |
| 409 active upload matching | create `409` → desktop `GET` active, adopted, uploaded only parts 2–4 |
| 409 active upload mismatch | `Upload blocked…` + **Cancel other upload**; cancel `200`; other upload `404`; form prefilled |
| Pre-create failure → Try again | offline proxy → failed `Could not reach the cloud service…`, no state file; Try again returned to prefilled form |
| Processing failure → Delete from cloud | D1 forced `failed`; Resume showed `The web copy could not be made…` with only Delete from cloud / Close, `phase=failed_processing`; Delete `/cancel 200`, video removed |
| Token refresh concurrency | bug reproduced (refresh 200 then 401 reuse revocation); after single-flight lock, resumes show one refresh 200 and no revocation |
| Quota UI | 20 seeded videos → `409 quota_exceeded` message shown with Try again / Close, no state file |
| 2 GiB boundary | 2,147,483,649 bytes rejected before any network call (`larger than the 2 GB beta upload limit`); exact 2,147,483,648 bytes accepted by desktop and server (`201`, `total_parts=128`), dropped part 1 → interrupted state saved with size/total, Discard cancelled (`200`). Full 2 GiB transfer/processing not run (M5 pre-beta item) |
| Close dialog keeps upload running | closed dialog after part 1; parts 2–4 uploaded and complete attempted; no cancel call; tooltip updated to `Upload failed` (local Bunny limitation) |
| Close app prompt — Stay open | prompt text + progress 75%, 3 buttons; Stay open kept app/dialog alive and upload continued |
| Close app — Exit and resume next launch | exited ~2.2 s; `state.json phase=uploading, parts_done=2`; no `/cancel`; relaunch prompted Resume and uploaded only missing part(s) |
| Close app — Cancel upload and exit | exited ~3.2 s; `/cancel 200`; no state file; server upload `404`. Fixed in-flight 404-after-cancel writing failed state |
| Logoff simulation | `WM_QUERYENDSESSION` returned 1, then `WM_ENDSESSION` → exited ~2.1 s, paused state saved, no `/cancel` |
| Forced kill mid-upload | killed mid-part; state from last completed part persisted; relaunch prompt + Resume re-synced from server and completed |
| Upload while recording another clip | 2 s clip recorded while 4-part upload active; summary appeared normally with six buttons and `Cloud: Uploading 50%`; opening Upload… showed active upload status with Cancel upload / Close (one at a time); after Cancel summary/new clip intact |
| Sign-out | confirmation mentions unfinished upload; `/cancel 200`, `/revoke 200`; Credential Manager target removed, state cleared, unfinished upload `404`, dialog signed-out; re-sign-in in same process worked (loopback + manual) |
| Tray menu | no latest → `Upload latest recording…` disabled (`state=2`); with latest/history → opens form with title from latest clip or history fallback after restart (`m3-over-2gb`, `m3-exact-2gb`); tray pre-flight/report/diagnostics items still work |

### C. UI, scaling and keyboard

- Host display DPI reported by `GetDpiForWindow` is 216 (**225%**). Cloud dialog at 225%: `729x685` logical window, all visible controls inside bounds, no clipped labels; title/description edits, radios/checkboxes, consent text, bottom-row buttons fit.
- DPI-unaware compatibility run (effective **100%**): summary `704x271` with all six buttons inside (`Open`, `Show in folder`, `Copy path`, `Upload...`, `Delete`, `Close`); cloud dialog `769x632`, all visible controls inside (sign-in view at signed-out).
- Keyboard/tab test with UIA: tab order cycles Upload → Close → Sign out → Title → Description → selected visibility radio → Allow downloads → Upload (Public/Unlisted radio group behaves as one tab stop; disabled confirmation checkbox is skipped). Default button/focus moves to Upload on the form, Resume upload on paused/failed, Delete from cloud on processing failure; hidden controls are skipped.
- Public selection enables the confirmation checkbox; clicking Upload without confirmation shows `Tick the confirmation box before making this video public.`; switching back to Unlisted disables it again.
- Summary six-button row verified in interactive recordings with `Upload...` present; `Cloud:` summary line showed `Uploading N%`; partial/Complete/Cancelled lines implemented.

### D. Regression: CLI and C1–C7 smoke

| Check | Result |
|---|---|
| CLI exit 0 | `--mode monitor --duration 3 --audio off --minimize --output test-output\cli-exit0.mp4` → exit `0`, 227,579-byte MP4 + manifest `result: ok`, duration 3,017 ms, manifest SHA-256 matched actual; 7 connection samples: **0 TCP / 0 UDP**; no Recording Saved summary seen; cloud state dir not created |
| CLI exit 1 | `--bogus` → exit `1`, no cloud state dir |
| CLI exit 2 | Real disk-guard start refusal via INI `MinFreeSpaceMB` > free → exit `2`, stderr explains folder/free/required guard, no output file |
| CLI exit 3 | Real guard stop: set `MinFreeSpaceMB` 40 MB below free, recorded while a 96 MB filler dropped free space → exit `3` in 5.1 s, stderr low-space + guard stop messages, MP4 301,553 bytes finalized + manifest `result: ok` SHA matched; INI restored |
| C1 pre-flight | Tray **Pre-flight check…** opened `#32770 "Pre-flight check"` (22 controls incl. target/mode/Refresh/region/audio/disk/estimate); closed cleanly |
| C2 HUD | With `ShowRecordingHUD=1`, two `camstudio_hud_window_class` windows present during recording; 0 after stop; recording/summary/manifest normal; INI restored |
| C3 summary / C4 manifest | Summary appeared after every interactive stop with six buttons; manifest beside MP4, `result: ok`, SHA-256 matched (`certutil` equivalent computed via Get-FileHash) |
| C5 diagnostics | Tray **Create diagnostic report…** folder picker (custom `#32770`, folder edit + Create report here) → report folder with `README.txt`, `report.txt`, `settings.txt`, `system.txt`; no cloud state/credential names found in files; app stayed running |
| C6 disk guard | Real CLI start refusal exit 2 and guard stop exit 3 above (no test hooks used); default thresholds restored (INI backup restored) |
| C7 tooltip | Observed live tooltips: `CamStudio - Ready`, `CamStudio - Ready - Uploaded`, `CamStudio - Ready - Upload failed`, `Recording 00:00:02`, `Paused 00:00:02`, `Recording 00:00:05`, `Problem - recording did not start`. Recording/Paused/Problem states did not show upload suffix; upload suffix appeared only in Ready state |
| Protected state | `C:\DEV\wcap2` clean on `release/3.4-beta` `6a8009b`; no PR opened/changed; `C:\DEV\wcap2-35`, `wcap2-issue9*`, live camstudio.org untouched; version unchanged |

**Not rerun in full:** the complete historical C1–C7 scripted matrices and hardware/codec matrices from earlier milestones were not recreated; M3 re-exercised every named feature and the paths touched by the cloud hooks. Full 2 GiB transfer/processing is deferred to M5 as noted.

## 3. Test-harness notes (not shipped)

- Local tests used a temporary build pointed at `http://127.0.0.1:8788` (git-ignored Node logging/fault proxy forwarding to `wrangler dev` on 8787), then the origin was restored to staging and the final binary rebuilt.
- UI automation used PowerShell + user32 P/Invoke; tray tooltips/menu were driven via the hidden-icons overflow toolbar and `Shell_NotifyIconGetRect`/menu handles. Helpers and logs live in the cloud repo's git-ignored `test-assets/`.
- Cleanup: no `camstudio-x64.exe`, local Worker/proxy, Credential Manager target `CamStudioCloud/refresh`, `%LOCALAPPDATA%\CamStudio\cloud` or `test-output` left. Staging test data removed.

## 4. CI

GitHub Actions `build.yml` on `feat/cloud-upload` (x64 + arm64) passed: **run [50593975549](https://github.com/iamnickthegeek/camstudio/actions/runs/50593975549)** on commit `b2c3f90`. Only the existing Node 20 deprecation annotations appeared. No PR was opened; `release/3.4-beta`/PR #11 and all protected state were untouched.
