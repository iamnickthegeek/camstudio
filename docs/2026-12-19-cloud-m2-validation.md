# M2 Private Vertical Slice — Validation Report

**Date:** 19 December 2026
**Status:** Code complete and verified on local + staging; CI x64 + arm64 passed on the pushed `feat/cloud-upload` branch. Waiting on Nick's beta admin email to enable real sign-in on `share.camstudio.org` staging.
**Cloud staging:** `https://camstudio-cloud-staging.holy-tree-3583.workers.dev`
**Desktop branch/worktree:** `feat/cloud-upload` in `C:\DEV\wcap2-cloud` (based on `release/3.4-beta` commit `6a8009b`; no version bump)

## 1. What was delivered

### Cloud service (`C:\DEV\camstudio-cloud`)

- Real D1 schema and migration `migrations/0002_m2_schema.sql`: Better Auth tables, allowlist, videos, upload sessions/parts, desktop sessions/access tokens, audit log, retention/throttle tables. M1 proof tables removed.
- Better Auth 1.7 native D1 magic-link sign-in, send-only Resend key restricted to `cloudmail.camstudio.org`, per-email request throttle, allowlist-only sign-up (enforced in both the sign-in form and the auth database hook).
- Admin allowlist page (`/admin`): add tester + send invite, revoke tester (disables sessions and desktop tokens).
- Owner dashboard (`/app`, `/app/videos/:id`): list videos, quota, edit title/description, unlisted/public with explicit confirmation, allow-download toggle, delete video.
- Desktop PKCE sign-in layer:
  - `GET/POST /desktop/authorize` (browser sign-in step, loopback + 10-minute manual code)
  - `POST /api/desktop/auth/token`, `/refresh` (rotating refresh tokens + reuse revocation), `/revoke`
- Desktop upload API: create (limits, 5 GiB / 20-video quota guard, one active upload), resumable 16 MiB parts to R2 EU, complete, status, cancel; ownership and token checks on every route.
- Private R2 originals in the EU bucket, handed to Bunny via a 15-minute signed GET; the Bunny copy is renamed from the internal unique title to the user-visible title once ready.
- Share/embed pages on our domain with signed Bunny playback; `/thumbnail/:id` proxy solves the hotlink-protection finding from M1; `/download/:id` only when the owner enables downloads and the video is ready.
- Security headers/CSP: owner and share pages refuse framing, embed page allows framing and only loads the Bunny player, no inline scripts, no-store on private pages, `noindex` on staging/unlisted pages.

### Desktop (`C:\DEV\wcap2-cloud`, branch `feat/cloud-upload`)

- New `camstudio_cloud.h` module (no new third-party libraries; WinHTTP, Credential Manager, BCrypt, Winsock loopback).
- Summary window now has an **Upload...** button; six-button row layout updated at 100%/200% basis; optional `Cloud:` status line added to the summary text.
- Cloud dialog:
  - signed-out state: **Sign in with browser** (PKCE loopback listener) and **Use code** fallback for a code shown when the email is opened on another device
  - signed-in state: title prefilled from the recording name, optional description, Unlisted default / Public with required confirmation, allow downloads off, plain consent note
  - background single upload thread, progress per part, processing poll, Cancel upload, Ready link with Copy link / Copy embed / Open page / Delete from cloud
  - closing the dialog leaves an upload running; failure state offers cleanup/try again
- Refresh token is stored as a UTF-8 generic credential under `CamStudioCloud/refresh` in Windows Credential Manager; access token stays in memory; no cloud keys in the INI.
- `Cloud__Init` is skipped for CLI one-shots; no tray/CLI/menu changes were made in M2 (tray integration is M3).
- Temporary 127.0.0.1 HTTP exception exists only so local staging can be tested against a local Worker; all non-loopback origins must be HTTPS.

## 2. Verification results

### Cloud API/flow on staging (`scripts/m2-staging-e2e.mjs`)

All checks in [`docs/m2-staging-e2e-results.json`](m2-staging-e2e-results.json) passed, including:

- signed-in desktop `/api/desktop/me` works
- unauthenticated upload create is 401
- declared over 2 GiB is 413 (`file_too_large`); over 60 minutes is 413 (`duration_too_long`)
- create upload returns 201; a second active upload is 409 (`active_upload_exists`)
- upload part 1, re-upload part 1 idempotently, status lists part `[1]`
- complete → Bunny processing → **ready** (8 s 1080p, H.264 renditions 240p–1080p)
- share page 200 with `noindex`; embed page 200 with `frame-ancestors *` and a signed Bunny player URL returning 200
- thumbnail proxy returns an image (`image/jpeg`)
- download blocked while toggle off (404)
- quota shows 1 video / exact file size, then back to zero after delete
- Bunny copy renamed to the public title
- delete → share/embed/status 404, Bunny copy deleted, R2 original deleted, quota zero

### Local cloud tests

- Magic-link request + verification through Better Auth on local D1; session cookie; `/app` 200; `/admin` 200 for the admin email.
- Non-admin tester: invited by admin (invite email logged locally), signed in via magic link, `/app` 200 without admin link, `/admin` 403.
- Admin revoke: tester session immediately redirected to sign-in.
- Desktop PKCE: loopback code exchange 200; manual code exchange 200 (lower-case/no-hyphen input accepted); refresh rotation returns new tokens; reusing the old refresh token returns 401 and revokes the rotated access token.
- Upload create/part/conflict/status/cancel; local R2 complete; cleanup on cancel; `/v`, `/embed`, download and 404-after-delete checks. (Local R2 cannot be fetched by remote Bunny, so full processing was verified on staging instead.)

### Real desktop app on staging

Built `camstudio-x64.exe` in `C:\DEV\wcap2-cloud` (`build.cmd x64`, no warnings). With the staging test credential loaded from Credential Manager:

1. Recorded a short synthetic screen clip with the non-conflicting test hotkeys (`Ctrl+Alt+F9`).
2. **Recording Saved** summary showed the new **Upload...** button.
3. Cloud dialog opened showing **Signed in as m2-e2e@example.test**; title prefilled `20261219_131052`.
4. Clicked **Upload**: `Uploading 100% (part 1 of 1)` → `Making the web copy...` → **Ready to share** with `https://camstudio-cloud-staging.holy-tree-3583.workers.dev/v/a4582c456489a83324998234c1fb2cfe`.
5. Summary updated to `Cloud: Ready - open Upload... to copy the link`.
6. **Copy link** matched the link; **Copy embed** produced our-domain iframe code.
7. Share page 200 with noindex, thumbnail proxy 200 (`image/jpeg`), then **Delete from cloud** → dialog returned to signed-in upload state and share page returned 404.

### Desktop sign-in paths (local Worker, temporary local-origin build; origin reverted afterwards)

- Loopback path: browser authorize page produced a loopback callback; simulated browser GET of that callback returned 200 "Signed in" and the dialog changed to **Signed in as admin@example.test**.
- Manual code path: code typed into the dialog was accepted; Worker logged `POST /api/desktop/auth/token 200 OK`; dialog changed to **Signed in as admin@example.test**.
- Credential Manager: seeded UTF-8 `CamStudioCloud/refresh` credential was read at app startup and refreshed through `/api/desktop/auth/refresh` to upload successfully on staging. (`cmdkey` initially stored UTF-16 and was rejected; the app itself writes/reads UTF-8.)

### Regression smoke

- CLI one-shot after the final build: `--mode monitor --duration 3 --audio off --minimize --output test-output\cli-regression.mp4` exited **0**, wrote a 170,921-byte MP4 and a manifest with `result: "ok"` (duration 3,017 ms). Cloud init is skipped in CLI mode; no summary was shown.
- No changes to `main` (3.3.0), `release/3.4-beta`, PR #11, the 3.5 worktree, or the live camstudio.org website. `C:\DEV\wcap2` status clean.
- Full C1–C7 desktop regression suite was not re-run in M2; M3 is the right point for the full matrix. The staging test user, allowlist row, sessions and audit entries were deleted after verification.
- CI: GitHub Actions `build` workflow run [50491968501](https://github.com/iamnickthegeek/camstudio/actions/runs/50491968501) on commit `202c5b1` passed both **x64** and **arm64**; after adding shutdown/worker-handle hardening (`3d0438a`), run [50556416663](https://github.com/iamnickthegeek/camstudio/actions/runs/50556416663) passed both again. The branch is on `origin/feat/cloud-upload`; no PR was opened and `release/3.4-beta`/PR #11 were not touched. Only the existing Node 20 deprecation annotations appeared.
- Shutdown hardening: if a network call is still inside a worker at app exit, `Cloud__Shutdown` leaves the lock/socket state allocated and lets process exit reclaim it instead of deleting it under a live thread; completed worker handles are closed before the next upload.

## 3. Findings and items carried forward

- **R2/S3 listing is eventually consistent.** The E2E check needed a short retry window after delete; direct state was already gone. Not a product bug.
- **Bunny fetch-by-URL has no GUID in its response.** GUID discovery by unique internal title + rename works (verified on staging); keep that pattern in M3.
- **Thumbnail hotlink protection is solved by the Worker proxy.** The public page uses `/thumbnail/:id`; no raw Bunny thumbnail URL is exposed in social metadata.
- **M3 still to do:** persistent upload state file + resume prompt/retry after restart, close/exit prompts, tray menu/tooltip integration, sign-out UI, DPI polish, full C1–C7 regression and full 2 GB upload test. M2 keeps job state in memory; closing CamStudio during an upload cancels best-effort via shutdown.
- **M4 still to do:** public indexing/sitemap, retention/inactivity cron and emails, account delete, publish/unpublish indexing rules beyond basic `index`/`noindex`, admin audit viewer, cleanup of stale `deleting` rows.
- **Staging admin not configured yet.** `ADMIN_EMAILS` is empty on staging. Provide the email Nick wants to use for the beta owner account, set it in `wrangler.jsonc`, redeploy, and Nick can sign in at `/sign-in` to invite testers. The `share.camstudio.org` custom domain and staging→production cutover remain in M4/M5.
- **Service name** is still the working label “CamStudio Cloud”.

## 4. Commands and evidence

```powershell
# Cloud repo
npm run typecheck
npm run deploy:staging
node scripts/m2-staging-e2e.mjs        # needs seeded staging test token, then clean up

# Desktop worktree
cd C:\DEV\wcap2-cloud
build.cmd x64
```

Evidence files: [`m2-staging-e2e-results.json`](m2-staging-e2e-results.json), [`m2-staging-e2e.log`](m2-staging-e2e.log).
Test scripts live in the cloud repo: `scripts/m2-staging-e2e.mjs`, `scripts/m1-proof.mjs`, `scripts/m1-browser-check.mjs`, `scripts/make-synthetic-videos.ps1`.
