# Validation gaps: logoff, true disk-full, AMD

**Date:** 27 November 2026
**Status:** plans only. None of these were run on this machine.

The test machine is Intel UHD 630 + GTX 1650, one interactive Windows session.
The agent session ends when that session logs off, so logoff cannot be tested
from inside it. True disk-full needs a volume that can be filled, which needs
admin rights or a spare volume. No AMD hardware is available.

For any of these tests, set `WriteDiagnostics=1` in the test INI so the trace
and `.diag.txt` are written (they are off by default now). The CLI one-shot can
run alongside the tray app, which makes scripted tests easier.

## 1. Windows logoff

**What is untested:** `WM_QUERYENDSESSION` / `WM_ENDSESSION` are not handled.
The protection is fragmented MP4 plus the startup recovery scan: the file should
play up to its last complete fragment and be renamed on the next launch.

**Plan (VM preferred):**

1. Windows 10/11 VM (Hyper-V, VMware or VirtualBox) with a 1920×1080 display.
   Take a clean snapshot.
2. Install the test build, set `OutputFolder` to a folder that survives the
   logoff (a normal local folder or a shared folder), `FragmentedOutput=1`,
   `WriteDiagnostics=1`.
3. Start a 60 s recording (tray app + hotkey, or a CLI one-shot) and confirm
   `recording.started` and a growing `.tmp.mp4`.
4. Log off the test account (`shutdown /l` or the Start menu) at about 20 s.
   Do not close CamStudio first and do not stop the recording.
5. Log back in. Expected:
   - the unfinished file is renamed to `.mp4` (or `-recovered-N.mp4`),
   - `RECOVERED-RECORDINGS.txt` has one recovery line,
   - the file plays up to the last fragment and seeks,
   - no crash dialog, no duplicate process.
6. Repeat with a non-fragmented output (`FragmentedOutput=0`) as a control: the
   file should be left untouched and listed as unrecoverable.
7. Repeat with the recording started from a CLI one-shot while the tray app is
   idle, to check the caller exits when the session ends.

If no VM is available: use a spare PC, or a separate local account on this PC
and log off that account from an admin session. The second account cannot be the
one running this agent.

**Pass criteria:** recovered file plays and the log has exactly one new line.
**Known limit:** logoff is not a clean stop, so the last few seconds before the
session ends will be missing; the file must still play.

## 2. True disk-full

**Why not tested:** deleting the output folder was tested in 3.2.4, but that is
a different failure (the path disappears). Real `ERROR_DISK_FULL` needs a volume
with no free space.

**Plan (admin required):**

1. Create a small VHD/VHDX, for example 2 GB, with `diskpart` or Hyper-V:
   `create vdisk file=C:\B6TEST\full.vhd maximum=2048 type=fixed`, attach it,
   initialise and format NTFS, assign a drive letter (for example `V:`).
2. Put a test build and INI on another drive. Set `OutputFolder=V:\out`,
   `EnableDiskGuard=0` (the 512 MB guard would refuse to start), and
   `WriteDiagnostics=1`.
3. Pre-fill the volume until only ~50 MB is free (`fsutil file createnew` with
   a large file, or copy a big file and stop when the free space is low).
4. Start a 60 s recording, then fill the remaining space from a second process
   at about 10 s. Expected:
   - `encoder.write_failed` / `WriteFailed` path, recording stops,
   - the file is kept, is playable up to the last fragment,
   - a visible error names the file; no crash, no hang.
5. Repeat with the volume already full before pressing record: the preflight or
   the first write should fail with a clear message, and no empty file should be
   presented as a normal save.
6. Detach/delete the VHD when done.

**Pass criteria:** the app reports the failure, keeps a playable file (fMP4), and
the process exits cleanly. The recorder must not silently keep "recording" with
no data.

## 3. AMD hardware

**Why not tested:** this machine has Intel UHD 630 + GTX 1650. WGC delivery,
Media Foundation encoder selection and AMF behave differently on AMD.

**Plan:**

1. Find one physical AMD desktop or laptop (Ryzen APU or Radeon dGPU) with
   Windows 10/11 1903 or newer. Cloud GPUs are mostly NVIDIA and are not a
   substitute for a desktop WGC/AMF test.
2. Install the test build with `WriteDiagnostics=1` and run:
   - 1080p60, hardware H.264, 60 s video-only and 60 s mic+system, no load;
   - the same with fullscreen 1080p60 playback as load;
   - 4K hardware H.264, 30 s, with the callback/interval counters (N5 may be
     different on AMD);
   - software H.264 at 1080p60 for comparison;
   - stop via duration, hotkey, tray Exit and `WM_CLOSE`;
   - a 5-minute mic+system loaded run to check the video tail and audio drops.
3. Record the GPU model, driver version and Windows build. Check file validity
   with ffmpeg and at least one player.
4. If AMD is never available, state it in the release notes as an untested
   vendor, not as "supported".

**Pass criteria:** valid files on every stop path, no hangs, hardware and
software encoder both decode clean, and the 4K callback rate is recorded rather
than assumed.

## What to tell users until these are done

- Logoff: the file is designed to be recoverable, but the end-to-end logoff test
  has not run on this hardware.
- Disk-full: write failures are detected and reported, but a true full volume
  has not been exercised.
- AMD: untested; NVIDIA/Intel behaviour is what the current evidence covers.
