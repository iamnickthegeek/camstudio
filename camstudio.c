#include "camstudio.h"
#include "camstudio_config.h"
#include "camstudio_audio_capture.h"
#include "camstudio_screen_capture.h"
#include "camstudio_encoder.h"

#include <dxgi1_6.h>
#include <d3d11.h>
#include <dwmapi.h>
#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <windowsx.h>
#include <stdlib.h>
#include <stdarg.h>
#include <string.h>
#include <bcrypt.h>

#pragma comment (lib, "ntdll")
#pragma comment (lib, "kernel32")
#pragma comment (lib, "user32")
#pragma comment (lib, "gdi32")
#pragma comment (lib, "msimg32")
#pragma comment (lib, "dxgi")
#pragma comment (lib, "d3dcompiler")
#pragma comment (lib, "d3d11")
#pragma comment (lib, "dwmapi")
#pragma comment (lib, "shell32")
#pragma comment (lib, "shlwapi")
#pragma comment (lib, "mfplat")
#pragma comment (lib, "mfuuid")
#pragma comment (lib, "mfreadwrite")
#pragma comment (lib, "evr")
#pragma comment (lib, "strmiids")
#pragma comment (lib, "ksuser")
#pragma comment (lib, "mmdevapi")
#pragma comment (lib, "ole32")
#pragma comment (lib, "wmcodecdspuuid")
#pragma comment (lib, "avrt")
#pragma comment (lib, "uxtheme")
#pragma comment (lib, "OneCore")
#pragma comment (lib, "CoreMessaging")
#pragma comment (lib, "winhttp")
#pragma comment (lib, "bcrypt")
#pragma comment (lib, "advapi32")

#if defined(_M_AMD64)
// this is needed to be able to use Nvidia Media Foundation encoders on Optimus systems
__declspec(dllexport) DWORD NvOptimusEnablement = 1;
#endif

#define WM_CAMSTUDIO_ALREADY_RUNNING (WM_USER+1)
#define WM_CAMSTUDIO_STOP_CAPTURE    (WM_USER+2)
#define WM_CAMSTUDIO_TRAY_TITLE      (WM_USER+3)
#define WM_CAMSTUDIO_COMMAND         (WM_USER+4)
#define WM_CAMSTUDIO_PREFLIGHT_START (WM_USER+5)
#define WM_CAMSTUDIO_CLOUD_STATE     (WM_USER+6)
#define WM_CAMSTUDIO_CLOUD_PROMPT    (WM_USER+7)

// Post-recording summary controls (C3). These are runtime dialog-template ids,
// separate from the settings dialog ids in camstudio_config.h.
#define ID_SUMMARY_TEXT        2000
#define ID_SUMMARY_OPEN        2001
#define ID_SUMMARY_FOLDER      2002
#define ID_SUMMARY_COPY        2003
#define ID_SUMMARY_DELETE      2004
#define ID_SUMMARY_UPLOAD      2005

// C5 diagnostic report completion window and folder-picker checkbox. The
// report itself is a folder, created only by the explicit tray action.
#define ID_REPORT_TEXT         2300
#define ID_REPORT_OPEN         2301
#define REPORT_PICKER_INCLUDE_PATHS 2302
#define REPORT_MAX_FILE_BYTES  (2ULL * 1024ULL * 1024ULL)
#define REPORT_MAX_TOTAL_BYTES (6ULL * 1024ULL * 1024ULL)
#define REPORT_MAX_DIAG_FILES  64

#define CAMSTUDIO_AUDIO_CAPTURE_TIMER    1
#define CAMSTUDIO_AUDIO_CAPTURE_INTERVAL 50 // msec

#define CAMSTUDIO_VIDEO_UPDATE_TIMER     2
#define CAMSTUDIO_VIDEO_UPDATE_INTERVAL  100 // msec

#define CAMSTUDIO_START_DELAY_TIMER      3
#define CAMSTUDIO_START_DELAY_INTERVAL   1000 // msec

// C6 disk guard. The free-space query runs on its own slow timer, never in the
// frame path. The warning starts a documented margin above the guard so the
// user has time to react before recording stops.
#define CAMSTUDIO_DISK_GUARD_TIMER       4
#define CAMSTUDIO_DISK_GUARD_INTERVAL    2000 // msec
#define DISK_WARNING_MIN_MARGIN_MB       512
#define DISK_WARNING_HYSTERESIS_MB       64

#define CMD_CAMSTUDIO     1
#define CMD_QUIT     2
#define CMD_SETTINGS 3
#define CMD_DONATE   4
#define CMD_PREFLIGHT 5
#define CMD_CREATE_REPORT 6
#define CMD_CLOUD_UPLOAD 7

// C1 pre-flight panel. The panel is idle-time only: its audio preview devices
// are opened while it is visible and closed before any recording starts.
#define CAMSTUDIO_PREFLIGHT_AUDIO_TIMER       5
#define CAMSTUDIO_PREFLIGHT_AUDIO_INTERVAL    100 // msec
#define CAMSTUDIO_PREFLIGHT_INFO_TIMER        6
#define CAMSTUDIO_PREFLIGHT_INFO_INTERVAL     2000 // msec

// C7 tray health. One clock timer runs only while a recording is active and
// not paused; the tooltip also updates immediately on every state change.
#define CAMSTUDIO_TRAY_HEALTH_TIMER           7
#define CAMSTUDIO_TRAY_HEALTH_INTERVAL        1000 // msec
#define CAMSTUDIO_TRAY_TIP_CHARS              128

#define ID_PREFLIGHT_MODE       2100
#define ID_PREFLIGHT_TARGET     2101
#define ID_PREFLIGHT_REFRESH    2102
#define ID_PREFLIGHT_REGION     2103
#define ID_PREFLIGHT_PREVIEW    2104
#define ID_PREFLIGHT_DETAIL     2105
#define ID_PREFLIGHT_MIC_ENABLE 2106
#define ID_PREFLIGHT_MIC_DEVICE 2107
#define ID_PREFLIGHT_MIC_METER  2108
#define ID_PREFLIGHT_MIC_STATUS 2109
#define ID_PREFLIGHT_SYS_ENABLE 2110
#define ID_PREFLIGHT_SYS_METER  2111
#define ID_PREFLIGHT_SYS_STATUS 2112
#define ID_PREFLIGHT_DISK       2113
#define ID_PREFLIGHT_ENCODER    2114
#define ID_PREFLIGHT_RESULT     2115
#define ID_PREFLIGHT_SETTINGS   2116
#define ID_PREFLIGHT_START      2117
#define ID_PREFLIGHT_TEST       2118
#define ID_PREFLIGHT_MODE_LABEL 2119
#define ID_PREFLIGHT_TARGET_LABEL 2120
#define ID_PREFLIGHT_CLOSE      2121

// C2 recording HUD. The timers belong to the HUD window, so their ids are
// independent of the tray window timers above. Nothing here runs in the
// capture or encode path.
#define CAMSTUDIO_HUD_AUDIO_TIMER        1
#define CAMSTUDIO_HUD_AUDIO_INTERVAL     100 // msec
#define CAMSTUDIO_HUD_CLOCK_TIMER        2
#define CAMSTUDIO_HUD_CLOCK_INTERVAL     250 // msec
#define CAMSTUDIO_HUD_DISK_TIMER         3
#define CAMSTUDIO_HUD_DISK_INTERVAL      2000 // msec
#define CAMSTUDIO_HUD_CLASS              L"camstudio_hud_window_class"

#define ID_HUD_PAUSE                    2200
#define ID_HUD_STOP                     2201

#define PREFLIGHT_MAX_MONITORS 16
#define PREFLIGHT_MAX_WINDOWS  128
#define PREFLIGHT_SILENCE_MS   2000
#define PREFLIGHT_SIGNAL_LEVEL 0.004f

// Stop is a sequence of bounded waits. If the encoder thread stops making
// progress, stop must fail in seconds and keep the unfinished file, not hang.
#define STOP_PRODUCER_WAIT_MS 2000
#define STOP_AUDIO_LOCK_WAIT_MS 1000
#define STOP_AUDIO_DRAIN_BUDGET_MS 2000

// The adaptive governor measures one window. A rate change starts a new window
// so a decision is never made from a mix of the old and new rate.
#define ADAPTIVE_WINDOW_SECONDS 5

// A window at or above this many unexpected drops lowers the rate; a window
// below the clean threshold raises it proportionally. The gap between them is
// hysteresis so a rate cannot oscillate every window.
#define ADAPTIVE_DROP_LOWER_THRESHOLD 0.05f
#define ADAPTIVE_CLEAN_RAISE_THRESHOLD 0.01f
#define ADAPTIVE_RECOVER_DIVISOR 4

// A source-time jump larger than this means the ring dropped a block or the
// device skipped one. The audio clock is advanced to the source time so the
// gap is preserved instead of shortening the audio timeline (B9).
#define AUDIO_CLOCK_GAP_MS 20

#define HOT_RECORD_WINDOW  1
#define HOT_RECORD_MONITOR 2
#define HOT_RECORD_REGION  3
#define HOT_RECORD_PAUSE   4

#define CAMSTUDIO_RESIZE_NONE 0
#define CAMSTUDIO_RESIZE_TL   1
#define CAMSTUDIO_RESIZE_T    2
#define CAMSTUDIO_RESIZE_TR   3
#define CAMSTUDIO_RESIZE_L    4
#define CAMSTUDIO_RESIZE_M    5
#define CAMSTUDIO_RESIZE_R    6
#define CAMSTUDIO_RESIZE_BL   7
#define CAMSTUDIO_RESIZE_B    8
#define CAMSTUDIO_RESIZE_BR   9

#define CAMSTUDIO_UI_FONT      L"Segoe UI"
#define CAMSTUDIO_UI_FONT_SIZE 16

#define CAMSTUDIO_RECT_BORDER 2

// constants
static WCHAR gConfigPath[MAX_PATH];
static LARGE_INTEGER gTickFreq;
static HICON gIcon1;
static HICON gIcon2;
static HICON gIconPaused;
static UINT WM_TASKBARCREATED;
static HCURSOR gCursorArrow;
static HCURSOR gCursorClick;
static HCURSOR gCursorResize[10];
static HFONT gFont;
static HFONT gFontBold;

// recording state
static BOOL gRecordingStarted;
static BOOL gRecording;
static BOOL gRecordingPaused;
static DWORD gRecordingLimitFramerate;
static DWORD gRecordingDroppedFrames;
static volatile LONG gRecordingWriteFailed;
static UINT64 gRecordingLastFrame;
static UINT64 gRecordingNextEncode;
static DWORD gRecordingEncodeFramerate;
static UINT64 gRecordingNextTooltip;
static UINT64 gRecordingStartTime;
static UINT64 gRecordingMediaStartTime;
static UINT64 gRecordingPauseStartTime;
static UINT64 gRecordingPausedTime;
static DWORD gRecordingAdaptiveFramerate;
static DWORD gRecordingAdaptiveMinFramerate;
static DWORD gRecordingAdaptiveMaxFramerate;
static UINT64 gRecordingAdaptiveWindowStart;
static DWORD gRecordingAdaptiveWindowCallbacks;
static DWORD gRecordingAdaptiveWindowEncodes;
static DWORD gRecordingAdaptiveWindowGateSkips;
static DWORD gRecordingAdaptiveWindowEncoderDrops;
static EXECUTION_STATE gRecordingState;
static WCHAR gRecordingPath[MAX_PATH];
static WCHAR gRecordingTempPath[MAX_PATH];
static WCHAR gRecordingTracePath[MAX_PATH];
static WCHAR gDiskGuardFolder[MAX_PATH];
static BOOL gDiskGuardWarned;
static BOOL gDiskGuardStopPosted;
static BOOL gDiskGuardQueryWarned;
// Last free-space value from the C6 check. The C2 HUD reads this snapshot
// instead of running a second disk query.
static UINT64 gDiskFreeSnapshotBytes;
static BOOL gDiskFreeSnapshotValid;
static BOOL gDiskFreeSnapshotWarn;
static BYTE* gAudioMixBuffer;
static UINT32 gAudioMixBufferSize;
static UINT64 gAudioOutputTime;
static UINT64 gAudioOutputRemainder;
static UINT64 gAudioClockJumpCount;
static UINT64 gAudioClockJumpTotalMs;
static DWORD gPendingCaptureHotkey;
static DWORD gStartDelayRemaining;
static BOOL gStartDelayOverlayVisible;
static HANDLE gAudioEncodeThread;
static HANDLE gAudioEncodeEvent;
static CRITICAL_SECTION gAudioEncodeLock;
static CRITICAL_SECTION gVideoEncodeLock;
static volatile LONG gVideoEncoderBusyCount;
static volatile LONG gVideoFrameEncodeBusyCount;
static volatile LONG gVideoUpdateEncodeBusyCount;
static HANDLE gVideoUpdateThread;
static HANDLE gVideoUpdateEvent;
static BOOL gAudioEncodeThreadStop;
static volatile LONG gAudioEncodeRequested;
static BOOL gVideoUpdateThreadStop;
static volatile LONG gVideoUpdateRequested;
static BOOL gCliOneShot;
static DWORD gCliCaptureMode;
static DWORD gCliDurationSec;
static BOOL gCliSystemAudioOverride;
static BOOL gCliSystemAudioEnabled;
static BOOL gCliMicOverride;
static BOOL gCliMicEnabled;
static BOOL gCliMinimize;
static WCHAR gCliOutputPath[MAX_PATH];
static int gExitCode;

// C7 tray health. The reason is empty when the tray is not in a problem state.
// A problem survives a normal stop and is cleared only by the next successful
// start or a restart; it is never written to the INI.
static WCHAR gTrayProblem[96];

// Session values snapshotted at recording start. The manifest reports what was
// actually used, not what the INI happens to say when stop finishes.
typedef struct
{
	DWORD CaptureMode;
	DWORD VideoCodec;
	DWORD VideoProfile;
	BOOL HardwareEncoder;
	BOOL Fragmented;
	BOOL SystemAudio;
	BOOL Microphone;
	DWORD AudioCodec;
	DWORD AudioChannels;
	DWORD AudioSampleRate;
	FILETIME StartedAt;
	BOOL HaveStartedAt;
}
RecordingSession;

// One completed recording. Shared by the JSON manifest (C4) and the summary
// window (C3), so both report the same numbers.
typedef struct
{
	WCHAR Path[MAX_PATH];
	WCHAR ManifestPath[MAX_PATH];
	UINT64 SizeBytes;
	UINT64 DurationMs;
	UINT64 PausedMs;
	UINT64 Frames;
	UINT64 DroppedFrames;
	UINT64 DroppedAudio;
	UINT64 DroppedAudioEncoder;
	UINT64 DroppedAudioCapture;
	DWORD Width;
	DWORD Height;
	DWORD FpsNum;
	DWORD FpsDen;
	DWORD CaptureMode;
	DWORD VideoCodec;
	DWORD VideoProfile;
	DWORD AudioCodec;
	DWORD AudioChannels;
	DWORD AudioSampleRate;
	BOOL HardwareEncoder;
	BOOL Fragmented;
	BOOL VideoKnown;
	BOOL AudioKnown;
	BOOL TimingKnown;
	BOOL HaveAudio;
	BOOL Microphone;
	BOOL SystemAudio;
	FILETIME StartedAt;
	FILETIME EndedAt;
	LPCWSTR Result;
}
RecordingResult;

static RecordingSession gRecordingSession;
static RecordingResult gRecordingResult;
static FILETIME gRecordingEndUtc;
static BOOL gRecordingHaveEndUtc;
static UINT64 gRecordingSystemAudioOverflow;
static UINT64 gRecordingMicAudioOverflow;
static DWORD gRecordingCaptureMode;
static BOOL gAppClosing;
static HWND gSummaryWindow;
static WCHAR gSummaryText[2048];
static WCHAR gSummaryPath[MAX_PATH];
static WCHAR gSummaryManifestPath[MAX_PATH];
static BOOL gCloudSummaryManifestWritten;

// C2 recording HUD. The monitor is the one clear source of truth for the
// recording's monitor, set by the monitor, window and region entry points.
// The HUD is created hidden, excluded from capture and then shown.
static HMONITOR gRecordingMonitor;
static HWND gHudWindow;
static HWND gHudControlsWindow;
static HWND gHudPauseButton;
static HWND gHudStopButton;
static HFONT gHudFont;
static HFONT gHudFontBold;
static HDC gHudMemDc;
static HBITMAP gHudMemBitmap;
static HGDIOBJ gHudMemOldBitmap;
static int gHudMemWidth;
static int gHudMemHeight;
static RECT gHudStatusRect;
static RECT gHudTimeRect;
static RECT gHudMicLabelRect;
static RECT gHudMicMeterRect;
static RECT gHudSystemLabelRect;
static RECT gHudSystemMeterRect;
static RECT gHudDiskRect;
static WCHAR gHudTimeText[32] = L"00:00:00";
static WCHAR gHudDiskText[96] = L"Free: unknown";
static float gHudMicLevel;
static float gHudSystemLevel;
static int gHudMicPercent;
static int gHudSystemPercent;
static BOOL gHudMicOff;
static BOOL gHudSystemOff;
static BOOL gHudDiskWarn;
static BOOL gHudPaused;
static BOOL gHudStopPending;
static BOOL gHudClassRegistered;

// C1 pre-flight panel state. Targets are enumerated afresh when the panel opens
// and when Refresh is pressed; the selected target is stored here so Start uses
// it even though the foreground window has changed by then.
typedef struct
{
	HMONITOR Handle;
	RECT Rect;
	BOOL Primary;
	WCHAR Label[128];
} PreflightMonitorInfo;

typedef struct
{
	HWND Handle;
	WCHAR Label[256];
} PreflightWindowInfo;

static PreflightMonitorInfo gPreflightMonitors[PREFLIGHT_MAX_MONITORS];
static int gPreflightMonitorCount;
static PreflightWindowInfo gPreflightWindows[PREFLIGHT_MAX_WINDOWS];
static int gPreflightWindowCount;
static HWND gPreflightWindow;
static HFONT gPreflightFont;
static HBITMAP gPreflightPreviewBitmap;
static int gPreflightPreviewWidth;
static int gPreflightPreviewHeight;
static RECT gPreflightPreviewHighlight;
static BOOL gPreflightPreviewHasHighlight;
static int gPreflightMode;
static HMONITOR gPreflightMonitor;
static RECT gPreflightRegion;
static BOOL gPreflightRegionSelected;
static HWND gPreflightTargetWindow;
static AudioCapture gPreflightAudio;
static AudioCapture gPreflightMicAudio;
static BOOL gPreflightAudioFailed;
static BOOL gPreflightUsingApplicationLocal;
static BOOL gPreflightMicFailed;
static float gPreflightSystemLevel;
static float gPreflightMicLevel;
static UINT64 gPreflightSystemLastSignal;
static UINT64 gPreflightMicLastSignal;
static BOOL gPreflightTestActive;
static BOOL gPreflightReopenAfterTest;
static BOOL gPreflightTestSavedLimitLength;
static BOOL gPreflightTestSavedEnableLimitLength;
static DWORD gPreflightTestSavedLimitLengthValue;
static BOOL gPreflightTestSavedEnableLimitSize;
static WCHAR gPreflightTestPath[MAX_PATH];
static WCHAR gPreflightTestResult[1024];
static WCHAR gPreflightStatus[512];
static float gRecordingSystemAudioPeak;
static float gRecordingMicAudioPeak;

static void Preflight_Show(void);
static void Preflight_ShowForHotkey(DWORD Hotkey);
static void Preflight_Close(void);
static void ShowHotkeyConflictMessage(void);
static void Preflight_TestFinished(void);
static void CaptureWindowHandle(HWND Window);
static void CaptureMonitorHandle(HMONITOR Monitor);
static void CaptureRegionTarget(HMONITOR Monitor, const RECT* Rect);

// CLI one-shot exit codes. 0 means the file was saved normally; 1 is a bad
// command line, 2 means recording could not start, and 3 means the recording
// ended with a problem (early stop, failed rename/finalize, nothing captured).
#define CLI_EXIT_BAD_ARGUMENTS        1
#define CLI_EXIT_CANNOT_START         2
#define CLI_EXIT_RECORDING_PROBLEM    3

static volatile LONG gRecordingEncoderStalled;
static BOOL gStopUnsafeToJoinWorkers;
static WCHAR gHotkeyRegisterErrors[256];
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
static UINT64 gDiagFrameCallbackCount;
static UINT64 gDiagFrameCallbackMaxGap;
static UINT64 gDiagFrameWorkTotal;
static UINT64 gDiagFrameWorkCount;
static UINT64 gDiagFrameLastEnter;
static UINT64 gDiagFrameIntervalTotal;
static UINT64 gDiagFrameCallbackLastTime;
static UINT64 gDiagTraceNextHeartbeat;
#endif

static void CancelDelayedCapture(void);
static BOOL TryGetLegacyConfigPath(LPCWSTR NewConfigPath, WCHAR* LegacyConfigPath, size_t LegacyConfigPathCount);
static BOOL OutputUsesFragmentedContainer(void);
static void Recording__CloseSummary(void);
static void Cloud__Init(void);
static void Cloud__Shutdown(void);
static void Cloud__OpenFromSummary(HWND Window);
static void Cloud__OpenFromTray(HWND Window);
static void Cloud__GetSummaryLine(WCHAR* Out, size_t Count);
static void Cloud__RefreshSummaryWindow(HWND SummaryWindow);
static void Cloud__SetLatestRecording(const RecordingResult* Result);
static BOOL Cloud__HandleClose(HWND Window);
static void Cloud__OnQueryEndSession(void);
static void Cloud__OnEndSession(void);
static void Cloud__HandleResumePrompt(HWND Window);
static BOOL Cloud__TrayMenuEnabled(void);
static void Cloud__GetTraySuffix(WCHAR* Out, size_t Count);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
static void AppendStopTrace(LPCWSTR Stage);
#endif

// when selecting rectangle to record
static HMONITOR gRectMonitor;
static HDC gRectContext;
static HDC gRectDarkContext;
static HBITMAP gRectBitmap;
static HBITMAP gRectDarkBitmap;
static DWORD gRectWidth;
static DWORD gRectHeight;
static BOOL gRectSelected;
static BOOL gRectSelectForPreflight;
static POINT gRectSelection[2];
static POINT gRectMousePos;
static int gRectResize;
static int gRectSetSize[2];
static BOOL gRectSetSizeClick;

// globals
static HWND gWindow;
static Config gConfig;
static AudioCapture gAudio;
static AudioCapture gMicAudio;
// Opt-in Application Local Audio fallback. The endpoint stream runs beside the
// process stream; the encoder uses it only while the process stream is silent.
static AudioCapture gFallbackAudio;
static BOOL gUsingFallbackAudio;
static DWORD gFallbackLastProcessSignal;
static ScreenCapture gCapture;
static Encoder gEncoder;

static BOOL HasActiveAudioCapture(void)
{
	return gAudio.RecordClient || gMicAudio.RecordClient || gFallbackAudio.RecordClient;
}

static DWORD GetAudioBufferPressurePercent(void)
{
	UINT32 MaxBuffered = 0;
	UINT32 MaxCapacity = 0;

	if (gAudio.RecordClient && gAudio.BufferSize != 0)
	{
		MaxBuffered = max(MaxBuffered, AudioCapture_GetBufferedBytes(&gAudio));
		MaxCapacity = max(MaxCapacity, gAudio.BufferSize);
	}

	if (gMicAudio.RecordClient && gMicAudio.BufferSize != 0)
	{
		MaxBuffered = max(MaxBuffered, AudioCapture_GetBufferedBytes(&gMicAudio));
		MaxCapacity = max(MaxCapacity, gMicAudio.BufferSize);
	}

	if (gFallbackAudio.RecordClient && gFallbackAudio.BufferSize != 0)
	{
		MaxBuffered = max(MaxBuffered, AudioCapture_GetBufferedBytes(&gFallbackAudio));
		MaxCapacity = max(MaxCapacity, gFallbackAudio.BufferSize);
	}

	if (MaxCapacity == 0)
	{
		return 0;
	}

	return (DWORD)(((UINT64)MaxBuffered * 100) / MaxCapacity);
}

static void ResetAdaptiveWindow(void)
{
	gRecordingAdaptiveWindowStart = 0;
	gRecordingAdaptiveWindowCallbacks = 0;
	gRecordingAdaptiveWindowEncodes = 0;
	gRecordingAdaptiveWindowGateSkips = 0;
	gRecordingAdaptiveWindowEncoderDrops = 0;
}

static void ApplyAudioPressureGovernor(void)
{
	if (!gConfig.EnableAdaptiveGovernor || gRecordingAdaptiveFramerate == 0 || !HasActiveAudioCapture())
	{
		return;
	}

	DWORD Previous = gRecordingAdaptiveFramerate;
	DWORD BufferedPercent = GetAudioBufferPressurePercent();
	if (BufferedPercent >= 75)
	{
		DWORD EmergencyMinFramerate = max(1u, min(5u, gRecordingAdaptiveMaxFramerate));
		gRecordingAdaptiveFramerate = min(gRecordingAdaptiveFramerate, EmergencyMinFramerate);
	}
	else if (BufferedPercent >= 50 && gRecordingAdaptiveFramerate > gRecordingAdaptiveMinFramerate)
	{
		DWORD Step = max(1u, gRecordingAdaptiveFramerate / 4);
		DWORD Next = gRecordingAdaptiveFramerate > Step ? gRecordingAdaptiveFramerate - Step : gRecordingAdaptiveMinFramerate;
		gRecordingAdaptiveFramerate = max(gRecordingAdaptiveMinFramerate, Next);
	}

	if (gRecordingAdaptiveFramerate != Previous)
	{
		// The clamp is a different cause of a rate change than the drop
		// window, so start a fresh window; otherwise the old window's numbers
		// would be judged against the new rate.
		ResetAdaptiveWindow();
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		{
			WCHAR Text[128];
			StrFormat(Text, L"encoder.audio_clamp %u->%u pressure=%u",
				Previous, gRecordingAdaptiveFramerate, BufferedPercent);
			AppendStopTrace(Text);
		}
#endif
	}
}

static BOOL TryGetLegacyConfigPath(LPCWSTR NewConfigPath, WCHAR* LegacyConfigPath, size_t LegacyConfigPathCount)
{
	if (!NewConfigPath || !LegacyConfigPath || LegacyConfigPathCount == 0)
	{
		return FALSE;
	}

	LegacyConfigPath[0] = 0;

	LPCWSTR FileName = PathFindFileNameW(NewConfigPath);
	if (!FileName || CompareStringOrdinal(FileName, 9, L"camstudio", 9, TRUE) != CSTR_EQUAL)
	{
		return FALSE;
	}

	WCHAR LegacyFileName[MAX_PATH];
	StrFormat(LegacyFileName, L"wcap%ls", FileName + 9);

	StrCpyNW(LegacyConfigPath, NewConfigPath, (int)LegacyConfigPathCount);
	LPWSTR LegacyName = PathFindFileNameW(LegacyConfigPath);
	if (!LegacyName)
	{
		LegacyConfigPath[0] = 0;
		return FALSE;
	}

	size_t Remaining = LegacyConfigPathCount - (size_t)(LegacyName - LegacyConfigPath);
	if (Remaining <= (size_t)lstrlenW(LegacyFileName))
	{
		LegacyConfigPath[0] = 0;
		return FALSE;
	}

	StrCpyNW(LegacyName, LegacyFileName, (int)Remaining);
	return TRUE;
}

static void ShowNotification(LPCWSTR Message, LPCWSTR Title, DWORD Flags)
{
	NOTIFYICONDATAW Data =
	{
		.cbSize = sizeof(Data),
		.hWnd = gWindow,
		.uFlags = NIF_INFO | NIF_TIP,
		.dwInfoFlags = Flags, // NIIF_INFO, NIIF_WARNING, NIIF_ERROR
	};
	StrCpyNW(Data.szTip, CAMSTUDIO_TITLE, _countof(Data.szTip));
	StrCpyNW(Data.szInfo, Message, _countof(Data.szInfo));
	StrCpyNW(Data.szInfoTitle, Title ? Title : CAMSTUDIO_TITLE, _countof(Data.szInfoTitle));
	Shell_NotifyIconW(NIM_MODIFY, &Data);
}

static void UpdateTrayTitle(LPCWSTR Title)
{
	NOTIFYICONDATAW Data =
	{
		.cbSize = sizeof(Data),
		.hWnd = gWindow,
		.uFlags = NIF_TIP,
	};
	StrCpyNW(Data.szTip, Title, _countof(Data.szTip));
	Shell_NotifyIconW(NIM_MODIFY, &Data);
}

// The active recording clock is shared by the tray tooltip (C7) and the HUD
// (C2). Both must show the same value, so there is one timeline here.
static UINT64 NowQpc(void);
static UINT64 Recording__ActiveMilliseconds(void);
static void Recording__FormatElapsedClock(WCHAR* Out, size_t Count, UINT64 Milliseconds);
static void Tray__RefreshStatus(void);

// Build the whole tray tooltip in one place. Every state keeps the words the
// roadmap requires: Ready, Recording, Paused or Problem. szTip is 128
// characters, so _TRUNCATE is the safe limit.
static void Tray__TooltipText(WCHAR* Out, size_t Count)
{
	if (gTrayProblem[0] != 0)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"Problem - %ls", gTrayProblem);
		return;
	}
	if (!gRecording)
	{
		WCHAR CloudSuffix[64] = { 0 };
		Cloud__GetTraySuffix(CloudSuffix, _countof(CloudSuffix));
		_snwprintf_s(Out, Count, _TRUNCATE, L"CamStudio - Ready%ls", CloudSuffix);
		return;
	}

	WCHAR Clock[16];
	Recording__FormatElapsedClock(Clock, _countof(Clock), Recording__ActiveMilliseconds());
	LPCWSTR State = gRecordingPaused ? L"Paused" : L"Recording";
	if (gDiskGuardWarned)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"%ls %ls - low disk space", State, Clock);
	}
	else
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"%ls %ls", State, Clock);
	}
}

static void Tray__RefreshStatus(void)
{
	if (gCliOneShot)
	{
		return;
	}
	WCHAR Text[CAMSTUDIO_TRAY_TIP_CHARS];
	Tray__TooltipText(Text, _countof(Text));
	UpdateTrayTitle(Text);
}

static void Tray__SetProblem(LPCWSTR Reason)
{
	if (gCliOneShot)
	{
		return;
	}
	// First reason wins: a later, smaller failure must not hide the guard stop
	// or the write failure that actually ended the session.
	if (gTrayProblem[0] == 0)
	{
		StrCpyNW(gTrayProblem, Reason, _countof(gTrayProblem));
	}
	Tray__RefreshStatus();
}

static void Tray__ClearProblem(void)
{
	if (gCliOneShot)
	{
		return;
	}
	gTrayProblem[0] = 0;
}

static void Tray__StartClock(void)
{
	if (gCliOneShot || gAppClosing || !gRecording || gRecordingPaused)
	{
		return;
	}
	SetTimer(gWindow, CAMSTUDIO_TRAY_HEALTH_TIMER, CAMSTUDIO_TRAY_HEALTH_INTERVAL, NULL);
}

static void Tray__StopClock(void)
{
	if (gCliOneShot)
	{
		return;
	}
	KillTimer(gWindow, CAMSTUDIO_TRAY_HEALTH_TIMER);
}

static void UpdateTrayIcon(HICON Icon)
{
	NOTIFYICONDATAW Data =
	{
		.cbSize = sizeof(Data),
		.hWnd = gWindow,
		.uFlags = NIF_ICON,
		.hIcon = Icon,
	};
	Shell_NotifyIconW(NIM_MODIFY, &Data);
}

static HICON GetCurrentTrayIcon(void)
{
	if (!gRecording)
	{
		return gIcon1;
	}
	if (gRecordingPaused && gIconPaused)
	{
		return gIconPaused;
	}
	return gIcon2;
}

static void UpdateRecordingTrayTitle(void)
{
	// Kept as the existing call-site name; all states now go through the one
	// C7 tooltip builder.
	Tray__RefreshStatus();
}

static HICON CreatePausedTrayIcon(HICON BaseIcon)
{
	ICONINFO IconInfo;
	if (!GetIconInfo(BaseIcon, &IconInfo))
	{
		return NULL;
	}

	HICON Result = NULL;
	HDC ScreenDC = NULL;
	HDC SourceDC = NULL;
	HDC TargetDC = NULL;
	HBITMAP NewColor = NULL;
	HBITMAP SourceOld = NULL;
	HBITMAP TargetOld = NULL;

	BITMAP Bitmap;
	if (IconInfo.hbmColor == NULL || !GetObjectW(IconInfo.hbmColor, sizeof(Bitmap), &Bitmap))
	{
		goto cleanup;
	}

	ScreenDC = GetDC(NULL);
	if (!ScreenDC)
	{
		goto cleanup;
	}
	SourceDC = CreateCompatibleDC(ScreenDC);
	TargetDC = CreateCompatibleDC(ScreenDC);
	NewColor = CreateCompatibleBitmap(ScreenDC, Bitmap.bmWidth, Bitmap.bmHeight);
	if (!SourceDC || !TargetDC || !NewColor)
	{
		goto cleanup;
	}

	SourceOld = (HBITMAP)SelectObject(SourceDC, IconInfo.hbmColor);
	TargetOld = (HBITMAP)SelectObject(TargetDC, NewColor);
	if (!SourceOld || !TargetOld)
	{
		goto cleanup;
	}

	BitBlt(TargetDC, 0, 0, Bitmap.bmWidth, Bitmap.bmHeight, SourceDC, 0, 0, SRCCOPY);

	// Make pause bars short/thick so they stay inside the red recording dot at tray sizes.
	int BarWidth = max(2, Bitmap.bmWidth / 5);
	int GapWidth = max(1, Bitmap.bmWidth / 12);
	int BarHeight = max(3, Bitmap.bmHeight / 3);
	int Top = (Bitmap.bmHeight - BarHeight) / 2;
	int Left = (Bitmap.bmWidth - (2 * BarWidth + GapWidth)) / 2;
	Left -= max(1, Bitmap.bmWidth / 12);

	RECT OuterLeft = { Left - 1, Top - 1, Left + BarWidth + 1, Top + BarHeight + 1 };
	RECT OuterRight = { Left + BarWidth + GapWidth - 1, Top - 1, Left + (2 * BarWidth) + GapWidth + 1, Top + BarHeight + 1 };
	RECT InnerLeft = { Left, Top, Left + BarWidth, Top + BarHeight };
	RECT InnerRight = { Left + BarWidth + GapWidth, Top, Left + (2 * BarWidth) + GapWidth, Top + BarHeight };

	HBRUSH OutlineBrush = CreateSolidBrush(RGB(0, 0, 0));
	HBRUSH FillBrush = CreateSolidBrush(RGB(255, 255, 255));
	if (OutlineBrush && FillBrush)
	{
		FillRect(TargetDC, &OuterLeft, OutlineBrush);
		FillRect(TargetDC, &OuterRight, OutlineBrush);
		FillRect(TargetDC, &InnerLeft, FillBrush);
		FillRect(TargetDC, &InnerRight, FillBrush);
	}
	if (OutlineBrush)
	{
		DeleteObject(OutlineBrush);
	}
	if (FillBrush)
	{
		DeleteObject(FillBrush);
	}

	ICONINFO NewIconInfo = IconInfo;
	NewIconInfo.hbmColor = NewColor;
	Result = CreateIconIndirect(&NewIconInfo);

cleanup:
	if (SourceOld)
	{
		SelectObject(SourceDC, SourceOld);
	}
	if (TargetOld)
	{
		SelectObject(TargetDC, TargetOld);
	}
	if (SourceDC)
	{
		DeleteDC(SourceDC);
	}
	if (TargetDC)
	{
		DeleteDC(TargetDC);
	}
	if (ScreenDC)
	{
		ReleaseDC(NULL, ScreenDC);
	}
	if (NewColor)
	{
		DeleteObject(NewColor);
	}
	if (IconInfo.hbmColor)
	{
		DeleteObject(IconInfo.hbmColor);
	}
	if (IconInfo.hbmMask)
	{
		DeleteObject(IconInfo.hbmMask);
	}
	return Result;
}

static void AddTrayIcon(HWND Window)
{
	// A CLI one-shot is headless: no tray icon, so it cannot be confused with
	// the interactive app or leave a stale icon behind (B14).
	if (gCliOneShot)
	{
		return;
	}
	NOTIFYICONDATAW Data =
	{
		.cbSize = sizeof(Data),
		.hWnd = Window,
		.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP,
		.uCallbackMessage = WM_CAMSTUDIO_COMMAND,
		.hIcon = GetCurrentTrayIcon(),
	};
	Tray__TooltipText(Data.szTip, _countof(Data.szTip));
	Shell_NotifyIconW(NIM_ADD, &Data);
}

static void RemoveTrayIcon(HWND Window)
{
	NOTIFYICONDATAW Data =
	{
		.cbSize = sizeof(Data),
		.hWnd = Window,
	};
	Shell_NotifyIconW(NIM_DELETE, &Data);
}

static void ShowFileInFolder(LPCWSTR Filename)
{
	SFGAOF Flags;
	PIDLIST_ABSOLUTE List;
	if (Filename[0] && SUCCEEDED(SHParseDisplayName(Filename, NULL, &List, 0, &Flags)))
	{
		HR(SHOpenFolderAndSelectItems(List, 0, NULL, 0));
		CoTaskMemFree(List);
	}
}

static BOOL BuildRecordingPaths(const SYSTEMTIME* Time)
{
	LPCWSTR Suffix = gPreflightTestActive ? L"-preflight-test" : L"";
	for (UINT Index = 0; Index < 1000; Index++)
	{
		WCHAR BaseName[128];
		if (Index == 0)
		{
			StrFormat(BaseName, L"%04u%02u%02u_%02u%02u%02u%ls", Time->wYear, Time->wMonth, Time->wDay, Time->wHour, Time->wMinute, Time->wSecond, Suffix);
		}
		else
		{
			StrFormat(BaseName, L"%04u%02u%02u_%02u%02u%02u_%03u%ls", Time->wYear, Time->wMonth, Time->wDay, Time->wHour, Time->wMinute, Time->wSecond, Index, Suffix);
		}

		WCHAR FinalName[160];
		WCHAR TempName[160];
		StrFormat(FinalName, L"%ls.mp4", BaseName);
		StrFormat(TempName, L"%ls.tmp.mp4", BaseName);

		StrCpyW(gRecordingPath, gConfig.OutputFolder);
		PathAppendW(gRecordingPath, FinalName);
		StrCpyW(gRecordingTempPath, gConfig.OutputFolder);
		PathAppendW(gRecordingTempPath, TempName);

		if (!PathFileExistsW(gRecordingPath) && !PathFileExistsW(gRecordingTempPath))
		{
			return TRUE;
		}
	}
	return FALSE;
}

static BOOL EnsureOutputDirectoryExists(LPCWSTR Folder)
{
	if (Folder == NULL || Folder[0] == 0)
	{
		return FALSE;
	}

	if (PathFileExistsW(Folder))
	{
		return PathIsDirectoryW(Folder);
	}

	int Result = SHCreateDirectoryExW(NULL, Folder, NULL);
	return Result == ERROR_SUCCESS || Result == ERROR_FILE_EXISTS || Result == ERROR_ALREADY_EXISTS;
}

static BOOL TestOutputDirectoryWritable(LPCWSTR Folder, DWORD* Error)
{
	if (Error)
	{
		*Error = ERROR_SUCCESS;
	}

	if (Folder == NULL || Folder[0] == 0)
	{
		if (Error)
		{
			*Error = ERROR_PATH_NOT_FOUND;
		}
		return FALSE;
	}

	WCHAR ProbeFile[MAX_PATH];
	if (GetTempFileNameW(Folder, L"wcp", 0, ProbeFile) == 0)
	{
		if (Error)
		{
			*Error = GetLastError();
		}
		return FALSE;
	}

	HANDLE File = CreateFileW(ProbeFile, GENERIC_WRITE, FILE_SHARE_READ, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_TEMPORARY, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		DWORD Last = GetLastError();
		DeleteFileW(ProbeFile);
		if (Error)
		{
			*Error = Last;
		}
		return FALSE;
	}

	CloseHandle(File);
	DeleteFileW(ProbeFile);
	return TRUE;
}

static BOOL BuildRecordingPathsFromCliOutput(LPCWSTR OutputPath)
{
	WCHAR FullPath[MAX_PATH];
	DWORD FullLen = GetFullPathNameW(OutputPath, _countof(FullPath), FullPath, NULL);
	if (FullLen == 0 || FullLen >= _countof(FullPath))
	{
		return FALSE;
	}

	if (PathIsDirectoryW(FullPath))
	{
		if (!EnsureOutputDirectoryExists(FullPath))
		{
			return FALSE;
		}

		WCHAR SavedFolder[MAX_PATH];
		StrCpyNW(SavedFolder, gConfig.OutputFolder, _countof(SavedFolder));
		StrCpyNW(gConfig.OutputFolder, FullPath, _countof(gConfig.OutputFolder));

		SYSTEMTIME Time;
		GetLocalTime(&Time);
		BOOL Result = BuildRecordingPaths(&Time);
		StrCpyNW(gConfig.OutputFolder, SavedFolder, _countof(gConfig.OutputFolder));
		return Result;
	}

	WCHAR FinalPath[MAX_PATH];
	StrCpyNW(FinalPath, FullPath, _countof(FinalPath));
	if (PathFindExtensionW(FinalPath)[0] == 0)
	{
		if (lstrlenW(FinalPath) + 4 >= _countof(FinalPath))
		{
			return FALSE;
		}
		StrCatW(FinalPath, L".mp4");
	}

	WCHAR Directory[MAX_PATH];
	StrCpyNW(Directory, FinalPath, _countof(Directory));
	if (!PathRemoveFileSpecW(Directory) || !EnsureOutputDirectoryExists(Directory))
	{
		return FALSE;
	}

	WCHAR TempPath[MAX_PATH];
	StrCpyNW(TempPath, FinalPath, _countof(TempPath));
	PathRemoveExtensionW(TempPath);
	if (lstrlenW(TempPath) + lstrlenW(L".tmp.mp4") >= _countof(TempPath))
	{
		return FALSE;
	}
	StrCatW(TempPath, L".tmp.mp4");

	if (PathFileExistsW(FinalPath) || PathFileExistsW(TempPath))
	{
		return FALSE;
	}

	StrCpyNW(gRecordingPath, FinalPath, _countof(gRecordingPath));
	StrCpyNW(gRecordingTempPath, TempPath, _countof(gRecordingTempPath));
	return TRUE;
}

// Returns the free space available to the current user in Folder. Unlike the
// old guard helper, a query failure is reported instead of being treated as
// enough space: a missing or unreadable output folder must not look healthy.
static BOOL QueryDiskFreeBytes(LPCWSTR Folder, UINT64* FreeBytes, DWORD* Error)
{
	*FreeBytes = 0;
	if (Error)
	{
		*Error = ERROR_SUCCESS;
	}
	if (Folder == NULL || Folder[0] == 0)
	{
		if (Error)
		{
			*Error = ERROR_PATH_NOT_FOUND;
		}
		return FALSE;
	}

	ULARGE_INTEGER FreeBytesAvailable = { 0 };
	if (!GetDiskFreeSpaceExW(Folder, &FreeBytesAvailable, NULL, NULL))
	{
		if (Error)
		{
			*Error = GetLastError();
		}
		return FALSE;
	}

	*FreeBytes = FreeBytesAvailable.QuadPart;
	return TRUE;
}

static UINT64 DiskGuardBytes(void)
{
	return (UINT64)gConfig.MinFreeSpaceMB << 20;
}

// The warning line sits a margin above the guard. 512 MB is enough for the
// finalize/rename headroom plus a few 2-second checks; for a large configured
// guard, half the guard keeps the warning proportional.
static UINT64 DiskWarningBytes(void)
{
	UINT64 Guard = DiskGuardBytes();
	UINT64 Margin = Guard / 2;
	UINT64 MinMargin = (UINT64)DISK_WARNING_MIN_MARGIN_MB << 20;
	if (Margin < MinMargin)
	{
		Margin = MinMargin;
	}
	return Guard + Margin;
}

static BOOL DiskGuardEnabled(void)
{
	return gConfig.EnableDiskGuard && gConfig.MinFreeSpaceMB > 0;
}

// Human-readable size for the guard messages. Plain MB up to 1 GB, then GB
// with the exact MB count so the required value is never rounded away.
static void FormatDiskSpace(UINT64 Bytes, WCHAR* Out, size_t Count)
{
	UINT64 MB = Bytes / (1024ull * 1024ull);
	if (MB >= 1024)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"%.1f GB (%llu MB)",
			(double)Bytes / (1024.0 * 1024.0 * 1024.0), (unsigned long long)MB);
	}
	else
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"%llu MB", (unsigned long long)MB);
	}
}

static void FormatDiskError(DWORD Error, WCHAR* Out, size_t Count)
{
	WCHAR Reason[256];
	Reason[0] = 0;
	DWORD ReasonLength = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
		NULL, Error, 0, Reason, _countof(Reason), NULL);
	if (ReasonLength > 0)
	{
		while (ReasonLength > 0 && (Reason[ReasonLength - 1] == L'\r' || Reason[ReasonLength - 1] == L'\n'))
		{
			Reason[--ReasonLength] = 0;
		}
	}
	else
	{
		StrCpyW(Reason, L"Unknown system error");
	}
	_snwprintf_s(Out, Count, _TRUNCATE, L"%u (%ls)", Error, Reason);
}

static UINT64 AdjustRecordingTime(UINT64 Time)
{
	return (Time > gRecordingPausedTime) ? (Time - gRecordingPausedTime) : 0;
}

static void BeginVideoEncoderWork(volatile LONG* SpecificBusyCount)
{
	InterlockedIncrement(SpecificBusyCount);
	InterlockedIncrement(&gVideoEncoderBusyCount);
}

static void EndVideoEncoderWork(volatile LONG* SpecificBusyCount)
{
	InterlockedDecrement(SpecificBusyCount);
	LONG Remaining = InterlockedDecrement(&gVideoEncoderBusyCount);
	if (Remaining == 0)
	{
		WakeByAddressAll((PVOID)&gVideoEncoderBusyCount);
	}
}

static UINT64 NowQpc(void)
{
	LARGE_INTEGER Time;
	QueryPerformanceCounter(&Time);
	return (UINT64)Time.QuadPart;
}

// The one active recording timeline: QPC with pauses excluded. The tray
// tooltip (C7) and the HUD (C2) both read this function.
static UINT64 Recording__ActiveMilliseconds(void)
{
	if (!gRecording || gRecordingStartTime == 0 || gTickFreq.QuadPart == 0)
	{
		return 0;
	}
	UINT64 Now = gRecordingPaused ? gRecordingPauseStartTime : NowQpc();
	UINT64 Active = AdjustRecordingTime(Now);
	if (Active <= gRecordingStartTime)
	{
		return 0;
	}
	return MFllMulDiv(Active - gRecordingStartTime, 1000, gTickFreq.QuadPart, 0);
}

static void Recording__FormatElapsedClock(WCHAR* Out, size_t Count, UINT64 Milliseconds)
{
	UINT64 TotalSeconds = Milliseconds / 1000;
	_snwprintf_s(Out, Count, _TRUNCATE, L"%02llu:%02llu:%02llu",
		(unsigned long long)(TotalSeconds / 3600),
		(unsigned long long)((TotalSeconds / 60) % 60),
		(unsigned long long)(TotalSeconds % 60));
}

static UINT64 ElapsedMsSince(UINT64 Start)
{
	if (gTickFreq.QuadPart == 0 || Start == 0)
	{
		return 0;
	}
	UINT64 Now = NowQpc();
	if (Now <= Start)
	{
		return 0;
	}
	return (Now - Start) * 1000 / (UINT64)gTickFreq.QuadPart;
}

static BOOL WaitForVideoEncoderIdle(DWORD TimeoutMs)
{
	UINT64 Start = NowQpc();
	for (;;)
	{
		LONG Busy = InterlockedCompareExchange(&gVideoEncoderBusyCount, 0, 0);
		if (Busy == 0)
		{
			return TRUE;
		}

		if (ElapsedMsSince(Start) >= TimeoutMs)
		{
			return FALSE;
		}
		WaitOnAddress((PVOID)&gVideoEncoderBusyCount, &Busy, sizeof(Busy), 50);
	}
}

static BOOL EnterAudioEncodeLockWithTimeout(DWORD TimeoutMs)
{
	UINT64 Start = NowQpc();
	for (;;)
	{
		if (TryEnterCriticalSection(&gAudioEncodeLock))
		{
			return TRUE;
		}
		if (ElapsedMsSince(Start) >= TimeoutMs)
		{
			return FALSE;
		}
		Sleep(1);
	}
}

static void HandleEncoderWriteFailure(void)
{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(L"encoder.write_failed");
#endif
	// The flag is already set by the caller; this only asks for the stop.
	PostMessageW(gWindow, WM_CAMSTUDIO_STOP_CAPTURE, 0, 0);
}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
static void AppendVideoEncoderWaitCountsTrace(LPCWSTR Stage)
{
	WCHAR Text[128];
	LONG TotalBusy = InterlockedCompareExchange(&gVideoEncoderBusyCount, 0, 0);
	LONG FrameBusy = InterlockedCompareExchange(&gVideoFrameEncodeBusyCount, 0, 0);
	LONG UpdateBusy = InterlockedCompareExchange(&gVideoUpdateEncodeBusyCount, 0, 0);
	StrFormat(Text, L"%ls total=%ld frame=%ld update=%ld", Stage, TotalBusy, FrameBusy, UpdateBusy);
	AppendStopTrace(Text);
}
#endif

static void DrainCapturedAudio(void)
{
	if (gEncoder.StartTime == 0)
	{
		return;
	}

	AudioCaptureData Data;
	while (gAudio.RecordClient && AudioCapture_GetData(&gAudio, &Data, gEncoder.StartTime))
	{
		AudioCapture_ReleaseData(&gAudio, &Data);
	}

	if (gMicAudio.RecordClient)
	{
		while (AudioCapture_GetData(&gMicAudio, &Data, gEncoder.StartTime))
		{
			AudioCapture_ReleaseData(&gMicAudio, &Data);
		}
	}

	if (gFallbackAudio.RecordClient)
	{
		while (AudioCapture_GetData(&gFallbackAudio, &Data, gEncoder.StartTime))
		{
			AudioCapture_ReleaseData(&gFallbackAudio, &Data);
		}
	}
}

static BOOL EnsureAudioMixBuffer(UINT32 Size)
{
	if (Size <= gAudioMixBufferSize)
	{
		return TRUE;
	}

	BYTE* Buffer = gAudioMixBuffer
		? HeapReAlloc(GetProcessHeap(), 0, gAudioMixBuffer, Size)
		: HeapAlloc(GetProcessHeap(), 0, Size);
	if (!Buffer)
	{
		return FALSE;
	}

	gAudioMixBuffer = Buffer;
	gAudioMixBufferSize = Size;
	return TRUE;
}

static void MixAudioFrames(BYTE* Output, const BYTE* System, const BYTE* Mic, UINT32 FrameCount, UINT32 Channels, UINT16 BitsPerSample, float MicGain, float MixScale)
{
	UINT32 SampleCount = FrameCount * Channels;
	if (BitsPerSample == 32)
	{
		float* Out = (float*)Output;
		const float* Sys = (const float*)System;
		const float* MicIn = (const float*)Mic;
		for (UINT32 Index = 0; Index < SampleCount; Index++)
		{
			float S = Sys ? Sys[Index] : 0.0f;
			float M = MicIn ? MicIn[Index] * MicGain : 0.0f;
			Out[Index] = fmaxf(-1.0f, fminf(1.0f, (S + M) * MixScale));
		}
	}
	else if (BitsPerSample == 16)
	{
		SHORT* Out = (SHORT*)Output;
		const SHORT* Sys = (const SHORT*)System;
		const SHORT* MicIn = (const SHORT*)Mic;
		for (UINT32 Index = 0; Index < SampleCount; Index++)
		{
			float S = Sys ? (float)Sys[Index] : 0.0f;
			float M = MicIn ? (float)MicIn[Index] * MicGain : 0.0f;
			float V = fmaxf(-32768.0f, fminf(32767.0f, (S + M) * MixScale));
			Out[Index] = (SHORT)V;
		}
	}
	else
	{
		if (System)
		{
			CopyMemory(Output, System, FrameCount * (Channels * BitsPerSample / 8));
		}
		else if (Mic)
		{
			CopyMemory(Output, Mic, FrameCount * (Channels * BitsPerSample / 8));
		}
		else
		{
			ZeroMemory(Output, FrameCount * (Channels * BitsPerSample / 8));
		}
	}
}

typedef struct
{
	BOOL Valid;
	AudioCapture* Capture;
	AudioCaptureData Data;
	BYTE* Samples;
	UINT32 FrameCount;
	UINT64 Time;
	UINT32 SampleRate;
	UINT32 BytesPerFrame;
}
PendingAudio;

static PendingAudio gPendingSystemAudio;
static PendingAudio gPendingMicAudio;
static PendingAudio gPendingFallbackAudio;

static void PendingAudio_Release(PendingAudio* Pending)
{
	if (Pending->Valid)
	{
		AudioCapture_ReleaseData(Pending->Capture, &Pending->Data);
		ZeroMemory(Pending, sizeof(*Pending));
	}
}

static float PendingAudio_Peak(const PendingAudio* Pending)
{
	if (!Pending->Valid || Pending->Capture == NULL || Pending->Capture->Format == NULL)
	{
		return 0.0f;
	}

	const WAVEFORMATEX* Format = Pending->Capture->Format;
	UINT32 Channels = Format->nChannels;
	UINT32 BytesPerSample = Format->wBitsPerSample / 8;
	float Peak = 0.0f;
	for (UINT32 Frame = 0; Frame < Pending->FrameCount; Frame++)
	{
		const BYTE* Sample = Pending->Samples + (SIZE_T)Frame * Format->nBlockAlign;
		for (UINT32 Channel = 0; Channel < Channels; Channel++)
		{
			float Value = AudioCapture__SamplePeak(Format, Sample);
			if (Value > Peak)
			{
				Peak = Value;
			}
			Sample += BytesPerSample;
		}
	}
	return Peak;
}

static void ResetPendingCapturedAudio(void)
{
	PendingAudio_Release(&gPendingSystemAudio);
	PendingAudio_Release(&gPendingMicAudio);
	PendingAudio_Release(&gPendingFallbackAudio);
}

static void PendingAudio_Advance(PendingAudio* Pending, UINT32 Frames)
{
	if (!Pending->Valid)
	{
		return;
	}

	if (Frames >= Pending->FrameCount)
	{
		PendingAudio_Release(Pending);
		return;
	}

	Pending->Samples += Frames * Pending->BytesPerFrame;
	Pending->FrameCount -= Frames;
	Pending->Time += (UINT64)Frames * gTickFreq.QuadPart / Pending->SampleRate;
}

static BOOL PendingAudio_Load(PendingAudio* Pending, AudioCapture* Capture)
{
	if (Pending->Valid)
	{
		return TRUE;
	}

	for (;;)
	{
		AudioCaptureData Data;
		if (!AudioCapture_GetData(Capture, &Data, gEncoder.StartTime))
		{
			return FALSE;
		}

		UINT64 Time = AdjustRecordingTime(Data.Time);
		UINT32 FrameCount = (UINT32)Data.Count;
		UINT32 SampleRate = Capture->Format->nSamplesPerSec;
		UINT32 BytesPerFrame = Capture->Format->nBlockAlign;
		BYTE* Samples = (BYTE*)Data.Samples;

		if (Time < gEncoder.StartTime)
		{
			UINT64 TimeToSkip = gEncoder.StartTime - Time;
			UINT32 FramesToSkip = (UINT32)((TimeToSkip * SampleRate - 1) / gTickFreq.QuadPart + 1);
			if (FramesToSkip < FrameCount)
			{
				Time += (UINT64)FramesToSkip * gTickFreq.QuadPart / SampleRate;
				FrameCount -= FramesToSkip;
				Samples += FramesToSkip * BytesPerFrame;
			}
			else
			{
				FrameCount = 0;
			}
		}

		if (FrameCount == 0)
		{
			AudioCapture_ReleaseData(Capture, &Data);
			continue;
		}

		Pending->Valid = TRUE;
		Pending->Capture = Capture;
		Pending->Data = Data;
		Pending->Samples = Samples;
		Pending->FrameCount = FrameCount;
		Pending->Time = Time;
		Pending->SampleRate = SampleRate;
		Pending->BytesPerFrame = BytesPerFrame;
		return TRUE;
	}
}

static BOOL SubmitMixedAudioSamples(const void* Samples, UINT32 Frames, UINT64 SourceTime, UINT32 SampleRate)
{
	if (Frames == 0)
	{
		return TRUE;
	}

	if (gAudioOutputTime == 0)
	{
		gAudioOutputTime = SourceTime;
		gAudioOutputRemainder = 0;
	}
	else if (gTickFreq.QuadPart != 0 &&
		SourceTime > gAudioOutputTime + (UINT64)AUDIO_CLOCK_GAP_MS * (UINT64)gTickFreq.QuadPart / 1000)
	{
		// The capture ring dropped a block or the device skipped one. Move the
		// output clock to the source time and leave the gap, instead of placing
		// the next block immediately after the previous one. Shortening the
		// audio timeline is what made audio creep ahead of video (B9).
		UINT64 Gap = SourceTime - gAudioOutputTime;
		gAudioClockJumpCount++;
		gAudioClockJumpTotalMs += MFllMulDiv(Gap, 1000, gTickFreq.QuadPart, 0);
		gAudioOutputTime = SourceTime;
		gAudioOutputRemainder = 0;
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		if (gAudioClockJumpCount <= 8)
		{
			WCHAR Text[128];
			StrFormat(Text, L"audio.clock_jump gap_ms=%llu total_ms=%llu",
				(unsigned long long)MFllMulDiv(Gap, 1000, gTickFreq.QuadPart, 0),
				(unsigned long long)gAudioClockJumpTotalMs);
			AppendStopTrace(Text);
		}
#endif
	}

	// Only enqueues; the writer call happens on the encoder thread.
	BOOL Accepted = Encoder_NewSamples(&gEncoder, Samples, Frames, gAudioOutputTime, gTickFreq.QuadPart);

	if (Accepted)
	{
		UINT64 Step = (UINT64)Frames * gTickFreq.QuadPart + gAudioOutputRemainder;
		gAudioOutputTime += Step / SampleRate;
		gAudioOutputRemainder = Step % SampleRate;
	}
	return Accepted;
}

static void EncodeCapturedAudio(BOOL DrainAll, UINT64 DeadlineQpc)
{
	if (gEncoder.StartTime == 0)
	{
		// we don't know when first video frame starts yet
		return;
	}

	BOOL HaveProcess = gAudio.RecordClient != NULL;
	BOOL HaveFallback = gFallbackAudio.RecordClient != NULL;
	BOOL HaveSystem = HaveProcess || HaveFallback;
	const WAVEFORMATEX* SystemFormat = HaveProcess ? gAudio.Format : (HaveFallback ? gFallbackAudio.Format : NULL);
	BOOL HaveMic = gMicAudio.RecordClient != NULL;
	BOOL CanMixMic = HaveMic
		&& HaveSystem
		&& SystemFormat
		&& gMicAudio.Format
		&& SystemFormat->nSamplesPerSec == gMicAudio.Format->nSamplesPerSec
		&& SystemFormat->nBlockAlign == gMicAudio.Format->nBlockAlign
		&& SystemFormat->nChannels == gMicAudio.Format->nChannels
		&& SystemFormat->wBitsPerSample == gMicAudio.Format->wBitsPerSample;

	if (HaveSystem && HaveMic && !CanMixMic)
	{
		HaveMic = FALSE;
	}

	// The 0.5 headroom follows the configuration, not whether both streams
	// happened to have a block this iteration. Scaling by data presence was
	// the 6 dB pump on every alignment split (B8).
	BOOL TwoStreamMix = HaveSystem && HaveMic;
	float MixScale = TwoStreamMix ? 0.5f : 1.0f;

	float MicGain = (float)min(200, gConfig.MicrophoneVolume) / 100.0f;
	PendingAudio* System = &gPendingSystemAudio;
	PendingAudio* Mic = &gPendingMicAudio;
	DWORD Iterations = 0;
	const DWORD MaxRealtimeIterations = 64;
	const UINT64 MixAlignTolerance = max(1ULL, gTickFreq.QuadPart / 100); // 10 msec keeps mic/system clocks from chattering

	for (;;)
	{
		if (!DrainAll && !gRecording)
		{
			break;
		}

		if (!DrainAll && ++Iterations > MaxRealtimeIterations)
		{
			break;
		}

		// Stop drains a backlog on the UI thread; a budget keeps a congested
		// encoder from turning that into a "Not responding" window.
		if (DrainAll && DeadlineQpc != 0 && NowQpc() >= DeadlineQpc)
		{
			break;
		}

		BOOL HaveProcessData = HaveProcess ? PendingAudio_Load(&gPendingSystemAudio, &gAudio) : FALSE;
		BOOL HaveFallbackData = HaveFallback ? PendingAudio_Load(&gPendingFallbackAudio, &gFallbackAudio) : FALSE;
		BOOL HaveSystemData = FALSE;

		if (HaveFallback)
		{
			DWORD Now = GetTickCount();
			float ProcessPeak = HaveProcessData ? PendingAudio_Peak(&gPendingSystemAudio) : 0.0f;
			float FallbackPeak = HaveFallbackData ? PendingAudio_Peak(&gPendingFallbackAudio) : 0.0f;

			if (ProcessPeak > PREFLIGHT_SIGNAL_LEVEL)
			{
				gFallbackLastProcessSignal = Now;
			}

			if (!gUsingFallbackAudio)
			{
				if (Now - gFallbackLastProcessSignal > 500 &&
					FallbackPeak > PREFLIGHT_SIGNAL_LEVEL)
				{
					gUsingFallbackAudio = TRUE;
				}
			}
			else if (ProcessPeak > PREFLIGHT_SIGNAL_LEVEL)
			{
				gUsingFallbackAudio = FALSE;
			}

			if (!HaveProcessData && !HaveFallbackData)
			{
				break;
			}

			BOOL UseFallback = gUsingFallbackAudio;
			if (UseFallback && !HaveFallbackData && HaveProcessData)
			{
				UseFallback = FALSE;
			}
			else if (!UseFallback && !HaveProcessData && HaveFallbackData)
			{
				UseFallback = TRUE;
			}

			if (UseFallback)
			{
				if (HaveProcessData)
				{
					PendingAudio_Release(&gPendingSystemAudio);
					HaveProcessData = FALSE;
				}
				System = &gPendingFallbackAudio;
				HaveSystemData = HaveFallbackData;
			}
			else
			{
				if (HaveFallbackData)
				{
					PendingAudio_Release(&gPendingFallbackAudio);
					HaveFallbackData = FALSE;
				}
				System = &gPendingSystemAudio;
				HaveSystemData = HaveProcessData;
			}
		}
		else
		{
			System = &gPendingSystemAudio;
			HaveSystemData = HaveProcess ? PendingAudio_Load(System, &gAudio) : FALSE;
		}

		BOOL HaveMicData = HaveMic ? PendingAudio_Load(Mic, &gMicAudio) : FALSE;
		if (!HaveSystemData && !HaveMicData)
		{
			break;
		}

		if (HaveSystemData && (!HaveMicData || System->Time + MixAlignTolerance < Mic->Time))
		{
			UINT32 Frames = System->FrameCount;
			if (HaveMicData)
			{
				UINT64 Delta = Mic->Time - System->Time;
				UINT32 FramesToMic = (UINT32)((Delta * System->SampleRate) / gTickFreq.QuadPart);
				if (FramesToMic == 0)
				{
					FramesToMic = 1;
				}
				Frames = min(Frames, FramesToMic);
			}

			// When both streams are configured, keep the same headroom on a
			// fragment that carries only the system stream. Otherwise the
			// level jumps 6 dB whenever the microphone falls behind.
			BOOL Accepted;
			if (MixScale != 1.0f && EnsureAudioMixBuffer(Frames * System->BytesPerFrame))
			{
				MixAudioFrames(gAudioMixBuffer, System->Samples, NULL, Frames,
					System->Capture->Format->nChannels, System->Capture->Format->wBitsPerSample,
					MicGain, MixScale);
				Accepted = SubmitMixedAudioSamples(gAudioMixBuffer, Frames, System->Time, System->SampleRate);
			}
			else
			{
				Accepted = SubmitMixedAudioSamples(System->Samples, Frames, System->Time, System->SampleRate);
			}
			if (!Accepted)
			{
				break;
			}
			PendingAudio_Advance(System, Frames);
			continue;
		}

		if (HaveMicData && (!HaveSystemData || Mic->Time + MixAlignTolerance < System->Time))
		{
			UINT32 Frames = Mic->FrameCount;
			if (HaveSystemData)
			{
				UINT64 Delta = System->Time - Mic->Time;
				UINT32 FramesToSystem = (UINT32)((Delta * Mic->SampleRate) / gTickFreq.QuadPart);
				if (FramesToSystem == 0)
				{
					FramesToSystem = 1;
				}
				Frames = min(Frames, FramesToSystem);
			}

			UINT32 MixSize = Frames * Mic->BytesPerFrame;
			if (EnsureAudioMixBuffer(MixSize))
			{
				MixAudioFrames(gAudioMixBuffer, NULL, Mic->Samples, Frames, Mic->Capture->Format->nChannels, Mic->Capture->Format->wBitsPerSample, MicGain, MixScale);
				BOOL Accepted = SubmitMixedAudioSamples(gAudioMixBuffer, Frames, Mic->Time, Mic->SampleRate);
				if (!Accepted)
				{
					break;
				}
				PendingAudio_Advance(Mic, Frames);
				continue;
			}
			PendingAudio_Advance(Mic, Frames);
			continue;
		}

		UINT32 Frames = min(System->FrameCount, Mic->FrameCount);
		UINT32 MixSize = Frames * System->BytesPerFrame;
		if (EnsureAudioMixBuffer(MixSize))
		{
			MixAudioFrames(gAudioMixBuffer, System->Samples, Mic->Samples, Frames, System->Capture->Format->nChannels, System->Capture->Format->wBitsPerSample, MicGain, MixScale);
			BOOL Accepted = SubmitMixedAudioSamples(gAudioMixBuffer, Frames, System->Time, System->SampleRate);
			if (!Accepted)
			{
				break;
			}
			PendingAudio_Advance(System, Frames);
			PendingAudio_Advance(Mic, Frames);
			continue;
		}
		PendingAudio_Advance(System, Frames);
		PendingAudio_Advance(Mic, Frames);
	}

	if (DrainAll)
	{
		ResetPendingCapturedAudio();
	}
}

static DWORD WINAPI AudioEncodeThreadProc(LPVOID Arg)
{
	UNREFERENCED_PARAMETER(Arg);

	for (;;)
	{
		DWORD Wait = WaitForSingleObject(gAudioEncodeEvent, INFINITE);
		if (Wait != WAIT_OBJECT_0)
		{
			break;
		}
		if (gAudioEncodeThreadStop)
		{
			break;
		}

		if (InterlockedExchange(&gAudioEncodeRequested, 0))
		{
			EnterCriticalSection(&gAudioEncodeLock);
			if (gRecording)
			{
				if (gRecordingPaused)
				{
					DrainCapturedAudio();
				}
				else
				{
					EncodeCapturedAudio(FALSE, 0);
				}
			}
			LeaveCriticalSection(&gAudioEncodeLock);
		}
	}

	return 0;
}

static DWORD WINAPI VideoUpdateThreadProc(LPVOID Arg)
{
	UNREFERENCED_PARAMETER(Arg);

	for (;;)
	{
		DWORD Wait = WaitForSingleObject(gVideoUpdateEvent, INFINITE);
		if (Wait != WAIT_OBJECT_0)
		{
			break;
		}
		if (gVideoUpdateThreadStop)
		{
			break;
		}

		if (InterlockedExchange(&gVideoUpdateRequested, 0))
		{
			LARGE_INTEGER Time;
			QueryPerformanceCounter(&Time);
			BOOL DoUpdate = FALSE;
			BOOL WriteFailed = FALSE;
			UINT64 RecordingTime = 0;
			UINT64 FreshCaptureThreshold = max(1ULL, gTickFreq.QuadPart / 4); // 250 msec
			EnterCriticalSection(&gVideoEncodeLock);
			if (gRecording && !gRecordingPaused)
			{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
				if (gTickFreq.QuadPart != 0 && (UINT64)Time.QuadPart >= gDiagTraceNextHeartbeat)
				{
					AppendStopTrace(L"heartbeat.video_update");
					gDiagTraceNextHeartbeat = (UINT64)Time.QuadPart + gTickFreq.QuadPart;
				}
#endif
				ApplyAudioPressureGovernor();
				RecordingTime = AdjustRecordingTime(Time.QuadPart);
				if (GetAudioBufferPressurePercent() < 50)
				{
					if (gRecordingLastFrame == 0 || (int64_t)(RecordingTime - gRecordingLastFrame) >= (int64_t)FreshCaptureThreshold)
					{
						// Claim the busy count while still holding gVideoEncodeLock:
						// StopRecording serialises on this lock before it waits for the
						// counter, so a tick that starts here can no longer be missed.
						BeginVideoEncoderWork(&gVideoUpdateEncodeBusyCount);
						DoUpdate = TRUE;
					}
				}
			}
			LeaveCriticalSection(&gVideoEncodeLock);
			if (DoUpdate)
			{
				Encoder_Update(&gEncoder, RecordingTime, gTickFreq.QuadPart);
				WriteFailed = InterlockedCompareExchange(&gEncoder.WriteFailed, 0, 0) != 0;
				if (WriteFailed)
				{
					// Record it before releasing the busy count: stop reads this
					// flag only after the count reaches zero.
					InterlockedExchange(&gRecordingWriteFailed, 1);
				}
				EndVideoEncoderWork(&gVideoUpdateEncodeBusyCount);
			}
			if (WriteFailed)
			{
				HandleEncoderWriteFailure();
			}

			// The encoder thread is the only place a writer call can block. If
			// it stops making progress with work waiting, end the recording
			// instead of silently dropping everything from here on.
			if (gRecording && InterlockedCompareExchange(&gRecordingEncoderStalled, 0, 0) == 0 && Encoder_IsStalled(&gEncoder))
			{
				InterlockedExchange(&gRecordingEncoderStalled, 1);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
				{
					WCHAR Text[128];
					StrFormat(Text, L"encoder.stalled stage=%ls queue=%d",
						Encoder_StageName((int)InterlockedCompareExchange(&gEncoder.WorkerStage, 0, 0)),
						Encoder__QueueDepth(&gEncoder));
					AppendStopTrace(Text);
				}
#endif
				PostMessageW(gWindow, WM_CAMSTUDIO_STOP_CAPTURE, 0, 0);
			}
		}
	}

	return 0;
}

static void TogglePauseRecording(void)
{
	LARGE_INTEGER Time;
	QueryPerformanceCounter(&Time);

	if (!gRecordingPaused)
	{
		gRecordingPaused = TRUE;
		gRecordingPauseStartTime = Time.QuadPart;
		Tray__StopClock();
	}
	else
	{
		gRecordingPaused = FALSE;
		gRecordingPausedTime += Time.QuadPart - gRecordingPauseStartTime;
		gRecordingPauseStartTime = 0;
		Tray__StartClock();
	}

	UpdateTrayIcon(GetCurrentTrayIcon());
	UpdateRecordingTrayTitle();
}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
static BOOL GetRunTracePath(WCHAR* Path, size_t PathCount)
{
	DWORD Length = GetModuleFileNameW(NULL, Path, (DWORD)PathCount);
	if (Length == 0 || Length >= PathCount)
	{
		return FALSE;
	}
	if (!PathRemoveFileSpecW(Path))
	{
		return FALSE;
	}
	if (!PathAppendW(Path, L"camstudio-runtrace.txt"))
	{
		return FALSE;
	}
	return TRUE;
}

static BOOL GetStopTracePath(WCHAR* Path, size_t PathCount)
{
	// Built once at the start of the recording (BuildRecordingTracePath). Deriving
	// it here used to fail twice over: the path was formatted with StrFormat,
	// which sizes the buffer with _countof and therefore wrote 4 characters
	// ("C:\V") through a pointer, so no stop trace was ever written; and it
	// followed gRecordingTempPath, which changes at the rename, so a working
	// version would have split one recording across two files.
	if (gRecordingTracePath[0] == 0)
	{
		return FALSE;
	}
	if (PathCount == 0 || wcslen(gRecordingTracePath) >= PathCount)
	{
		return FALSE;
	}
	StrCpyNW(Path, gRecordingTracePath, (int)PathCount);
	return TRUE;
}

static void BuildRecordingTracePath(void)
{
	static const WCHAR Suffix[] = L".stoptrace.txt";

	gRecordingTracePath[0] = 0;
	if (gRecordingPath[0] == 0)
	{
		return;
	}
	StrCpyNW(gRecordingTracePath, gRecordingPath, _countof(gRecordingTracePath));
	StrCatBuffW(gRecordingTracePath, Suffix, (int)_countof(gRecordingTracePath));
}

static void AppendTraceFile(LPCWSTR Path, LPCWSTR Stage)
{
	if (Path == NULL || Path[0] == 0)
	{
		return;
	}

	// Cap a trace at 4 MB and keep one backup, so an opt-in run trace cannot
	// grow forever between cleanups.
	WIN32_FILE_ATTRIBUTE_DATA Attributes;
	if (GetFileAttributesExW(Path, GetFileExInfoStandard, &Attributes))
	{
		UINT64 Size = ((UINT64)Attributes.nFileSizeHigh << 32) | Attributes.nFileSizeLow;
		if (Size > 4ULL * 1024 * 1024)
		{
			WCHAR OldPath[MAX_PATH];
			if (lstrlenW(Path) + 4 < _countof(OldPath))
			{
				StrCpyW(OldPath, Path);
				StrCatW(OldPath, L".old");
				MoveFileExW(Path, OldPath, MOVEFILE_REPLACE_EXISTING);
			}
		}
	}

	HANDLE File = CreateFileW(Path, GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_WRITE_THROUGH, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		return;
	}
	SetFilePointer(File, 0, NULL, FILE_END);

	LARGE_INTEGER Time;
	QueryPerformanceCounter(&Time);

	WCHAR Text[256];
	StrFormat(Text, L"%llu %ls\r\n", (unsigned long long)Time.QuadPart, Stage);

	char Utf8[512];
	int Utf8Len = WideCharToMultiByte(CP_UTF8, 0, Text, -1, Utf8, sizeof(Utf8), NULL, NULL);
	if (Utf8Len > 1)
	{
		DWORD Written = 0;
		WriteFile(File, Utf8, Utf8Len - 1, &Written, NULL);
		FlushFileBuffers(File);
	}

	CloseHandle(File);
}

static void AppendStopTrace(LPCWSTR Stage)
{
	// Diagnostics are opt-in. Counters still run; nothing is written to disk
	// unless the user asked for troubleshooting logs (B12).
	if (!gConfig.WriteDiagnostics)
	{
		return;
	}
	WCHAR Path[MAX_PATH];
	if (GetRunTracePath(Path, _countof(Path)))
	{
		AppendTraceFile(Path, Stage);
	}
	if (GetStopTracePath(Path, _countof(Path)))
	{
		AppendTraceFile(Path, Stage);
	}
}

static void DeleteStopTrace(void)
{
	// Keep stop traces on disk while this investigation is active.
}

// Mark a CLI one-shot as having ended with a problem, so scripts can tell it
// apart from a normal save without opening the file. The first mark wins.
static void NoteRecordingProblem(void)
{
	if (gCliOneShot && gExitCode == 0)
	{
		gExitCode = CLI_EXIT_RECORDING_PROBLEM;
	}
}

UINT CamStudio_ShowMessage(LPCWSTR Text, LPCWSTR Caption, UINT Type)
{
	if (!gCliOneShot)
	{
		return MessageBoxW(NULL, Text, Caption, Type);
	}

	// A one-shot has nobody to dismiss a dialog, so printing the message and
	// returning is the difference between "automation always exits" and "the
	// script waits forever". CONOUT$ only exists when a console is attached
	// (see WinMain); when it is not, the trace line is the record.
	HANDLE Console = CreateFileW(L"CONOUT$", GENERIC_WRITE,
		FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
	if (Console != INVALID_HANDLE_VALUE)
	{
		WCHAR Line[2048];
		DWORD Written = 0;
		StrFormat(Line, L"%ls: %ls", Caption, Text);
		WriteConsoleW(Console, Line, (DWORD)lstrlenW(Line), &Written, NULL);
		WriteConsoleW(Console, L"\r\n", 2, &Written, NULL);
		CloseHandle(Console);
	}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	{
		WCHAR Line[256];
		StrFormat(Line, L"cli.message caption=%ls", Caption);
		AppendStopTrace(Line);
	}
#endif
	return IDOK;
}

static void WriteCaptureDiagnosticsSidecar(void)
{
	if (!gConfig.WriteDiagnostics)
	{
		return;
	}
	if (gRecordingPath[0] == 0)
	{
		return;
	}

	WCHAR DiagPath[MAX_PATH];
	StrFormat(DiagPath, L"%ls.diag.txt", gRecordingPath);

	HANDLE File = CreateFileW(DiagPath, GENERIC_WRITE, FILE_SHARE_READ, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		return;
	}

	EncoderDiagnostics EncDiag = { 0 };
	AudioCaptureDiagnostics SysDiag = { 0 };
	AudioCaptureDiagnostics MicDiag = { 0 };
	BOOL ActiveSystemAudio = gAudio.RecordClient != NULL;
	BOOL ActiveMicAudio = gMicAudio.RecordClient != NULL;
	Encoder_GetDiagnostics(&gEncoder, &EncDiag);
	if (ActiveSystemAudio)
	{
		AudioCapture_GetDiagnostics(&gAudio, &SysDiag);
	}
	if (ActiveMicAudio)
	{
		AudioCapture_GetDiagnostics(&gMicAudio, &MicDiag);
	}

	UINT64 MaxCallbackGapMsec = 0;
	if (gTickFreq.QuadPart != 0)
	{
		MaxCallbackGapMsec = MFllMulDiv(gDiagFrameCallbackMaxGap, 1000, gTickFreq.QuadPart, 0);
	}
	UINT64 CallbackWorkAvgUs = 0;
	UINT64 CallbackIntervalAvgUs = 0;
	if (gTickFreq.QuadPart != 0 && gDiagFrameWorkCount != 0)
	{
		CallbackWorkAvgUs = MFllMulDiv(gDiagFrameWorkTotal, 1000000,
			gTickFreq.QuadPart * (LONGLONG)gDiagFrameWorkCount, 0);
		if (gDiagFrameWorkCount > 1)
		{
			CallbackIntervalAvgUs = MFllMulDiv(gDiagFrameIntervalTotal, 1000000,
				gTickFreq.QuadPart * (LONGLONG)(gDiagFrameWorkCount - 1), 0);
		}
	}

	WCHAR Text[2048];
	StrFormat(Text,
		L"config_capture_audio=%u\r\n"
		L"config_capture_microphone=%u\r\n"
		L"config_application_local_audio=%u\r\n"
		L"active_system_audio=%u\r\n"
		L"active_microphone=%u\r\n"
		L"frame_callback_count=%llu\r\n"
		L"frame_callback_max_gap_ms=%llu\r\n"
		L"frame_callback_work_avg_us=%llu\r\n"
		L"frame_callback_interval_avg_us=%llu\r\n"
		L"video_duplicate_frames=%llu\r\n"
		L"video_stream_ticks=%llu\r\n"
		L"video_sample_wait_failures=%llu\r\n"
		L"audio_backpressure_events=%llu\r\n"
		L"mic_backpressure_events=%llu\r\n"
		L"encoder_audio_dropped=%llu\r\n"
		L"encoder_mic_dropped=%llu\r\n"
		L"audio_clock_jump_count=%llu\r\n"
		L"audio_clock_jump_total_ms=%llu\r\n"
		L"audio_overflow_count=%llu\r\n"
		L"audio_near_overflow_count=%llu\r\n"
		L"audio_max_buffered_bytes=%u\r\n"
		L"mic_overflow_count=%llu\r\n"
		L"mic_near_overflow_count=%llu\r\n"
		L"mic_max_buffered_bytes=%u\r\n",
		gConfig.CaptureAudio ? 1u : 0u,
		gConfig.CaptureMicrophone ? 1u : 0u,
		gConfig.ApplicationLocalAudio ? 1u : 0u,
		ActiveSystemAudio ? 1u : 0u,
		ActiveMicAudio ? 1u : 0u,
		(unsigned long long)gDiagFrameCallbackCount,
		(unsigned long long)MaxCallbackGapMsec,
		(unsigned long long)CallbackWorkAvgUs,
		(unsigned long long)CallbackIntervalAvgUs,
		(unsigned long long)EncDiag.VideoDuplicateFrames,
		(unsigned long long)EncDiag.VideoStreamTicks,
		(unsigned long long)EncDiag.VideoSampleWaitFailures,
		(unsigned long long)EncDiag.AudioBackpressure,
		(unsigned long long)EncDiag.MicBackpressure,
		(unsigned long long)EncDiag.AudioDropped,
		(unsigned long long)EncDiag.MicDropped,
		(unsigned long long)gAudioClockJumpCount,
		(unsigned long long)gAudioClockJumpTotalMs,
		(unsigned long long)SysDiag.OverflowCount,
		(unsigned long long)SysDiag.NearOverflowCount,
		SysDiag.MaxBufferedBytes,
		(unsigned long long)MicDiag.OverflowCount,
		(unsigned long long)MicDiag.NearOverflowCount,
		MicDiag.MaxBufferedBytes);

	char Utf8[4096];
	int Utf8Len = WideCharToMultiByte(CP_UTF8, 0, Text, -1, Utf8, sizeof(Utf8), NULL, NULL);
	if (Utf8Len > 1)
	{
		DWORD Written = 0;
		WriteFile(File, Utf8, Utf8Len - 1, &Written, NULL);
	}

	CloseHandle(File);
}
#endif

// --- recording manifest (C4) and post-recording summary (C3) ----------------
//
// Both are built from the same RecordingResult. The manifest is part of the
// recording, so it is written for every final .mp4, including a CLI one-shot.
// The summary is interactive only and never gets in the way of automation.

static void Recording__ReadFileSize(RecordingResult* Result)
{
	WIN32_FILE_ATTRIBUTE_DATA Attributes;
	Result->SizeBytes = 0;
	if (GetFileAttributesExW(Result->Path, GetFileExInfoStandard, &Attributes))
	{
		ULARGE_INTEGER Size = { .LowPart = Attributes.nFileSizeLow, .HighPart = Attributes.nFileSizeHigh };
		Result->SizeBytes = Size.QuadPart;
	}
}

static void Recording__FormatIsoUtc(FILETIME Time, WCHAR* Out, size_t Count)
{
	SYSTEMTIME Utc;
	ULARGE_INTEGER Value = { .LowPart = Time.dwLowDateTime, .HighPart = Time.dwHighDateTime };
	if (!FileTimeToSystemTime(&Time, &Utc))
	{
		_snwprintf(Out, Count, L"");
		return;
	}
	UINT64 Milliseconds = (Value.QuadPart / 10000) % 1000;
	_snwprintf(Out, Count, L"%04u-%02u-%02uT%02u:%02u:%02u.%03lluZ",
		Utc.wYear, Utc.wMonth, Utc.wDay, Utc.wHour, Utc.wMinute, Utc.wSecond,
		(unsigned long long)Milliseconds);
}

static void Recording__FormatDuration(UINT64 Milliseconds, WCHAR* Out, size_t Count)
{
	UINT64 TotalSeconds = Milliseconds / 1000;
	_snwprintf(Out, Count, L"%02llu:%02llu:%02llu",
		(unsigned long long)(TotalSeconds / 3600),
		(unsigned long long)((TotalSeconds / 60) % 60),
		(unsigned long long)(TotalSeconds % 60));
}

static void Recording__FormatFps(DWORD Num, DWORD Den, WCHAR* Out, size_t Count)
{
	if (Den == 0)
	{
		_snwprintf(Out, Count, L"unknown");
	}
	else if (Num % Den == 0)
	{
		_snwprintf(Out, Count, L"%u fps", Num / Den);
	}
	else
	{
		_snwprintf(Out, Count, L"%.2f fps", (double)Num / (double)Den);
	}
}

static LPCWSTR Recording__VideoCodecName(DWORD Codec)
{
	switch (Codec)
	{
	case CONFIG_VIDEO_H264: return L"H.264";
	case CONFIG_VIDEO_H265: return L"H.265/HEVC";
	case CONFIG_VIDEO_AV1:  return L"AV1";
	}
	return L"Unknown";
}

static LPCWSTR Recording__AudioCodecName(DWORD Codec)
{
	return Codec == CONFIG_AUDIO_FLAC ? L"FLAC" : L"AAC";
}

static LPCWSTR Recording__ProfileName(DWORD Profile)
{
	switch (Profile)
	{
	case CONFIG_VIDEO_BASE:    return L"Base";
	case CONFIG_VIDEO_MAIN:    return L"Main";
	case CONFIG_VIDEO_HIGH:    return L"High";
	case CONFIG_VIDEO_MAIN_10: return L"Main 10";
	}
	return L"Unknown";
}

static LPCWSTR Recording__VideoCodecJson(DWORD Codec)
{
	switch (Codec)
	{
	case CONFIG_VIDEO_H264: return L"h264";
	case CONFIG_VIDEO_H265: return L"hevc";
	case CONFIG_VIDEO_AV1:  return L"av1";
	}
	return L"unknown";
}

static LPCWSTR Recording__AudioCodecJson(DWORD Codec)
{
	return Codec == CONFIG_AUDIO_FLAC ? L"flac" : L"aac";
}

static LPCWSTR Recording__ProfileJson(DWORD Profile)
{
	switch (Profile)
	{
	case CONFIG_VIDEO_BASE:    return L"base";
	case CONFIG_VIDEO_MAIN:    return L"main";
	case CONFIG_VIDEO_HIGH:    return L"high";
	case CONFIG_VIDEO_MAIN_10: return L"main10";
	}
	return L"unknown";
}

static LPCWSTR Recording__CaptureModeJson(DWORD Mode)
{
	switch (Mode)
	{
	case HOT_RECORD_WINDOW:  return L"window";
	case HOT_RECORD_MONITOR: return L"monitor";
	case HOT_RECORD_REGION:  return L"region";
	}
	return L"unknown";
}

// Small JSON writer. The manifest is a few KB, so a stack buffer and append
// helpers are simpler and safer than a chain of _snwprintf calls per field.
typedef struct
{
	char* Data;
	size_t Capacity;
	size_t Length;
	BOOL Ok;
}
JsonBuffer;

static void Json__Append(JsonBuffer* Json, const char* Text)
{
	if (!Json->Ok)
	{
		return;
	}
	size_t TextLength = strlen(Text);
	if (Json->Length + TextLength + 1 > Json->Capacity)
	{
		Json->Ok = FALSE;
		return;
	}
	CopyMemory(Json->Data + Json->Length, Text, TextLength);
	Json->Length += TextLength;
	Json->Data[Json->Length] = 0;
}

static void Json__Format(JsonBuffer* Json, const char* Format, ...)
{
	if (!Json->Ok)
	{
		return;
	}
	va_list Args;
	va_start(Args, Format);
	int Written = _vsnprintf_s(Json->Data + Json->Length, Json->Capacity - Json->Length, _TRUNCATE, Format, Args);
	va_end(Args);
	if (Written < 0)
	{
		Json->Ok = FALSE;
		return;
	}
	Json->Length += (size_t)Written;
}

static void Json__WideString(JsonBuffer* Json, LPCWSTR Text)
{
	if (!Json->Ok)
	{
		return;
	}
	if (Text == NULL)
	{
		Json__Append(Json, "null");
		return;
	}

	char Utf8[2048];
	int Utf8Count = WideCharToMultiByte(CP_UTF8, 0, Text, -1, Utf8, sizeof(Utf8), NULL, NULL);
	if (Utf8Count <= 1)
	{
		Json__Append(Json, "\"\"");
		return;
	}

	Json__Append(Json, "\"");
	for (int Index = 0; Index < Utf8Count - 1; Index++)
	{
		unsigned char Char = (unsigned char)Utf8[Index];
		switch (Char)
		{
		case '"':  Json__Append(Json, "\\\""); break;
		case '\\': Json__Append(Json, "\\\\"); break;
		case '\b': Json__Append(Json, "\\b"); break;
		case '\f': Json__Append(Json, "\\f"); break;
		case '\n': Json__Append(Json, "\\n"); break;
		case '\r': Json__Append(Json, "\\r"); break;
		case '\t': Json__Append(Json, "\\t"); break;
		default:
			if (Char < 0x20)
			{
				Json__Format(Json, "\\u%04x", (unsigned)Char);
			}
			else
			{
				char Byte[2] = { (char)Char, 0 };
				Json__Append(Json, Byte);
			}
			break;
		}
	}
	Json__Append(Json, "\"");
}

static void Json__UInt(JsonBuffer* Json, BOOL Known, UINT64 Value)
{
	if (Known)
	{
		Json__Format(Json, "%llu", (unsigned long long)Value);
	}
	else
	{
		Json__Append(Json, "null");
	}
}

static void Json__Bool(JsonBuffer* Json, BOOL Known, BOOL Value)
{
	if (!Known)
	{
		Json__Append(Json, "null");
	}
	else
	{
		Json__Append(Json, Value ? "true" : "false");
	}
}

static void Json__Fps(JsonBuffer* Json, BOOL Known, DWORD Num, DWORD Den)
{
	if (!Known || Den == 0)
	{
		Json__Append(Json, "null");
	}
	else if (Num % Den == 0)
	{
		Json__Format(Json, "%u", Num / Den);
	}
	else
	{
		Json__Format(Json, "%.2f", (double)Num / (double)Den);
	}
}

static BOOL Recording__BuildManifestJson(const RecordingResult* Result, const char* Sha256,
	char* Buffer, size_t Capacity)
{
	JsonBuffer Json = { Buffer, Capacity, 0, TRUE };
	WCHAR StartedAt[32] = L"";
	WCHAR EndedAt[32] = L"";
	if (Result->TimingKnown)
	{
		Recording__FormatIsoUtc(Result->StartedAt, StartedAt, _countof(StartedAt));
		Recording__FormatIsoUtc(Result->EndedAt, EndedAt, _countof(EndedAt));
	}

	Buffer[0] = 0;
	Json__Append(&Json, "{\n");
	Json__Append(&Json, "  \"schema_version\": 1,\n");
	Json__Append(&Json, "  \"app\": \"CamStudio\",\n");
	Json__Format(&Json, "  \"app_version\": \"%s\",\n", CAMSTUDIO_VERSION);
	Json__Append(&Json, "  \"result\": ");
	Json__WideString(&Json, Result->Result);
	Json__Append(&Json, ",\n");

	Json__Append(&Json, "  \"file\": {\n");
	Json__Append(&Json, "    \"path\": ");
	Json__WideString(&Json, Result->Path);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"name\": ");
	Json__WideString(&Json, PathFindFileNameW(Result->Path));
	Json__Append(&Json, ",\n");
	Json__Format(&Json, "    \"size_bytes\": %llu,\n", (unsigned long long)Result->SizeBytes);
	Json__Format(&Json, "    \"sha256\": \"%s\"\n", Sha256);
	Json__Append(&Json, "  },\n");

	Json__Append(&Json, "  \"started_at\": ");
	if (Result->TimingKnown) { Json__WideString(&Json, StartedAt); } else { Json__Append(&Json, "null"); }
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "  \"ended_at\": ");
	if (Result->TimingKnown) { Json__WideString(&Json, EndedAt); } else { Json__Append(&Json, "null"); }
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "  \"duration_ms\": ");
	Json__UInt(&Json, Result->TimingKnown, Result->DurationMs);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "  \"paused_ms\": ");
	Json__UInt(&Json, Result->TimingKnown, Result->PausedMs);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "  \"capture_mode\": ");
	if (Result->TimingKnown) { Json__WideString(&Json, Recording__CaptureModeJson(Result->CaptureMode)); }
	else { Json__Append(&Json, "null"); }
	Json__Append(&Json, ",\n");

	Json__Append(&Json, "  \"video\": {\n");
	Json__Append(&Json, "    \"codec\": ");
	if (Result->VideoKnown) { Json__WideString(&Json, Recording__VideoCodecJson(Result->VideoCodec)); }
	else { Json__Append(&Json, "null"); }
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"profile\": ");
	if (Result->VideoKnown) { Json__WideString(&Json, Recording__ProfileJson(Result->VideoProfile)); }
	else { Json__Append(&Json, "null"); }
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"width\": ");
	Json__UInt(&Json, Result->VideoKnown, Result->Width);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"height\": ");
	Json__UInt(&Json, Result->VideoKnown, Result->Height);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"fps\": ");
	Json__Fps(&Json, Result->VideoKnown, Result->FpsNum, Result->FpsDen);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"frames\": ");
	Json__UInt(&Json, Result->VideoKnown, Result->Frames);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"dropped_frames\": ");
	Json__UInt(&Json, Result->VideoKnown, Result->DroppedFrames);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"hardware_encoder\": ");
	Json__Bool(&Json, Result->VideoKnown, Result->HardwareEncoder);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"fragmented\": ");
	Json__Bool(&Json, Result->VideoKnown, Result->Fragmented);
	Json__Append(&Json, "\n");
	Json__Append(&Json, "  },\n");

	Json__Append(&Json, "  \"audio\": {\n");
	BOOL HaveAudioSettings = Result->AudioKnown && Result->HaveAudio;
	Json__Append(&Json, "    \"codec\": ");
	if (HaveAudioSettings) { Json__WideString(&Json, Recording__AudioCodecJson(Result->AudioCodec)); }
	else { Json__Append(&Json, "null"); }
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"sample_rate\": ");
	Json__UInt(&Json, HaveAudioSettings, Result->AudioSampleRate);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"channels\": ");
	Json__UInt(&Json, HaveAudioSettings, Result->AudioChannels);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"microphone\": ");
	Json__Bool(&Json, Result->AudioKnown, Result->Microphone);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"system_audio\": ");
	Json__Bool(&Json, Result->AudioKnown, Result->SystemAudio);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"dropped_audio\": ");
	Json__UInt(&Json, Result->AudioKnown, Result->DroppedAudio);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"dropped_audio_encoder\": ");
	Json__UInt(&Json, Result->AudioKnown, Result->DroppedAudioEncoder);
	Json__Append(&Json, ",\n");
	Json__Append(&Json, "    \"dropped_audio_capture\": ");
	Json__UInt(&Json, Result->AudioKnown, Result->DroppedAudioCapture);
	Json__Append(&Json, "\n");
	Json__Append(&Json, "  }\n");
	Json__Append(&Json, "}\n");

	return Json.Ok;
}

static BOOL Recording__Sha256File(LPCWSTR Path, char* OutHex)
{
	BCRYPT_ALG_HANDLE Algorithm = NULL;
	BCRYPT_HASH_HANDLE Hash = NULL;
	HANDLE File = INVALID_HANDLE_VALUE;
	BYTE* Chunk = NULL;
	BYTE Digest[32];
	BOOL Ok = FALSE;
	DWORD ChunkSize = 1024 * 1024;
	DWORD Read = 0;
	int Index = 0;
	static const char Hex[] = "0123456789abcdef";

	OutHex[0] = 0;

	if (BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0)
	{
		goto done;
	}
	if (BCryptCreateHash(Algorithm, &Hash, NULL, 0, NULL, 0, 0) < 0)
	{
		goto done;
	}

	File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		goto done;
	}

	Chunk = (BYTE*)HeapAlloc(GetProcessHeap(), 0, ChunkSize);
	if (Chunk == NULL)
	{
		goto done;
	}

	for (;;)
	{
		if (!ReadFile(File, Chunk, ChunkSize, &Read, NULL))
		{
			goto done;
		}
		if (Read == 0)
		{
			break;
		}
		if (BCryptHashData(Hash, Chunk, Read, 0) < 0)
		{
			goto done;
		}
	}

	if (BCryptFinishHash(Hash, Digest, sizeof(Digest), 0) < 0)
	{
		goto done;
	}

	for (Index = 0; Index < (int)sizeof(Digest); Index++)
	{
		OutHex[Index * 2] = Hex[Digest[Index] >> 4];
		OutHex[Index * 2 + 1] = Hex[Digest[Index] & 0x0F];
	}
	OutHex[sizeof(Digest) * 2] = 0;
	Ok = TRUE;

done:
	if (Chunk != NULL)
	{
		HeapFree(GetProcessHeap(), 0, Chunk);
	}
	if (File != INVALID_HANDLE_VALUE)
	{
		CloseHandle(File);
	}
	if (Hash != NULL)
	{
		BCryptDestroyHash(Hash);
	}
	if (Algorithm != NULL)
	{
		BCryptCloseAlgorithmProvider(Algorithm, 0);
	}
	return Ok;
}

static BOOL Recording__WriteFileAtomic(LPCWSTR FinalPath, const void* Data, DWORD Length)
{
	WCHAR TempPath[MAX_PATH];
	int TempLength = _snwprintf(TempPath, _countof(TempPath), L"%ls.tmp", FinalPath);
	if (TempLength < 0 || TempLength >= (int)_countof(TempPath))
	{
		return FALSE;
	}

	HANDLE File = CreateFileW(TempPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		return FALSE;
	}

	DWORD Written = 0;
	BOOL Ok = WriteFile(File, Data, Length, &Written, NULL) && Written == Length;
	if (Ok)
	{
		Ok = FlushFileBuffers(File);
	}
	CloseHandle(File);

	if (Ok)
	{
		Ok = MoveFileExW(TempPath, FinalPath, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
	}
	if (!Ok)
	{
		DeleteFileW(TempPath);
	}
	return Ok;
}

static BOOL Recording__WriteManifest(RecordingResult* Result)
{
	Result->ManifestPath[0] = 0;

	int ManifestLength = _snwprintf(Result->ManifestPath, _countof(Result->ManifestPath), L"%ls.json", Result->Path);
	if (ManifestLength < 0 || ManifestLength >= (int)_countof(Result->ManifestPath))
	{
		Result->ManifestPath[0] = 0;
		return FALSE;
	}

	char Sha256[65];
	if (!Recording__Sha256File(Result->Path, Sha256))
	{
		return FALSE;
	}

	char Json[8192];
	if (!Recording__BuildManifestJson(Result, Sha256, Json, sizeof(Json)))
	{
		return FALSE;
	}

	return Recording__WriteFileAtomic(Result->ManifestPath, Json, (DWORD)strlen(Json));
}

static void Recording__WriteCliWarning(LPCWSTR Text)
{
	HANDLE Output = GetStdHandle(STD_ERROR_HANDLE);
	BOOL CloseOutput = FALSE;
	if (Output == NULL || Output == INVALID_HANDLE_VALUE)
	{
		Output = CreateFileW(L"CONOUT$", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE,
			NULL, OPEN_EXISTING, 0, NULL);
		CloseOutput = TRUE;
	}
	if (Output == NULL || Output == INVALID_HANDLE_VALUE)
	{
		return;
	}

	WCHAR Line[1200];
	StrFormat(Line, L"CamStudio: warning: %ls\r\n", Text);
	DWORD Written = 0;
	if (GetFileType(Output) == FILE_TYPE_CHAR)
	{
		WriteConsoleW(Output, Line, (DWORD)lstrlenW(Line), &Written, NULL);
	}
	else
	{
		char Utf8[4096];
		int Utf8Length = WideCharToMultiByte(CP_UTF8, 0, Line, -1, Utf8, sizeof(Utf8), NULL, NULL);
		if (Utf8Length > 1)
		{
			WriteFile(Output, Utf8, (DWORD)(Utf8Length - 1), &Written, NULL);
		}
	}

	if (CloseOutput)
	{
		CloseHandle(Output);
	}
}

static void Recording__WarnManifestFailure(const RecordingResult* Result)
{
	WCHAR Text[1024];
	StrFormat(Text,
		L"The recording was saved, but its JSON manifest could not be written:\n\n%ls",
		Result->ManifestPath[0] ? Result->ManifestPath : Result->Path);

	if (gCliOneShot)
	{
		// A script may not have a visible console. Write to stderr so a
		// redirected run can still see the warning; the exit code stays 0.
		Recording__WriteCliWarning(Text);
	}
	else
	{
		ShowNotification(L"Recording saved, but its JSON manifest could not be written.", L"CamStudio", NIIF_WARNING);
	}

	Tray__SetProblem(L"manifest not written");

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(L"manifest.write_failed");
#endif
}

// Fill the shared result after the encoder has stopped and the file has its
// final name. Nothing here guesses: unknown values stay zero and are written as
// null by the manifest.
static void Recording__FillResult(RecordingResult* Result, BOOL StoppedEarly)
{
	ZeroMemory(Result, sizeof(*Result));
	StrCpyNW(Result->Path, gRecordingPath, _countof(Result->Path));
	Result->Result = StoppedEarly ? L"stopped_early" : L"ok";

	if (gRecordingSession.HaveStartedAt)
	{
		Result->StartedAt = gRecordingSession.StartedAt;
	}
	if (gRecordingHaveEndUtc)
	{
		Result->EndedAt = gRecordingEndUtc;
	}
	Result->TimingKnown = gRecordingSession.HaveStartedAt && gRecordingHaveEndUtc;
	Result->CaptureMode = gRecordingSession.CaptureMode;

	Result->VideoCodec = gRecordingSession.VideoCodec;
	Result->VideoProfile = gRecordingSession.VideoProfile;
	Result->HardwareEncoder = gRecordingSession.HardwareEncoder;
	Result->Fragmented = gRecordingSession.Fragmented;
	Result->Width = gEncoder.OutputWidth;
	Result->Height = gEncoder.OutputHeight;
	Result->FpsNum = gEncoder.FramerateNum;
	Result->FpsDen = gEncoder.FramerateDen;
	Result->VideoKnown = Result->Width != 0 && Result->Height != 0 && Result->FpsDen != 0;

	Result->AudioKnown = TRUE;
	Result->HaveAudio = gEncoder.AudioStreamIndex >= 0;
	Result->Microphone = gRecordingSession.Microphone;
	Result->SystemAudio = gRecordingSession.SystemAudio;
	if (Result->HaveAudio)
	{
		Result->AudioCodec = gRecordingSession.AudioCodec;
		Result->AudioChannels = gRecordingSession.AudioChannels;
		Result->AudioSampleRate = gRecordingSession.AudioSampleRate;
	}

	Result->Frames = atomic_load_explicit(&gEncoder.VideoFramesWritten, memory_order_relaxed);
	Result->DroppedFrames = gRecordingDroppedFrames;
	Result->DroppedAudioEncoder =
		atomic_load_explicit(&gEncoder.DiagAudioDropped, memory_order_relaxed) +
		atomic_load_explicit(&gEncoder.DiagMicDropped, memory_order_relaxed);
	Result->DroppedAudioCapture = gRecordingSystemAudioOverflow + gRecordingMicAudioOverflow;
	Result->DroppedAudio = Result->DroppedAudioEncoder + Result->DroppedAudioCapture;

	if (gTickFreq.QuadPart != 0)
	{
		Result->PausedMs = MFllMulDiv(gRecordingPausedTime, 1000, gTickFreq.QuadPart, 0);
	}

	// Container duration: the writer's last processed timestamp, raised to the
	// video capture end for video-only files. The writer timestamp covers the
	// audio tail and empty stream gaps; the capture end covers the last picture
	// when there is no audio.
	{
		LONGLONG EndUnits = gEncoder.FinalEndTime;
		// Video-only recordings have no audio tail. The writer's last processed
		// timestamp lags the last picture, so use the capture timeline as well;
		// that is what the container's movie header and Windows report. With
		// audio, the writer's audio timestamp is normally the longer one.
		if (gEncoder.StartTime != 0 && gEncoder.TimePeriod != 0 && gEncoder.VideoHaveLastFrame)
		{
			LONGLONG VideoEnd = (LONGLONG)MFllMulDiv(gEncoder.VideoLastTime - gEncoder.StartTime,
				MF_UNITS_PER_SECOND, gEncoder.TimePeriod, 0);
			VideoEnd += (LONGLONG)MFllMulDiv(gEncoder.FramerateDen, MF_UNITS_PER_SECOND, gEncoder.FramerateNum, 0);
			if (VideoEnd > EndUnits)
			{
				EndUnits = VideoEnd;
			}
		}
		if (EndUnits > 0)
		{
			Result->DurationMs = (UINT64)((EndUnits + 9999) / 10000);
		}
	}

	Recording__ReadFileSize(Result);
}

static void Recording__BuildSummaryText(const RecordingResult* Result, BOOL ManifestWritten,
	WCHAR* Text, size_t Count)
{
	WCHAR Duration[32] = L"unknown";
	WCHAR Fps[32] = L"unknown";
	WCHAR Size[64] = L"unknown";
	WCHAR AudioDetail[128] = L"";
	WCHAR AudioNote[160] = L"";
	WCHAR ProfileSuffix[32] = L"";
	WCHAR ManifestLine[512];

	if (Result->TimingKnown)
	{
		Recording__FormatDuration(Result->DurationMs, Duration, _countof(Duration));
	}
	Recording__FormatFps(Result->FpsNum, Result->FpsDen, Fps, _countof(Fps));
	if (Result->SizeBytes != 0)
	{
		_snwprintf(Size, _countof(Size), L"%.1f MB", (double)Result->SizeBytes / (1024.0 * 1024.0));
	}
	if (Result->VideoKnown)
	{
		_snwprintf(ProfileSuffix, _countof(ProfileSuffix), L" (%ls)", Recording__ProfileName(Result->VideoProfile));
	}
	if (Result->HaveAudio)
	{
		_snwprintf(AudioDetail, _countof(AudioDetail), L" (%ls, %.1f kHz, %ls)",
			Recording__AudioCodecName(Result->AudioCodec),
			(double)Result->AudioSampleRate / 1000.0,
			Result->AudioChannels == 1 ? L"mono" : L"stereo");
	}

	LPCWSTR AudioSources = L"None";
	if (Result->HaveAudio)
	{
		if (Result->Microphone && Result->SystemAudio)
		{
			AudioSources = L"Microphone + system audio";
		}
		else if (Result->Microphone)
		{
			AudioSources = L"Microphone";
		}
		else if (Result->SystemAudio)
		{
			AudioSources = L"System audio";
		}
	}

	if (Result->HaveAudio && Result->SystemAudio &&
		gConfig.ApplicationLocalAudio && Result->CaptureMode == HOT_RECORD_WINDOW &&
		gRecordingSystemAudioPeak <= PREFLIGHT_SIGNAL_LEVEL)
	{
		StrCpyW(AudioNote, L"\nNo app audio - for calls, turn Local Audio off.");
	}

	if (ManifestWritten)
	{
		_snwprintf(ManifestLine, _countof(ManifestLine), L"Manifest: %ls", PathFindFileNameW(Result->ManifestPath));
	}
	else
	{
		StrCpyW(ManifestLine, L"Manifest: not written (see warning)");
	}

	_snwprintf(Text, Count,
		L"%ls\n\n"
		L"Duration: %ls\n"
		L"Resolution: %ux%u\n"
		L"Frame rate: %ls\n"
		L"Codec: %ls%ls\n"
		L"Audio: %ls%ls%ls\n"
		L"Dropped frames: %llu\n"
		L"Dropped audio: %llu\n"
		L"Size: %ls\n\n"
		L"%ls",
		PathFindFileNameW(Result->Path),
		Duration,
		Result->Width, Result->Height,
		Fps,
		Recording__VideoCodecName(Result->VideoCodec), ProfileSuffix,
		AudioSources, AudioDetail, AudioNote,
		(unsigned long long)Result->DroppedFrames,
		(unsigned long long)Result->DroppedAudio,
		Size,
		ManifestLine);

	WCHAR CloudLine[128];
	Cloud__GetSummaryLine(CloudLine, _countof(CloudLine));
	if (CloudLine[0])
	{
		size_t Used = wcslen(Text);
		if (Used + 2 < Count)
		{
			Text[Used] = L'\n';
			StrCpyNW(Text + Used + 1, CloudLine, (int)(Count - Used - 1));
		}
	}
}

static void Recording__DeleteFromSummary(HWND Window)
{
	if (gSummaryPath[0] == 0)
	{
		return;
	}

	WCHAR Text[600];
	_snwprintf(Text, _countof(Text),
		L"Delete this recording?\n\n%ls\n\nThis cannot be undone.",
		gSummaryPath);
	if (MessageBoxW(Window, Text, L"Delete Recording",
		MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
	{
		return;
	}

	if (!DeleteFileW(gSummaryPath))
	{
		WCHAR Message[512];
		_snwprintf(Message, _countof(Message),
			L"Could not delete the recording.\n\nIf it is open in a player, close it and try again.\n\nError %u.",
			GetLastError());
		MessageBoxW(Window, Message, L"Delete Recording", MB_ICONERROR);
		return;
	}

	if (gSummaryManifestPath[0] != 0)
	{
		DeleteFileW(gSummaryManifestPath);
	}

	SetDlgItemTextW(Window, ID_SUMMARY_TEXT, L"Recording deleted.");
	EnableWindow(GetDlgItem(Window, ID_SUMMARY_OPEN), FALSE);
	EnableWindow(GetDlgItem(Window, ID_SUMMARY_FOLDER), FALSE);
	EnableWindow(GetDlgItem(Window, ID_SUMMARY_COPY), FALSE);
	EnableWindow(GetDlgItem(Window, ID_SUMMARY_DELETE), FALSE);
}

static void Recording__OpenFromSummary(HWND Window)
{
	if (gSummaryPath[0] == 0)
	{
		return;
	}
	if ((INT_PTR)ShellExecuteW(Window, L"open", gSummaryPath, NULL, NULL, SW_SHOWNORMAL) <= 32)
	{
		MessageBoxW(Window, L"Could not open the recording.", L"CamStudio", MB_ICONWARNING);
	}
}

static UINT Recording__GetWindowDpi(HWND Window)
{
	typedef UINT (WINAPI* GetDpiForWindowProc)(HWND);
	static GetDpiForWindowProc Proc;
	if (Proc == NULL)
	{
		Proc = (GetDpiForWindowProc)GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow");
	}
	UINT Dpi = Proc ? Proc(Window) : 0;
	return Dpi != 0 ? Dpi : 96;
}

static int Recording__ScaleForDpi(HWND Window, int Value)
{
	return MulDiv(Value, (int)Recording__GetWindowDpi(Window), 96);
}

// Size the summary to its actual text at the current monitor DPI. Dialog
// units alone made the window too tall at 200%, leaving a large empty area
// above the buttons. Measure with the dialog font and lay the controls out in
// pixels, then centre the finished window.
static void Recording__LayoutSummary(HWND Window)
{
	HWND Text = GetDlgItem(Window, ID_SUMMARY_TEXT);
	if (Text == NULL)
	{
		return;
	}

	HDC Dc = GetDC(Window);
	if (Dc == NULL)
	{
		return;
	}

	HFONT Font = (HFONT)SendMessageW(Text, WM_GETFONT, 0, 0);
	if (Font == NULL)
	{
		Font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
	}
	HGDIOBJ OldFont = NULL;
	if (Font != NULL)
	{
		OldFont = SelectObject(Dc, Font);
	}

	RECT TextRect = { 0, 0, 0, 0 };
	DrawTextW(Dc, gSummaryText, -1, &TextRect, DT_CALCRECT | DT_LEFT | DT_NOPREFIX | DT_EXPANDTABS);
	int TextWidth = TextRect.right - TextRect.left;
	int TextHeight = TextRect.bottom - TextRect.top;

	int MaxTextWidth = Recording__ScaleForDpi(Window, 700);
	if (TextWidth > MaxTextWidth)
	{
		TextRect = (RECT){ 0, 0, MaxTextWidth, 0 };
		DrawTextW(Dc, gSummaryText, -1, &TextRect,
			DT_CALCRECT | DT_LEFT | DT_NOPREFIX | DT_EXPANDTABS | DT_WORDBREAK);
		TextWidth = TextRect.right - TextRect.left;
		TextHeight = TextRect.bottom - TextRect.top;
	}

	if (OldFont != NULL)
	{
		SelectObject(Dc, OldFont);
	}
	ReleaseDC(Window, Dc);

	if (TextWidth <= 0 || TextHeight <= 0)
	{
		return;
	}

	int Padding = Recording__ScaleForDpi(Window, 8);
	int TextPad = Recording__ScaleForDpi(Window, 2);

	// The button row keeps its template widths; only its position changes.
	static const int ButtonIds[] =
	{
		ID_SUMMARY_OPEN,
		ID_SUMMARY_FOLDER,
		ID_SUMMARY_COPY,
		ID_SUMMARY_UPLOAD,
		ID_SUMMARY_DELETE,
		IDCANCEL,
	};

	RECT ButtonRects[ARRAYSIZE(ButtonIds)];
	for (size_t Index = 0; Index < ARRAYSIZE(ButtonIds); Index++)
	{
		HWND Button = GetDlgItem(Window, ButtonIds[Index]);
		if (Button == NULL)
		{
			return;
		}
		GetWindowRect(Button, &ButtonRects[Index]);
		MapWindowPoints(NULL, Window, (POINT*)&ButtonRects[Index], 2);
	}
	int ButtonHeight = ButtonRects[0].bottom - ButtonRects[0].top;
	int ButtonRowLeft = ButtonRects[0].left;
	int ButtonRowWidth = ButtonRects[ARRAYSIZE(ButtonRects) - 1].right - ButtonRowLeft;

	int ClientWidth = max(TextWidth, ButtonRowWidth) + 2 * Padding;
	int ClientHeight = Padding + TextHeight + TextPad + Padding + ButtonHeight + Padding;

	RECT WindowRect;
	RECT ClientRect;
	GetWindowRect(Window, &WindowRect);
	GetClientRect(Window, &ClientRect);
	int FrameWidth = (WindowRect.right - WindowRect.left) - ClientRect.right;
	int FrameHeight = (WindowRect.bottom - WindowRect.top) - ClientRect.bottom;
	int WindowWidth = ClientWidth + FrameWidth;
	int WindowHeight = ClientHeight + FrameHeight;

	int X = 0;
	int Y = 0;
	MONITORINFO MonitorInfo = { .cbSize = sizeof(MonitorInfo) };
	HMONITOR Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
	if (Monitor != NULL && GetMonitorInfoW(Monitor, &MonitorInfo))
	{
		int WorkWidth = MonitorInfo.rcWork.right - MonitorInfo.rcWork.left;
		int WorkHeight = MonitorInfo.rcWork.bottom - MonitorInfo.rcWork.top;
		X = MonitorInfo.rcWork.left + max(0, (WorkWidth - WindowWidth) / 2);
		Y = MonitorInfo.rcWork.top + max(0, (WorkHeight - WindowHeight) / 2);
	}

	SetWindowPos(Window, NULL, X, Y, WindowWidth, WindowHeight, SWP_NOZORDER | SWP_NOACTIVATE);

	SetWindowPos(Text, NULL, Padding, Padding, ClientWidth - 2 * Padding, TextHeight + TextPad,
		SWP_NOZORDER | SWP_NOACTIVATE);

	int RowX = Padding + max(0, (ClientWidth - 2 * Padding - ButtonRowWidth) / 2);
	int RowY = ClientHeight - Padding - ButtonHeight;
	for (size_t Index = 0; Index < ARRAYSIZE(ButtonIds); Index++)
	{
		HWND Button = GetDlgItem(Window, ButtonIds[Index]);
		int Width = ButtonRects[Index].right - ButtonRects[Index].left;
		SetWindowPos(Button, NULL,
			RowX + (ButtonRects[Index].left - ButtonRowLeft), RowY, Width, ButtonHeight,
			SWP_NOZORDER | SWP_NOACTIVATE);
	}
}

static INT_PTR CALLBACK RecordingSummaryDialogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	(void)LParam;

	switch (Message)
	{
	case WM_INITDIALOG:
		SetDlgItemTextW(Window, ID_SUMMARY_TEXT, gSummaryText);
		Recording__LayoutSummary(Window);
		return TRUE;

	case WM_COMMAND:
		switch (LOWORD(WParam))
		{
		case ID_SUMMARY_OPEN:
			Recording__OpenFromSummary(Window);
			return TRUE;
		case ID_SUMMARY_FOLDER:
			if (gSummaryPath[0] != 0)
			{
				ShowFileInFolder(gSummaryPath);
			}
			return TRUE;
		case ID_SUMMARY_COPY:
			if (gSummaryPath[0] != 0 && !Config__CopyTextToClipboard(Window, gSummaryPath))
			{
				MessageBoxW(Window, L"Could not copy the path to the clipboard.", L"CamStudio", MB_ICONWARNING);
			}
			return TRUE;
		case ID_SUMMARY_UPLOAD:
			Cloud__OpenFromSummary(Window);
			return TRUE;
		case ID_SUMMARY_DELETE:
			Recording__DeleteFromSummary(Window);
			return TRUE;
		case IDOK:
		case IDCANCEL:
			DestroyWindow(Window);
			return TRUE;
		}
		break;

	case WM_CAMSTUDIO_CLOUD_STATE:
		Cloud__RefreshSummaryWindow(Window);
		return TRUE;

	case WM_CLOSE:
		DestroyWindow(Window);
		return TRUE;

	case WM_DESTROY:
		if (gSummaryWindow == Window)
		{
			gSummaryWindow = NULL;
		}
		return TRUE;
	}

	return FALSE;
}

static void Recording__CloseSummary(void)
{
	if (gSummaryWindow != NULL && IsWindow(gSummaryWindow))
	{
		DestroyWindow(gSummaryWindow);
	}
	gSummaryWindow = NULL;
}

static void Recording__ShowSummary(const RecordingResult* Result, BOOL ManifestWritten)
{
	gCloudSummaryManifestWritten = ManifestWritten;
	Recording__BuildSummaryText(Result, ManifestWritten, gSummaryText, _countof(gSummaryText));
	StrCpyNW(gSummaryPath, Result->Path, _countof(gSummaryPath));
	StrCpyNW(gSummaryManifestPath, Result->ManifestPath, _countof(gSummaryManifestPath));
	Recording__CloseSummary();

	BYTE __declspec(align(4)) Data[4096];
	ZeroMemory(Data, sizeof(Data));

	BYTE* End = Data + sizeof(Data);
	BYTE* Ptr = Data;
	DLGTEMPLATE* Dialog = (DLGTEMPLATE*)Ptr;
	Ptr += sizeof(DLGTEMPLATE);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	*(WCHAR*)Ptr = 0;
	Ptr += sizeof(WCHAR);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	*(WCHAR*)Ptr = 0;
	Ptr += sizeof(WCHAR);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	{
		const WCHAR Title[] = L"Recording Saved";
		CopyMemory(Ptr, Title, sizeof(Title));
		Ptr += sizeof(Title);
	}

	Ptr = Config__Align(Ptr, sizeof(WORD));
	*(WORD*)Ptr = 9;
	Ptr += sizeof(WORD);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	{
		const WCHAR Font[] = L"Segoe UI";
		CopyMemory(Ptr, Font, sizeof(Font));
		Ptr += sizeof(Font);
	}

	int ItemCount = 0;
	Ptr = Config__DoDialogItem(Ptr, "", ID_SUMMARY_TEXT, CONTROL_STATIC,
		SS_LEFT | SS_NOPREFIX, 8, 8, 396, 108);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Open", ID_SUMMARY_OPEN, CONTROL_BUTTON,
		WS_TABSTOP | BS_DEFPUSHBUTTON, 8, 126, 58, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Show in folder", ID_SUMMARY_FOLDER, CONTROL_BUTTON,
		WS_TABSTOP | BS_PUSHBUTTON, 70, 126, 68, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Copy path", ID_SUMMARY_COPY, CONTROL_BUTTON,
		WS_TABSTOP | BS_PUSHBUTTON, 142, 126, 58, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Upload...", ID_SUMMARY_UPLOAD, CONTROL_BUTTON,
		WS_TABSTOP | BS_PUSHBUTTON, 204, 126, 64, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Delete", ID_SUMMARY_DELETE, CONTROL_BUTTON,
		WS_TABSTOP | BS_PUSHBUTTON, 272, 126, 56, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Close", IDCANCEL, CONTROL_BUTTON,
		WS_TABSTOP | BS_PUSHBUTTON, 332, 126, 60, 14);
	ItemCount++;

	*Dialog = (DLGTEMPLATE)
	{
		.style = DS_SETFONT | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU,
		.dwExtendedStyle = WS_EX_APPWINDOW,
		.cdit = ItemCount,
		.cx = 412,
		.cy = 148,
	};

	Assert(Ptr <= End);
	gSummaryWindow = CreateDialogIndirectParamW(GetModuleHandleW(NULL),
		(LPCDLGTEMPLATEW)Data, NULL, RecordingSummaryDialogProc, 0);
	if (gSummaryWindow != NULL)
	{
		// WM_INITDIALOG has measured the text and sized the hidden window.
		ShowWindow(gSummaryWindow, SW_SHOWNORMAL);
		// Appear in front of the app the user just stopped, without staying
		// always-on-top. The window is modeless, so nothing is blocked.
		SetForegroundWindow(gSummaryWindow);
		SetWindowPos(gSummaryWindow, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
		SetWindowPos(gSummaryWindow, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	}
}

// A recovered file never had a normal stop, so its timestamps, duration and
// settings are unknown. It still gets a manifest: path, size, hash and a
// "recovered" result are enough to identify it later.
static BOOL Recording__WriteRecoveredManifest(LPCWSTR Path)
{
	RecordingResult Result = { 0 };
	StrCpyNW(Result.Path, Path, _countof(Result.Path));
	Result.Result = L"recovered";
	Recording__ReadFileSize(&Result);
	return Recording__WriteManifest(&Result);
}

// ---------------------------------------------------------------------------
// C5 local diagnostic report
//
// A manual tray action builds a folder with the app and system details plus
// the tail of the opt-in diagnostics. It never uploads anything, never copies
// recording content and never changes a setting. The folder is built in a
// temporary sibling and renamed into place, so a failure leaves no half report.
// ---------------------------------------------------------------------------

typedef struct
{
	WCHAR Name[MAX_PATH];
	FILETIME WriteTime;
	UINT64 Size;
} ReportDiagFile;

typedef struct
{
	BOOL DiagnosticsOn;
	UINT FileCount;
	UINT TruncatedCount;
	UINT SkippedCount;
	UINT64 Bytes;
	BOOL TotalCapReached;
} ReportDiagStats;

typedef struct
{
	WCHAR Name[128];
	UINT VendorId;
	UINT DeviceId;
	UINT SubSysId;
	UINT64 DedicatedVideoMemory;
	WCHAR Driver[64];
	BOOL Software;
	BOOL Selected;
} ReportAdapter;

typedef struct
{
	WCHAR Items[8][MAX_PATH];
	UINT Count;
} ReportSensitive;

typedef struct
{
	char Text[1024];
	size_t Length;
} ReportToken;

typedef struct
{
	WCHAR LocalTime[64];
	WCHAR UtcTime[64];
	BOOL IncludePaths;
	ReportAdapter Adapters[8];
	UINT AdapterCount;
	ReportDiagStats Diag;
	UINT64 TotalBytes;
} ReportContext;

static HWND gReportWindow;
static WCHAR gReportText[2048];
static WCHAR gReportFolder[MAX_PATH];

static void Report__Append(WCHAR* Out, size_t Count, LPCWSTR Format, ...)
{
	size_t Length = wcslen(Out);
	if (Length >= Count)
	{
		return;
	}
	va_list Args;
	va_start(Args, Format);
	_vsnwprintf(Out + Length, Count - Length, Format, Args);
	va_end(Args);
	Out[Count - 1] = 0;
}

static LPCWSTR Report__OnOff(BOOL Value)
{
	return Value ? L"on" : L"off";
}

static LPCWSTR Report__PresetName(DWORD Preset)
{
	switch (Preset)
	{
	case CONFIG_PRESET_PERFORMANCE: return L"Performance";
	case CONFIG_PRESET_QUALITY:     return L"Quality";
	case CONFIG_PRESET_BALANCED:
	default:                        return L"Balanced";
	}
}

static LPCWSTR Report__GitLabel(void)
{
#if defined(CAMSTUDIO_GIT_INFO)
	static const WCHAR Label[] = L"" CAMSTUDIO_GIT_INFO;
	return Label;
#else
	return L"unknown";
#endif
}

static void Report__FormatTimestamp(const SYSTEMTIME* Time, WCHAR* Out, size_t Count)
{
	_snwprintf_s(Out, Count, _TRUNCATE, L"%04u-%02u-%02u %02u:%02u:%02u",
		Time->wYear, Time->wMonth, Time->wDay, Time->wHour, Time->wMinute, Time->wSecond);
}

static void Report__FormatBytes(UINT64 Bytes, WCHAR* Out, size_t Count)
{
	if (Bytes >= 1024ULL * 1024ULL * 1024ULL)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"%.2f GB", (double)Bytes / (1024.0 * 1024.0 * 1024.0));
	}
	else if (Bytes >= 1024ULL * 1024ULL)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"%.1f MB", (double)Bytes / (1024.0 * 1024.0));
	}
	else if (Bytes >= 1024ULL)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"%.1f KB", (double)Bytes / 1024.0);
	}
	else
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"%llu bytes", (unsigned long long)Bytes);
	}
}

// RtlGetVersion, not GetVersionEx: the manifest and the app do not run under a
// compatibility shim and the report should show the real Windows build.
static void Report__GetWindowsVersion(WCHAR* Out, size_t Count)
{
	typedef LONG (WINAPI* RtlGetVersionFn)(OSVERSIONINFOW*);
	RtlGetVersionFn GetVersion = (RtlGetVersionFn)(void*)GetProcAddress(
		GetModuleHandleW(L"ntdll.dll"), "RtlGetVersion");
	OSVERSIONINFOW Info = { .dwOSVersionInfoSize = sizeof(Info) };
	if (GetVersion == NULL || GetVersion(&Info) != 0)
	{
		StrCpyNW(Out, L"unknown", (int)Count);
		return;
	}

	WCHAR DisplayVersion[64] = L"";
	DWORD DisplaySize = sizeof(DisplayVersion);
	DWORD DisplayType = 0;
	RegGetValueW(HKEY_LOCAL_MACHINE,
		L"SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion", L"DisplayVersion",
		RRF_RT_REG_SZ, &DisplayType, DisplayVersion, &DisplaySize);

	LPCWSTR Name = L"Windows";
	if (Info.dwMajorVersion >= 10)
	{
		Name = Info.dwBuildNumber >= 22000 ? L"Windows 11" : L"Windows 10";
	}
	_snwprintf_s(Out, Count, _TRUNCATE, L"%ls%ls%ls (%lu.%lu.%lu)",
		Name,
		DisplayVersion[0] ? L" " : L"",
		DisplayVersion,
		Info.dwMajorVersion, Info.dwMinorVersion, Info.dwBuildNumber);
}

static LPCWSTR Report__ArchitectureName(WORD Architecture)
{
	switch (Architecture)
	{
	case PROCESSOR_ARCHITECTURE_AMD64: return L"x64";
	case PROCESSOR_ARCHITECTURE_ARM64: return L"arm64";
	case PROCESSOR_ARCHITECTURE_INTEL: return L"x86";
	default:                           return L"unknown";
	}
}

static LPCWSTR Report__AppArchitecture(void)
{
#if defined(_M_AMD64)
	return L"x64";
#elif defined(_M_ARM64)
	return L"arm64";
#elif defined(_M_IX86)
	return L"x86";
#else
	return L"unknown";
#endif
}

static void Report__GetDisplayInfo(WCHAR* Out, size_t Count)
{
	typedef UINT (WINAPI* GetDpiForSystemFn)(void);
	GetDpiForSystemFn GetDpi = (GetDpiForSystemFn)(void*)GetProcAddress(
		GetModuleHandleW(L"user32.dll"), "GetDpiForSystem");
	UINT Dpi = GetDpi ? GetDpi() : 96;
	if (Dpi == 0)
	{
		Dpi = 96;
	}

	DEVMODEW Mode = { .dmSize = sizeof(Mode) };
	if (EnumDisplaySettingsW(NULL, ENUM_CURRENT_SETTINGS, &Mode))
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"%lux%lu @ %lu Hz; system DPI %u (%u%%)",
			Mode.dmPelsWidth, Mode.dmPelsHeight, Mode.dmDisplayFrequency,
			Dpi, (Dpi * 100u) / 96u);
	}
	else
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"unknown; system DPI %u (%u%%)",
			Dpi, (Dpi * 100u) / 96u);
	}
}

static LPCWSTR Report__VendorName(UINT VendorId)
{
	switch (VendorId)
	{
	case 0x8086: return L"Intel";
	case 0x10DE: return L"NVIDIA";
	case 0x1002: return L"AMD";
	case 0x1414: return L"Microsoft";
	default:     return L"unknown";
	}
}

static void Report__FormatDriverVersion(IDXGIAdapter* Adapter, UINT VendorId, UINT DeviceId,
	UINT SubSysId, WCHAR* Out, size_t Count)
{
	// DXGI has no driver-version field. CheckInterfaceSupport returns the UMD
	// version for the D3D11 device interface, which is the display driver
	// version shown by the vendor tools. Some drivers refuse it, so fall back
	// to the display-class registry key that the driver installer writes.
	LARGE_INTEGER Version = { 0 };
	if (SUCCEEDED(IDXGIAdapter_CheckInterfaceSupport(Adapter, &IID_ID3D11Device, &Version)))
	{
		unsigned Major = (unsigned)((Version.HighPart >> 16) & 0xFFFF);
		unsigned Minor = (unsigned)(Version.HighPart & 0xFFFF);
		unsigned Build = (unsigned)((Version.LowPart >> 16) & 0xFFFF);
		unsigned Revision = (unsigned)(Version.LowPart & 0xFFFF);
		_snwprintf_s(Out, Count, _TRUNCATE, L"%u.%u.%u.%u", Major, Minor, Build, Revision);
		return;
	}

	HKEY ClassKey = NULL;
	if (RegOpenKeyExW(HKEY_LOCAL_MACHINE,
		L"SYSTEM\\CurrentControlSet\\Control\\Class\\{4d36e968-e325-11ce-bfc1-08002be10318}",
		0, KEY_READ, &ClassKey) != ERROR_SUCCESS)
	{
		StrCpyNW(Out, L"unknown", (int)Count);
		return;
	}

	WCHAR Target[64];
	_snwprintf_s(Target, _countof(Target), _TRUNCATE,
		L"PCI\\VEN_%04X&DEV_%04X&SUBSYS_%08X", VendorId, DeviceId, SubSysId);
	size_t TargetLength = wcslen(Target);

	BOOL Found = FALSE;
	for (DWORD Index = 0; !Found; Index++)
	{
		WCHAR SubKeyName[64];
		DWORD NameLength = _countof(SubKeyName);
		if (RegEnumKeyExW(ClassKey, Index, SubKeyName, &NameLength, NULL, NULL, NULL, NULL) != ERROR_SUCCESS)
		{
			break;
		}

		HKEY SubKey = NULL;
		if (RegOpenKeyExW(ClassKey, SubKeyName, 0, KEY_READ, &SubKey) != ERROR_SUCCESS)
		{
			continue;
		}

		WCHAR Matching[256] = L"";
		DWORD MatchingSize = sizeof(Matching);
		DWORD Type = 0;
		if (RegGetValueW(SubKey, NULL, L"MatchingDeviceId", RRF_RT_REG_SZ, &Type,
			Matching, &MatchingSize) == ERROR_SUCCESS &&
			_wcsnicmp(Matching, Target, TargetLength) == 0)
		{
			WCHAR Driver[64] = L"";
			DWORD DriverSize = sizeof(Driver);
			if (RegGetValueW(SubKey, NULL, L"DriverVersion", RRF_RT_REG_SZ, &Type,
				Driver, &DriverSize) == ERROR_SUCCESS && Driver[0] != 0)
			{
				StrCpyNW(Out, Driver, (int)Count);
				Found = TRUE;
			}
		}
		RegCloseKey(SubKey);
	}
	RegCloseKey(ClassKey);

	if (!Found)
	{
		StrCpyNW(Out, L"unknown", (int)Count);
	}
}

static BOOL Report__SelectedAdapterLuid(LUID* Luid)
{
	if (!gConfig.HardwareEncoder)
	{
		return FALSE;
	}

	BOOL Found = FALSE;
	IDXGIFactory* Factory = NULL;
	if (SUCCEEDED(CreateDXGIFactory(&IID_IDXGIFactory, (void**)&Factory)))
	{
		IDXGIFactory6* Factory6 = NULL;
		if (SUCCEEDED(IDXGIFactory_QueryInterface(Factory, &IID_IDXGIFactory6, (void**)&Factory6)))
		{
			IDXGIAdapter* Adapter = NULL;
			DXGI_GPU_PREFERENCE Preference = gConfig.HardwarePreferIntegrated
				? DXGI_GPU_PREFERENCE_MINIMUM_POWER
				: DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE;
			if (SUCCEEDED(IDXGIFactory6_EnumAdapterByGpuPreference(Factory6, 0, Preference,
				&IID_IDXGIAdapter, &Adapter)))
			{
				DXGI_ADAPTER_DESC Desc;
				if (SUCCEEDED(IDXGIAdapter_GetDesc(Adapter, &Desc)))
				{
					*Luid = Desc.AdapterLuid;
					Found = TRUE;
				}
				IDXGIAdapter_Release(Adapter);
			}
			IDXGIFactory6_Release(Factory6);
		}
		IDXGIFactory_Release(Factory);
	}
	return Found;
}

static UINT Report__CollectAdapters(ReportAdapter* List, UINT Max)
{
	UINT Count = 0;
	LUID Selected = { 0 };
	BOOL HaveSelected = Report__SelectedAdapterLuid(&Selected);

	IDXGIFactory1* Factory = NULL;
	if (FAILED(CreateDXGIFactory1(&IID_IDXGIFactory1, (void**)&Factory)))
	{
		return 0;
	}

	for (UINT Index = 0; Index < Max; Index++)
	{
		IDXGIAdapter1* Adapter = NULL;
		if (IDXGIFactory1_EnumAdapters1(Factory, Index, &Adapter) == DXGI_ERROR_NOT_FOUND)
		{
			break;
		}
		if (Adapter == NULL)
		{
			break;
		}

		DXGI_ADAPTER_DESC1 Desc;
		if (SUCCEEDED(IDXGIAdapter1_GetDesc1(Adapter, &Desc)))
		{
			ReportAdapter* Item = &List[Count++];
			ZeroMemory(Item, sizeof(*Item));
			StrCpyNW(Item->Name, Desc.Description, _countof(Item->Name));
			Item->VendorId = Desc.VendorId;
			Item->DeviceId = Desc.DeviceId;
			Item->SubSysId = Desc.SubSysId;
			Item->DedicatedVideoMemory = Desc.DedicatedVideoMemory;
			Item->Software = (Desc.Flags & DXGI_ADAPTER_FLAG_SOFTWARE) != 0;
			Item->Selected = HaveSelected
				&& Desc.AdapterLuid.LowPart == Selected.LowPart
				&& Desc.AdapterLuid.HighPart == Selected.HighPart;
			Report__FormatDriverVersion((IDXGIAdapter*)Adapter, Desc.VendorId, Desc.DeviceId,
				Desc.SubSysId, Item->Driver, _countof(Item->Driver));
		}
		IDXGIAdapter1_Release(Adapter);
	}

	IDXGIFactory1_Release(Factory);
	return Count;
}

static void Report__AddSensitive(ReportSensitive* Sensitive, LPCWSTR Value)
{
	if (Value == NULL || Value[0] == 0 || Sensitive->Count >= _countof(Sensitive->Items))
	{
		return;
	}
	// A very short name would match ordinary words in a log. Full paths,
	// device ids and the computer name are the values that matter here.
	if (wcslen(Value) < 4)
	{
		return;
	}
	StrCpyNW(Sensitive->Items[Sensitive->Count], Value, _countof(Sensitive->Items[0]));
	Sensitive->Count++;
}

static void Report__BuildSensitive(ReportSensitive* Sensitive)
{
	ZeroMemory(Sensitive, sizeof(*Sensitive));
	Report__AddSensitive(Sensitive, gConfig.OutputFolder);
	Report__AddSensitive(Sensitive, gConfigPath);
	Report__AddSensitive(Sensitive, gConfig.MicrophoneDeviceId);

	LPWSTR Profile = NULL;
	if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Profile, KF_FLAG_DEFAULT, NULL, &Profile)))
	{
		Report__AddSensitive(Sensitive, Profile);
		CoTaskMemFree(Profile);
	}

	WCHAR ExePath[MAX_PATH];
	DWORD ExeLength = GetModuleFileNameW(NULL, ExePath, _countof(ExePath));
	if (ExeLength > 0 && ExeLength < _countof(ExePath) && PathRemoveFileSpecW(ExePath))
	{
		Report__AddSensitive(Sensitive, ExePath);
	}

	WCHAR Computer[128];
	DWORD ComputerLength = _countof(Computer);
	if (GetComputerNameW(Computer, &ComputerLength))
	{
		Report__AddSensitive(Sensitive, Computer);
	}
}

static UINT Report__BuildTokens(const ReportSensitive* Sensitive, ReportToken* Tokens, UINT Max)
{
	UINT Count = 0;
	for (UINT Index = 0; Index < Sensitive->Count && Count < Max; Index++)
	{
		int Length = WideCharToMultiByte(CP_UTF8, 0, Sensitive->Items[Index], -1,
			Tokens[Count].Text, (int)sizeof(Tokens[Count].Text), NULL, NULL);
		if (Length > 1)
		{
			Tokens[Count].Length = (size_t)(Length - 1);
			Count++;
		}
	}

	// Longest first: an output folder inside a profile path is redacted as one
	// value rather than leaving a fragment behind.
	for (UINT Index = 1; Index < Count; Index++)
	{
		ReportToken Item = Tokens[Index];
		int Position = (int)Index - 1;
		while (Position >= 0 && Tokens[Position].Length < Item.Length)
		{
			Tokens[Position + 1] = Tokens[Position];
			Position--;
		}
		Tokens[Position + 1] = Item;
	}
	return Count;
}

static char* Report__RedactBytes(const char* Data, size_t Length,
	const ReportToken* Tokens, UINT TokenCount)
{
	size_t Capacity = Length * 4 + 64;
	char* Out = (char*)malloc(Capacity);
	if (Out == NULL)
	{
		return NULL;
	}

	size_t Read = 0;
	size_t Write = 0;
	while (Read < Length)
	{
		BOOL Matched = FALSE;
		for (UINT Index = 0; Index < TokenCount; Index++)
		{
			size_t TokenLength = Tokens[Index].Length;
			if (TokenLength > 0 && Read + TokenLength <= Length &&
				_strnicmp(Data + Read, Tokens[Index].Text, TokenLength) == 0)
			{
				static const char Marker[] = "[redacted]";
				size_t MarkerLength = sizeof(Marker) - 1;
				if (Write + MarkerLength + 1 > Capacity)
				{
					free(Out);
					return NULL;
				}
				memcpy(Out + Write, Marker, MarkerLength);
				Write += MarkerLength;
				Read += TokenLength;
				Matched = TRUE;
				break;
			}
		}
		if (!Matched)
		{
			if (Write + 1 >= Capacity)
			{
				free(Out);
				return NULL;
			}
			Out[Write++] = Data[Read++];
		}
	}
	Out[Write] = 0;
	return Out;
}

static BOOL Report__JoinPath(WCHAR* Out, size_t Count, LPCWSTR Folder, LPCWSTR Name)
{
	StrCpyNW(Out, Folder, (int)Count);
	return PathAppendW(Out, Name) != FALSE;
}

static BOOL Report__WriteTextFile(LPCWSTR Path, LPCWSTR Text, DWORD* Error)
{
	int Length = WideCharToMultiByte(CP_UTF8, 0, Text, -1, NULL, 0, NULL, NULL);
	if (Length <= 1)
	{
		*Error = ERROR_INVALID_DATA;
		return FALSE;
	}
	Length -= 1;

	char* Utf8 = (char*)malloc((size_t)Length + 1);
	if (Utf8 == NULL)
	{
		*Error = ERROR_NOT_ENOUGH_MEMORY;
		return FALSE;
	}
	if (WideCharToMultiByte(CP_UTF8, 0, Text, -1, Utf8, Length + 1, NULL, NULL) <= 0)
	{
		free(Utf8);
		*Error = ERROR_INVALID_DATA;
		return FALSE;
	}

	HANDLE File = CreateFileW(Path, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		*Error = GetLastError();
		free(Utf8);
		return FALSE;
	}

	BOOL Ok = TRUE;
	static const BYTE Bom[] = { 0xEF, 0xBB, 0xBF };
	DWORD Written = 0;
	if (!WriteFile(File, Bom, sizeof(Bom), &Written, NULL))
	{
		*Error = GetLastError();
		Ok = FALSE;
	}
	else if (!WriteFile(File, Utf8, (DWORD)Length, &Written, NULL))
	{
		*Error = GetLastError();
		Ok = FALSE;
	}
	else if (!FlushFileBuffers(File))
	{
		*Error = GetLastError();
		Ok = FALSE;
	}

	CloseHandle(File);
	free(Utf8);
	return Ok;
}

static BOOL Report__CopyTail(LPCWSTR Source, LPCWSTR Dest, UINT64 MaxBytes,
	const ReportToken* Tokens, UINT TokenCount, UINT64* WrittenOut, BOOL* TruncatedOut)
{
	*WrittenOut = 0;
	*TruncatedOut = FALSE;

	HANDLE Input = CreateFileW(Source, GENERIC_READ,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (Input == INVALID_HANDLE_VALUE)
	{
		return FALSE;
	}

	LARGE_INTEGER Size;
	if (!GetFileSizeEx(Input, &Size))
	{
		CloseHandle(Input);
		return FALSE;
	}

	UINT64 Total = (UINT64)Size.QuadPart;
	UINT64 Start = Total > MaxBytes ? Total - MaxBytes : 0;
	LARGE_INTEGER Position = { .QuadPart = (LONGLONG)Start };
	if (!SetFilePointerEx(Input, Position, NULL, FILE_BEGIN))
	{
		CloseHandle(Input);
		return FALSE;
	}

	size_t Want = (size_t)(Total - Start);
	char* Buffer = (char*)malloc(Want + 1);
	if (Buffer == NULL)
	{
		CloseHandle(Input);
		return FALSE;
	}

	size_t Received = 0;
	while (Received < Want)
	{
		DWORD Chunk = 0;
		DWORD Ask = (DWORD)min(Want - Received, (size_t)(1024 * 1024));
		if (!ReadFile(Input, Buffer + Received, Ask, &Chunk, NULL) || Chunk == 0)
		{
			break;
		}
		Received += Chunk;
	}
	CloseHandle(Input);
	Buffer[Received] = 0;

	size_t Length = Received;
	if (Start > 0)
	{
		*TruncatedOut = TRUE;
		// Start at a line boundary so the first line is not a fragment.
		char* Newline = (char*)memchr(Buffer, '\n', Length);
		if (Newline != NULL)
		{
			size_t Skip = (size_t)(Newline - Buffer) + 1;
			memmove(Buffer, Buffer + Skip, Length - Skip);
			Length -= Skip;
		}
	}

	char* Redacted = Report__RedactBytes(Buffer, Length, Tokens, TokenCount);
	free(Buffer);
	if (Redacted == NULL)
	{
		return FALSE;
	}

	WCHAR Marker[256] = L"";
	if (*TruncatedOut)
	{
		_snwprintf_s(Marker, _countof(Marker), _TRUNCATE,
			L"[truncated: showing the last %llu of %llu bytes]\r\n",
			(unsigned long long)Length, (unsigned long long)Total);
	}
	char MarkerUtf8[512] = "";
	int MarkerLength = 0;
	if (Marker[0] != 0)
	{
		MarkerLength = WideCharToMultiByte(CP_UTF8, 0, Marker, -1,
			MarkerUtf8, sizeof(MarkerUtf8), NULL, NULL) - 1;
		if (MarkerLength < 0)
		{
			MarkerLength = 0;
		}
	}

	HANDLE Output = CreateFileW(Dest, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, NULL);
	if (Output == INVALID_HANDLE_VALUE)
	{
		free(Redacted);
		return FALSE;
	}

	BOOL Ok = TRUE;
	DWORD Written = 0;
	if (MarkerLength > 0 && !WriteFile(Output, MarkerUtf8, (DWORD)MarkerLength, &Written, NULL))
	{
		Ok = FALSE;
	}
	if (Ok && Length > 0 && !WriteFile(Output, Redacted, (DWORD)Length, &Written, NULL))
	{
		Ok = FALSE;
	}
	if (Ok && (Length == 0 || Redacted[Length - 1] != '\n'))
	{
		if (!WriteFile(Output, "\r\n", 2, &Written, NULL))
		{
			Ok = FALSE;
		}
	}
	if (Ok && !FlushFileBuffers(Output))
	{
		Ok = FALSE;
	}
	CloseHandle(Output);

	*WrittenOut = (UINT64)MarkerLength + (UINT64)Length;
	free(Redacted);
	return Ok;
}

static UINT Report__CollectSidecars(ReportDiagFile* Files, UINT Max)
{
	UINT Count = 0;
	static const LPCWSTR Patterns[] = { L"*.mp4.stoptrace.txt", L"*.mp4.diag.txt" };

	for (size_t PatternIndex = 0; PatternIndex < _countof(Patterns); PatternIndex++)
	{
		WCHAR Search[MAX_PATH];
		StrCpyNW(Search, gConfig.OutputFolder, _countof(Search));
		if (!PathAppendW(Search, Patterns[PatternIndex]))
		{
			continue;
		}

		WIN32_FIND_DATAW Data;
		HANDLE Find = FindFirstFileW(Search, &Data);
		if (Find == INVALID_HANDLE_VALUE)
		{
			continue;
		}
		do
		{
			if ((Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) || Count >= Max)
			{
				continue;
			}
			StrCpyNW(Files[Count].Name, Data.cFileName, _countof(Files[Count].Name));
			Files[Count].WriteTime = Data.ftLastWriteTime;
			Files[Count].Size = ((UINT64)Data.nFileSizeHigh << 32) | Data.nFileSizeLow;
			Count++;
		} while (FindNextFileW(Find, &Data));
		FindClose(Find);
	}

	// Newest first. A report created after a problem should prefer the logs
	// from that session over older recordings in the same folder.
	for (UINT Index = 1; Index < Count; Index++)
	{
		ReportDiagFile Item = Files[Index];
		int Position = (int)Index - 1;
		while (Position >= 0 && CompareFileTime(&Files[Position].WriteTime, &Item.WriteTime) < 0)
		{
			Files[Position + 1] = Files[Position];
			Position--;
		}
		Files[Position + 1] = Item;
	}
	return Count;
}

static BOOL Report__CollectDiagnostics(LPCWSTR DiagnosticsFolder, BOOL IncludePaths,
	ReportDiagStats* Stats, DWORD* Error)
{
	(void)Error;
	Stats->DiagnosticsOn = gConfig.WriteDiagnostics != 0;
#if !CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	Stats->DiagnosticsOn = FALSE;
#endif
	if (!Stats->DiagnosticsOn)
	{
		return TRUE;
	}

	ReportSensitive Sensitive;
	ReportToken Tokens[8];
	UINT TokenCount = 0;
	if (!IncludePaths)
	{
		Report__BuildSensitive(&Sensitive);
		TokenCount = Report__BuildTokens(&Sensitive, Tokens, _countof(Tokens));
	}

	UINT64 Remaining = REPORT_MAX_TOTAL_BYTES;
	WCHAR Destination[MAX_PATH];
	WCHAR Source[MAX_PATH];

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	if (GetRunTracePath(Source, _countof(Source)) && PathFileExistsW(Source))
	{
		UINT64 Cap = min(REPORT_MAX_FILE_BYTES, Remaining);
		if (Cap > 0 && Report__JoinPath(Destination, _countof(Destination), DiagnosticsFolder,
			L"camstudio-runtrace.txt"))
		{
			UINT64 Written = 0;
			BOOL Truncated = FALSE;
			if (Report__CopyTail(Source, Destination, Cap, Tokens, TokenCount, &Written, &Truncated))
			{
				Stats->FileCount++;
				Stats->Bytes += Written;
				if (Truncated)
				{
					Stats->TruncatedCount++;
				}
				Remaining = Written >= Remaining ? 0 : Remaining - Written;
			}
			else
			{
				Stats->SkippedCount++;
			}
		}
	}
#endif

	ReportDiagFile Files[REPORT_MAX_DIAG_FILES];
	UINT Count = Report__CollectSidecars(Files, _countof(Files));
	for (UINT Index = 0; Index < Count; Index++)
	{
		if (Remaining == 0)
		{
			Stats->TotalCapReached = TRUE;
			break;
		}

		StrCpyNW(Source, gConfig.OutputFolder, _countof(Source));
		if (!PathAppendW(Source, Files[Index].Name))
		{
			Stats->SkippedCount++;
			continue;
		}
		if (!Report__JoinPath(Destination, _countof(Destination), DiagnosticsFolder, Files[Index].Name))
		{
			Stats->SkippedCount++;
			continue;
		}

		UINT64 Cap = min(REPORT_MAX_FILE_BYTES, Remaining);
		UINT64 Written = 0;
		BOOL Truncated = FALSE;
		if (Report__CopyTail(Source, Destination, Cap, Tokens, TokenCount, &Written, &Truncated))
		{
			Stats->FileCount++;
			Stats->Bytes += Written;
			if (Truncated)
			{
				Stats->TruncatedCount++;
			}
			Remaining = Written >= Remaining ? 0 : Remaining - Written;
		}
		else
		{
			Stats->SkippedCount++;
		}
	}
	return TRUE;
}

static BOOL Report__FolderBytes(LPCWSTR Folder, UINT64* Bytes)
{
	*Bytes = 0;
	WCHAR Search[MAX_PATH];
	if (!Report__JoinPath(Search, _countof(Search), Folder, L"*"))
	{
		return FALSE;
	}

	WIN32_FIND_DATAW Data;
	HANDLE Find = FindFirstFileW(Search, &Data);
	if (Find == INVALID_HANDLE_VALUE)
	{
		return GetLastError() == ERROR_FILE_NOT_FOUND;
	}
	do
	{
		if (wcscmp(Data.cFileName, L".") == 0 || wcscmp(Data.cFileName, L"..") == 0)
		{
			continue;
		}
		WCHAR Path[MAX_PATH];
		if (!Report__JoinPath(Path, _countof(Path), Folder, Data.cFileName))
		{
			FindClose(Find);
			return FALSE;
		}
		if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			UINT64 Child = 0;
			if (!Report__FolderBytes(Path, &Child))
			{
				FindClose(Find);
				return FALSE;
			}
			*Bytes += Child;
		}
		else
		{
			*Bytes += ((UINT64)Data.nFileSizeHigh << 32) | Data.nFileSizeLow;
		}
	} while (FindNextFileW(Find, &Data));
	FindClose(Find);
	return TRUE;
}

static void Report__RemoveTree(LPCWSTR Folder)
{
	WCHAR Search[MAX_PATH];
	if (!Report__JoinPath(Search, _countof(Search), Folder, L"*"))
	{
		return;
	}

	WIN32_FIND_DATAW Data;
	HANDLE Find = FindFirstFileW(Search, &Data);
	if (Find != INVALID_HANDLE_VALUE)
	{
		do
		{
			if (wcscmp(Data.cFileName, L".") == 0 || wcscmp(Data.cFileName, L"..") == 0)
			{
				continue;
			}
			WCHAR Path[MAX_PATH];
			if (!Report__JoinPath(Path, _countof(Path), Folder, Data.cFileName))
			{
				continue;
			}
			if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			{
				Report__RemoveTree(Path);
			}
			else
			{
				DeleteFileW(Path);
			}
		} while (FindNextFileW(Find, &Data));
		FindClose(Find);
	}
	RemoveDirectoryW(Folder);
}

static BOOL Report__ScanForbidden(LPCWSTR Folder, WCHAR* Offender, size_t OffenderCount)
{
	static const LPCWSTR Extensions[] =
	{
		L".mp4", L".wav", L".json", L".png", L".jpg", L".jpeg", L".bmp",
		L".gif", L".webp", L".avi", L".mkv", L".mov", L".webm", L".m4a",
	};

	WCHAR Search[MAX_PATH];
	if (!Report__JoinPath(Search, _countof(Search), Folder, L"*"))
	{
		return FALSE;
	}

	WIN32_FIND_DATAW Data;
	HANDLE Find = FindFirstFileW(Search, &Data);
	if (Find == INVALID_HANDLE_VALUE)
	{
		return FALSE;
	}
	do
	{
		if (wcscmp(Data.cFileName, L".") == 0 || wcscmp(Data.cFileName, L"..") == 0)
		{
			continue;
		}
		WCHAR Path[MAX_PATH];
		if (!Report__JoinPath(Path, _countof(Path), Folder, Data.cFileName))
		{
			continue;
		}
		if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			if (Report__ScanForbidden(Path, Offender, OffenderCount))
			{
				FindClose(Find);
				return TRUE;
			}
			continue;
		}

		if (StrCmpIW(Data.cFileName, L"RECOVERED-RECORDINGS.txt") == 0)
		{
			StrCpyNW(Offender, Data.cFileName, (int)OffenderCount);
			FindClose(Find);
			return TRUE;
		}
		LPCWSTR Extension = PathFindExtensionW(Data.cFileName);
		for (size_t Index = 0; Index < _countof(Extensions); Index++)
		{
			if (StrCmpIW(Extension, Extensions[Index]) == 0)
			{
				StrCpyNW(Offender, Data.cFileName, (int)OffenderCount);
				FindClose(Find);
				return TRUE;
			}
		}
	} while (FindNextFileW(Find, &Data));
	FindClose(Find);
	return FALSE;
}

static void Report__BuildSettingsText(BOOL IncludePaths, WCHAR* Out, size_t Count)
{
	Out[0] = 0;
	WCHAR MicDevice[300];
	if (!IncludePaths)
	{
		StrCpyNW(MicDevice, gConfig.MicrophoneDeviceId[0] ? L"[redacted]" : L"[default]",
			_countof(MicDevice));
	}
	else
	{
		StrCpyNW(MicDevice, gConfig.MicrophoneDeviceId[0] ? gConfig.MicrophoneDeviceId : L"[default]",
			_countof(MicDevice));
	}

	Report__Append(Out, Count, L"CamStudio settings at the time of the report\n");
	Report__Append(Out, Count, L"==========================================\n\n");
	Report__Append(Out, Count, L"Full folder paths: %ls\n",
		IncludePaths ? L"included as written" : L"not included (redacted)");
	Report__Append(Out, Count, L"Settings file: %ls\n\n",
		IncludePaths ? gConfigPath : L"[redacted]");

	Report__Append(Out, Count, L"Capture\n-------\n");
	Report__Append(Out, Count, L"Mouse cursor: %ls\n", Report__OnOff(gConfig.MouseCursor));
	Report__Append(Out, Count, L"Client area only: %ls\n", Report__OnOff(gConfig.OnlyClientArea));
	Report__Append(Out, Count, L"Recording border: %ls\n", Report__OnOff(gConfig.ShowRecordingBorder));
	Report__Append(Out, Count, L"Keep rounded corners: %ls\n", Report__OnOff(gConfig.KeepRoundedWindowCorners));
	Report__Append(Out, Count, L"GPU encoder requested: %ls\n", Report__OnOff(gConfig.HardwareEncoder));
	Report__Append(Out, Count, L"Prefer integrated GPU: %ls\n", Report__OnOff(gConfig.HardwarePreferIntegrated));
	Report__Append(Out, Count, L"Start delay (seconds): %u\n", gConfig.StartDelaySec);
	Report__Append(Out, Count, L"Start countdown overlay: %ls\n", Report__OnOff(gConfig.ShowStartCountdownOverlay));
	Report__Append(Out, Count, L"Show pre-flight before recording: %ls\n", Report__OnOff(gConfig.ShowPreflight));
	Report__Append(Out, Count, L"Show recording HUD: %ls\n\n", Report__OnOff(gConfig.ShowRecordingHUD));

	Report__Append(Out, Count, L"Output\n------\n");
	Report__Append(Out, Count, L"Output folder: %ls\n",
		IncludePaths ? gConfig.OutputFolder : L"[redacted]");
	Report__Append(Out, Count, L"Open folder when finished: %ls\n", Report__OnOff(gConfig.OpenFolder));
	Report__Append(Out, Count, L"Fragmented MP4: %ls\n", Report__OnOff(gConfig.FragmentedOutput));
	Report__Append(Out, Count, L"Length limit: %ls (%u seconds)\n",
		Report__OnOff(gConfig.EnableLimitLength), gConfig.LimitLength);
	Report__Append(Out, Count, L"Size limit: %ls (%u MB)\n",
		Report__OnOff(gConfig.EnableLimitSize), gConfig.LimitSize);
	Report__Append(Out, Count, L"Disk guard: %ls\n", Report__OnOff(gConfig.EnableDiskGuard));
	Report__Append(Out, Count, L"Minimum free space (MB): %u\n\n", gConfig.MinFreeSpaceMB);

	Report__Append(Out, Count, L"Video\n-----\n");
	Report__Append(Out, Count, L"Codec: %ls\n", Recording__VideoCodecName(gConfig.VideoCodec));
	Report__Append(Out, Count, L"Profile: %ls\n", Recording__ProfileName(gConfig.VideoProfile));
	Report__Append(Out, Count, L"Maximum width: %u\n", gConfig.VideoMaxWidth);
	Report__Append(Out, Count, L"Maximum height: %u\n", gConfig.VideoMaxHeight);
	if (gConfig.VideoMaxFramerate == 0)
	{
		Report__Append(Out, Count, L"Maximum frame rate: automatic (display rate)\n");
	}
	else
	{
		Report__Append(Out, Count, L"Maximum frame rate: %u\n", gConfig.VideoMaxFramerate);
	}
	Report__Append(Out, Count, L"Bitrate (kbit/s): %u\n", gConfig.VideoBitrate);
	Report__Append(Out, Count, L"Adaptive governor: %ls\n", Report__OnOff(gConfig.EnableAdaptiveGovernor));
	Report__Append(Out, Count, L"Minimum adaptive frame rate: %u\n", gConfig.MinAdaptiveFps);
	Report__Append(Out, Count, L"Minimum adaptive bitrate (kbit/s): %u\n", gConfig.MinAdaptiveBitrateKbps);
	Report__Append(Out, Count, L"Gamma-correct resize: %ls\n", Report__OnOff(gConfig.GammaCorrectResize));
	Report__Append(Out, Count, L"Improved colour conversion: %ls\n", Report__OnOff(gConfig.ImprovedColorConversion));
	Report__Append(Out, Count, L"Quality preset: %ls\n\n", Report__PresetName(gConfig.LastPreset));

	Report__Append(Out, Count, L"Audio\n-----\n");
	Report__Append(Out, Count, L"System audio: %ls\n", Report__OnOff(gConfig.CaptureAudio));
	Report__Append(Out, Count, L"Application-local audio: %ls\n", Report__OnOff(gConfig.ApplicationLocalAudio));
	Report__Append(Out, Count, L"Codec: %ls\n", Recording__AudioCodecName(gConfig.AudioCodec));
	Report__Append(Out, Count, L"Channels: %u\n", gConfig.AudioChannels);
	Report__Append(Out, Count, L"Sample rate: %u\n", gConfig.AudioSamplerate);
	Report__Append(Out, Count, L"Bitrate (kbit/s): %u\n", gConfig.AudioBitrate);
	Report__Append(Out, Count, L"Microphone: %ls\n", Report__OnOff(gConfig.CaptureMicrophone));
	Report__Append(Out, Count, L"Microphone device: %ls\n", MicDevice);
	Report__Append(Out, Count, L"Microphone volume: %u\n\n", gConfig.MicrophoneVolume);

	Report__Append(Out, Count, L"Diagnostics\n-----------\n");
	Report__Append(Out, Count, L"Write diagnostic logs: %ls\n", Report__OnOff(gConfig.WriteDiagnostics));
}

static void Report__BuildSystemText(ReportContext* Context, WCHAR* Out, size_t Count)
{
	Out[0] = 0;
	WCHAR Windows[160];
	WCHAR Display[160];
	Report__GetWindowsVersion(Windows, _countof(Windows));
	Report__GetDisplayInfo(Display, _countof(Display));

	SYSTEM_INFO SystemInfo;
	GetNativeSystemInfo(&SystemInfo);

	Report__Append(Out, Count, L"CamStudio system information\n");
	Report__Append(Out, Count, L"============================\n\n");
	Report__Append(Out, Count, L"Windows: %ls\n", Windows);
	Report__Append(Out, Count, L"Architecture: %ls (CamStudio: %ls)\n",
		Report__ArchitectureName(SystemInfo.wProcessorArchitecture), Report__AppArchitecture());
	Report__Append(Out, Count, L"Display: %ls\n\n", Display);

	Report__Append(Out, Count, L"GPU\n---\n");
	if (Context->AdapterCount == 0)
	{
		Report__Append(Out, Count, L"Adapter: unknown (DXGI returned no adapters)\n");
	}
	else
	{
		for (UINT Index = 0; Index < Context->AdapterCount; Index++)
		{
			ReportAdapter* Item = &Context->Adapters[Index];
			Report__Append(Out, Count, L"Adapter %u: %ls%ls%ls\n", Index + 1, Item->Name,
				Item->Software ? L" (software adapter)" : L"",
				Item->Selected ? L" (selected for GPU encoding)" : L"");
			Report__Append(Out, Count, L"  Vendor: %ls (0x%04X)\n",
				Report__VendorName(Item->VendorId), Item->VendorId);
			Report__Append(Out, Count, L"  Device ID: 0x%04X\n", Item->DeviceId);
			Report__Append(Out, Count, L"  Subsystem ID: 0x%08X\n", Item->SubSysId);
			Report__Append(Out, Count, L"  Driver version: %ls\n", Item->Driver);
			Report__Append(Out, Count, L"  Dedicated video memory: %llu MB\n",
				(unsigned long long)(Item->DedicatedVideoMemory / (1024ULL * 1024ULL)));
		}
	}
	Report__Append(Out, Count, L"\nEncoder setting: %ls\n",
		gConfig.HardwareEncoder
			? (gConfig.HardwarePreferIntegrated ? L"GPU requested, integrated preferred" : L"GPU requested, high performance preferred")
			: L"software encoding");
	Report__Append(Out, Count, L"Codec: %ls %ls, %u kbit/s\n",
		Recording__VideoCodecName(gConfig.VideoCodec), Recording__ProfileName(gConfig.VideoProfile),
		gConfig.VideoBitrate);
	Report__Append(Out, Count, L"Container: %ls\n\n",
		OutputUsesFragmentedContainer() ? L"fragmented MP4" : L"standard MP4");

	Report__Append(Out, Count, L"Identity\n--------\n");
	if (Context->IncludePaths)
	{
		WCHAR Computer[128] = L"unknown";
		DWORD ComputerLength = _countof(Computer);
		GetComputerNameW(Computer, &ComputerLength);
		WCHAR User[128] = L"unknown";
		DWORD UserLength = _countof(User);
		GetUserNameW(User, &UserLength);
		Report__Append(Out, Count, L"Computer name: %ls\n", Computer);
		Report__Append(Out, Count, L"User name: %ls\n", User);
		Report__Append(Out, Count, L"Settings file: %ls\n", gConfigPath);
		WCHAR Exe[MAX_PATH] = L"unknown";
		GetModuleFileNameW(NULL, Exe, _countof(Exe));
		Report__Append(Out, Count, L"Program: %ls\n", Exe);
	}
	else
	{
		Report__Append(Out, Count, L"Computer name: [redacted]\n");
		Report__Append(Out, Count, L"User name: [redacted]\n");
		Report__Append(Out, Count, L"Settings file: [redacted]\n");
		Report__Append(Out, Count, L"Full folder paths were not included in this report.\n");
	}
}

static void Report__BuildReadmeText(ReportContext* Context, WCHAR* Out, size_t Count)
{
	Out[0] = 0;
	Report__Append(Out, Count, L"CamStudio diagnostic report\n");
	Report__Append(Out, Count, L"===========================\n\n");
	Report__Append(Out, Count, L"Created: %ls (local time)\n\n", Context->LocalTime);
	Report__Append(Out, Count,
		L"This folder was created by the CamStudio tray action \"Create diagnostic report...\".\n"
		L"It is a local snapshot to help diagnose a problem. Nothing was uploaded, and\n"
		L"CamStudio made no network connection to create it.\n\n");

	Report__Append(Out, Count, L"What is included\n----------------\n");
	Report__Append(Out, Count, L"- report.txt: plain-language summary and the report size.\n");
	Report__Append(Out, Count, L"- settings.txt: the CamStudio settings that were active, sanitized.\n");
	Report__Append(Out, Count, L"- system.txt: Windows build, architecture, display, GPU and driver.\n");
	if (Context->Diag.DiagnosticsOn)
	{
		Report__Append(Out, Count,
			L"- diagnostics\\: the newest few megabytes of the opt-in CamStudio\n"
			L"  diagnostic logs (run trace and per-recording stop/diagnostic sidecars).\n"
			L"  Large logs are cut to their last part and say so at the top of the file.\n\n");
	}
	else
	{
		Report__Append(Out, Count,
			L"- No diagnostic logs: diagnostic logging was off when this report was made.\n"
			L"  The rest of the report is still useful.\n\n");
	}

	Report__Append(Out, Count, L"What is deliberately excluded\n------------------------------\n");
	Report__Append(Out, Count,
		L"Video, audio, transcripts, recording manifests, screenshots and recovered\n"
		L"recording lists are never included. The report contains no .mp4, .wav or\n"
		L".json file and no other recording artifact. The settings file is a selected\n"
		L"summary, not a copy of the whole INI.\n\n");

	Report__Append(Out, Count, L"Full folder paths\n-----------------\n");
	if (Context->IncludePaths)
	{
		Report__Append(Out, Count,
			L"You chose to include full folder paths. User names, folder locations,\n"
			L"device ids and the computer name may therefore appear as written.\n\n");
	}
	else
	{
		Report__Append(Out, Count,
			L"Full folder paths were not included. Output folders, user names, device\n"
			L"ids and other machine-specific paths are redacted as [redacted].\n\n");
	}

	Report__Append(Out, Count, L"Privacy\n-------\n");
	Report__Append(Out, Count,
		L"Nothing in this folder was uploaded. You can delete this folder at any\n"
		L"time. CamStudio does not read it again or change any setting because of it.\n");
}

static void Report__BuildReportText(ReportContext* Context, UINT64 TotalBytes,
	WCHAR* Out, size_t Count)
{
	Out[0] = 0;
	WCHAR Windows[160];
	WCHAR Display[160];
	Report__GetWindowsVersion(Windows, _countof(Windows));
	Report__GetDisplayInfo(Display, _countof(Display));

	Report__Append(Out, Count, L"CamStudio diagnostic report\n");
	Report__Append(Out, Count, L"===========================\n\n");
	Report__Append(Out, Count, L"Created: %ls (local time)\n", Context->LocalTime);
	Report__Append(Out, Count, L"Created: %ls (UTC)\n", Context->UtcTime);
	Report__Append(Out, Count, L"Version: %ls\n", CAMSTUDIO_VERSION_W);
	Report__Append(Out, Count, L"Build label: %ls\n\n", Report__GitLabel());

	Report__Append(Out, Count, L"Windows: %ls\n", Windows);
	Report__Append(Out, Count, L"Display: %ls\n", Display);

	LPCWSTR GpuName = L"unknown";
	LPCWSTR GpuDriver = L"unknown";
	if (Context->AdapterCount > 0)
	{
		UINT Preferred = 0;
		for (UINT Index = 0; Index < Context->AdapterCount; Index++)
		{
			if (Context->Adapters[Index].Selected)
			{
				Preferred = Index;
				break;
			}
			if (!Context->Adapters[Index].Software)
			{
				Preferred = Index;
			}
		}
		GpuName = Context->Adapters[Preferred].Name;
		GpuDriver = Context->Adapters[Preferred].Driver;
	}
	Report__Append(Out, Count, L"GPU: %ls (driver %ls)\n", GpuName, GpuDriver);
	Report__Append(Out, Count, L"GPU adapters: %u (details in system.txt)\n", Context->AdapterCount);

	Report__Append(Out, Count, L"Encoder: %ls %ls, %ls, %ux%u max, ",
		Recording__VideoCodecName(gConfig.VideoCodec), Recording__ProfileName(gConfig.VideoProfile),
		gConfig.HardwareEncoder ? L"GPU encoder requested" : L"software encoder",
		gConfig.VideoMaxWidth, gConfig.VideoMaxHeight);
	if (gConfig.VideoMaxFramerate == 0)
	{
		Report__Append(Out, Count, L"automatic frame rate, ");
	}
	else
	{
		Report__Append(Out, Count, L"%u fps max, ", gConfig.VideoMaxFramerate);
	}
	Report__Append(Out, Count, L"%u kbit/s, %ls\n", gConfig.VideoBitrate,
		OutputUsesFragmentedContainer() ? L"fragmented MP4" : L"standard MP4");

	Report__Append(Out, Count, L"Audio: %ls %u kbit/s, %u Hz, %u channel(s); microphone %ls; system audio %ls; application-local audio %ls\n",
		Recording__AudioCodecName(gConfig.AudioCodec), gConfig.AudioBitrate,
		gConfig.AudioSamplerate, gConfig.AudioChannels,
		Report__OnOff(gConfig.CaptureMicrophone), Report__OnOff(gConfig.CaptureAudio),
		Report__OnOff(gConfig.ApplicationLocalAudio));

	Report__Append(Out, Count, L"Capture defaults: target chosen at start; cursor %ls; client area only %ls; border %ls; start delay %u s; countdown overlay %ls\n",
		Report__OnOff(gConfig.MouseCursor), Report__OnOff(gConfig.OnlyClientArea),
		Report__OnOff(gConfig.ShowRecordingBorder), gConfig.StartDelaySec,
		Report__OnOff(gConfig.ShowStartCountdownOverlay));

	Report__Append(Out, Count, L"Disk guard: %ls",
		Report__OnOff(gConfig.EnableDiskGuard && gConfig.MinFreeSpaceMB > 0));
	if (gConfig.EnableDiskGuard && gConfig.MinFreeSpaceMB > 0)
	{
		Report__Append(Out, Count, L" (%u MB)", gConfig.MinFreeSpaceMB);
	}
	Report__Append(Out, Count, L"\n");

	UINT64 FreeBytes = 0;
	DWORD FreeError = ERROR_SUCCESS;
	if (QueryDiskFreeBytes(gConfig.OutputFolder, &FreeBytes, &FreeError))
	{
		WCHAR FreeText[64];
		FormatDiskSpace(FreeBytes, FreeText, _countof(FreeText));
		Report__Append(Out, Count, L"Free space in the output folder: %ls\n", FreeText);
	}
	else
	{
		Report__Append(Out, Count, L"Free space in the output folder: unknown\n");
	}

	Report__Append(Out, Count, L"Full folder paths: %ls\n",
		Context->IncludePaths ? L"included as written" : L"not included (redacted)");

	if (Context->Diag.DiagnosticsOn)
	{
		WCHAR DiagBytes[64];
		Report__FormatBytes(Context->Diag.Bytes, DiagBytes, _countof(DiagBytes));
		Report__Append(Out, Count, L"Diagnostics: on; %u file(s), %ls included",
			Context->Diag.FileCount, DiagBytes);
		if (Context->Diag.TruncatedCount > 0)
		{
			Report__Append(Out, Count, L"; %u truncated", Context->Diag.TruncatedCount);
		}
		if (Context->Diag.SkippedCount > 0)
		{
			Report__Append(Out, Count, L"; %u skipped", Context->Diag.SkippedCount);
		}
		if (Context->Diag.TotalCapReached)
		{
			Report__Append(Out, Count, L"; total size cap reached");
		}
		Report__Append(Out, Count, L"\n");
	}
	else
	{
		Report__Append(Out, Count,
			L"Diagnostics: off; no diagnostic logs were included. The rest of this report is still useful.\n");
	}

	Report__Append(Out, Count, L"\nWhat is included\n----------------\n");
	Report__Append(Out, Count,
		L"README.txt, report.txt, settings.txt, system.txt");
	if (Context->Diag.DiagnosticsOn)
	{
		Report__Append(Out, Count, L", diagnostics\\");
	}
	Report__Append(Out, Count, L".\n");

	Report__Append(Out, Count, L"\nWhat is deliberately excluded\n------------------------------\n");
	Report__Append(Out, Count,
		L"Video, audio, transcripts, recording manifests, screenshots and recovered\n"
		L"recording lists. No .mp4, .wav or .json file is copied into this folder.\n");

	Report__Append(Out, Count, L"\nNothing was uploaded. This report was made locally and stays on this PC.\n");
	Report__Append(Out, Count, L"Total size (bytes): %12llu\n", (unsigned long long)TotalBytes);
}

static BOOL Report__CreateAt(LPCWSTR Parent, BOOL IncludePaths, WCHAR* FinalPath,
	size_t FinalCount, UINT64* TotalBytes, DWORD* Error)
{
	*Error = ERROR_SUCCESS;
	FinalPath[0] = 0;
	*TotalBytes = 0;

	if (Parent == NULL || Parent[0] == 0 || !PathIsDirectoryW(Parent))
	{
		*Error = ERROR_PATH_NOT_FOUND;
		return FALSE;
	}

	ReportContext Context;
	ZeroMemory(&Context, sizeof(Context));
	Context.IncludePaths = IncludePaths;

	SYSTEMTIME Local;
	SYSTEMTIME Utc;
	GetLocalTime(&Local);
	GetSystemTime(&Utc);
	Report__FormatTimestamp(&Local, Context.LocalTime, _countof(Context.LocalTime));
	Report__FormatTimestamp(&Utc, Context.UtcTime, _countof(Context.UtcTime));
	Context.AdapterCount = Report__CollectAdapters(Context.Adapters, (UINT)_countof(Context.Adapters));

	WCHAR Base[64];
	StrFormat(Base, L"CamStudio-report-%04u%02u%02u-%02u%02u%02u",
		Local.wYear, Local.wMonth, Local.wDay, Local.wHour, Local.wMinute, Local.wSecond);

	WCHAR Final[MAX_PATH] = L"";
	if ((size_t)lstrlenW(Parent) + 1 + wcslen(Base) + 8 >= MAX_PATH)
	{
		*Error = ERROR_FILENAME_EXCED_RANGE;
		return FALSE;
	}
	for (UINT Suffix = 1; Suffix < 1000; Suffix++)
	{
		if (Suffix == 1)
		{
			StrFormat(Final, L"%ls\\%ls", Parent, Base);
		}
		else
		{
			StrFormat(Final, L"%ls\\%ls-%u", Parent, Base, Suffix);
		}
		if (!PathFileExistsW(Final))
		{
			break;
		}
		Final[0] = 0;
	}
	if (Final[0] == 0)
	{
		*Error = ERROR_ALREADY_EXISTS;
		return FALSE;
	}

	LARGE_INTEGER Tick;
	QueryPerformanceCounter(&Tick);
	WCHAR Temp[MAX_PATH];
	if ((size_t)lstrlenW(Parent) + 48 >= MAX_PATH)
	{
		*Error = ERROR_FILENAME_EXCED_RANGE;
		return FALSE;
	}
	StrFormat(Temp, L"%ls\\.camstudio-report-%u-%llu.tmp", Parent,
		(unsigned)GetCurrentProcessId(), (unsigned long long)Tick.QuadPart);
	if (!CreateDirectoryW(Temp, NULL))
	{
		*Error = GetLastError();
		return FALSE;
	}

	BOOL Ok = TRUE;
	WCHAR DiagnosticsFolder[MAX_PATH] = L"";
	BOOL DiagnosticsRequested = gConfig.WriteDiagnostics != 0;
#if !CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	DiagnosticsRequested = FALSE;
#endif
	if (DiagnosticsRequested)
	{
		Ok = Report__JoinPath(DiagnosticsFolder, _countof(DiagnosticsFolder), Temp, L"diagnostics");
		if (Ok)
		{
			Ok = CreateDirectoryW(DiagnosticsFolder, NULL) != FALSE;
		}
		if (Ok)
		{
			Ok = Report__CollectDiagnostics(DiagnosticsFolder, IncludePaths, &Context.Diag, Error);
		}
		if (!Ok && *Error == ERROR_SUCCESS)
		{
			*Error = GetLastError();
		}
	}
	else
	{
		Context.Diag.DiagnosticsOn = FALSE;
	}

	WCHAR Path[MAX_PATH];
	WCHAR Text[16384];

	if (Ok)
	{
		Report__BuildSettingsText(IncludePaths, Text, _countof(Text));
		Ok = Report__JoinPath(Path, _countof(Path), Temp, L"settings.txt") &&
			Report__WriteTextFile(Path, Text, Error);
	}
	if (Ok)
	{
		Report__BuildSystemText(&Context, Text, _countof(Text));
		Ok = Report__JoinPath(Path, _countof(Path), Temp, L"system.txt") &&
			Report__WriteTextFile(Path, Text, Error);
	}
	if (Ok)
	{
		Report__BuildReadmeText(&Context, Text, _countof(Text));
		Ok = Report__JoinPath(Path, _countof(Path), Temp, L"README.txt") &&
			Report__WriteTextFile(Path, Text, Error);
	}
	if (Ok)
	{
		UINT64 OtherBytes = 0;
		Ok = Report__FolderBytes(Temp, &OtherBytes);
		if (!Ok)
		{
			*Error = GetLastError();
		}
		else
		{
			Report__BuildReportText(&Context, 0, Text, _countof(Text));
			int Utf8Length = WideCharToMultiByte(CP_UTF8, 0, Text, -1, NULL, 0, NULL, NULL) - 1;
			if (Utf8Length < 0)
			{
				Utf8Length = 0;
			}
			UINT64 Total = OtherBytes + 3 + (UINT64)Utf8Length;
			Context.TotalBytes = Total;
			Report__BuildReportText(&Context, Total, Text, _countof(Text));
			Ok = Report__JoinPath(Path, _countof(Path), Temp, L"report.txt") &&
				Report__WriteTextFile(Path, Text, Error);
		}
	}
	if (Ok)
	{
		WCHAR Offender[MAX_PATH];
		if (Report__ScanForbidden(Temp, Offender, _countof(Offender)))
		{
			*Error = ERROR_INVALID_DATA;
			Ok = FALSE;
		}
	}
	if (Ok)
	{
		if (!MoveFileExW(Temp, Final, 0))
		{
			*Error = GetLastError();
			Ok = FALSE;
		}
	}

	if (!Ok)
	{
		if (*Error == ERROR_SUCCESS)
		{
			*Error = GetLastError();
		}
		Report__RemoveTree(Temp);
		return FALSE;
	}

	StrCpyNW(FinalPath, Final, (int)FinalCount);
	*TotalBytes = Context.TotalBytes;
	return TRUE;
}

static HRESULT Report__PickFolder(WCHAR* Folder, size_t Count, BOOL* IncludePaths)
{
	Folder[0] = 0;
	*IncludePaths = FALSE;

	IFileDialog* Dialog = NULL;
	HRESULT Result = CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC_SERVER,
		&IID_IFileDialog, (void**)&Dialog);
	if (FAILED(Result))
	{
		return Result;
	}

	DWORD Options = 0;
	if (SUCCEEDED(IFileDialog_GetOptions(Dialog, &Options)))
	{
		IFileDialog_SetOptions(Dialog, Options |
			FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST | FOS_NOCHANGEDIR);
	}
	IFileDialog_SetTitle(Dialog, L"Choose a folder for the CamStudio diagnostic report");
	IFileDialog_SetOkButtonLabel(Dialog, L"Create report here");

	IFileDialogCustomize* Customize = NULL;
	if (SUCCEEDED(IFileDialog_QueryInterface(Dialog, &IID_IFileDialogCustomize, (void**)&Customize)))
	{
		IFileDialogCustomize_AddCheckButton(Customize, REPORT_PICKER_INCLUDE_PATHS,
			L"Include full folder paths and user name", FALSE);
	}

	LPWSTR Documents = NULL;
	if (SUCCEEDED(SHGetKnownFolderPath(&FOLDERID_Documents, KF_FLAG_DEFAULT, NULL, &Documents)))
	{
		WCHAR Start[MAX_PATH];
		StrCpyNW(Start, Documents, _countof(Start));
		if (PathAppendW(Start, L"CamStudio reports") && PathIsDirectoryW(Start))
		{
			// Use the suggested folder when it already exists. Never create it
			// just because the picker was opened or cancelled.
		}
		else
		{
			StrCpyNW(Start, Documents, _countof(Start));
		}
		IShellItem* Item = NULL;
		if (SUCCEEDED(SHCreateItemFromParsingName(Start, NULL, &IID_IShellItem, &Item)))
		{
			IFileDialog_SetFolder(Dialog, Item);
			IShellItem_Release(Item);
		}
		CoTaskMemFree(Documents);
	}

	Result = IFileDialog_Show(Dialog, gWindow);
	if (SUCCEEDED(Result))
	{
		IShellItem* Item = NULL;
		if (SUCCEEDED(IFileDialog_GetResult(Dialog, &Item)))
		{
			LPWSTR Path = NULL;
			if (SUCCEEDED(IShellItem_GetDisplayName(Item, SIGDN_FILESYSPATH, &Path)))
			{
				StrCpyNW(Folder, Path, (int)Count);
				CoTaskMemFree(Path);
			}
			IShellItem_Release(Item);
		}
		if (Folder[0] != 0 && Customize != NULL)
		{
			BOOL Checked = FALSE;
			if (SUCCEEDED(IFileDialogCustomize_GetCheckButtonState(Customize,
				REPORT_PICKER_INCLUDE_PATHS, &Checked)))
			{
				*IncludePaths = Checked;
			}
		}
	}

	if (Customize != NULL)
	{
		IFileDialogCustomize_Release(Customize);
	}
	IFileDialog_Release(Dialog);
	return Result;
}

static void Report__LayoutDone(HWND Window)
{
	HWND Text = GetDlgItem(Window, ID_REPORT_TEXT);
	if (Text == NULL)
	{
		return;
	}

	HDC Dc = GetDC(Window);
	if (Dc == NULL)
	{
		return;
	}

	HFONT Font = (HFONT)SendMessageW(Text, WM_GETFONT, 0, 0);
	if (Font == NULL)
	{
		Font = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
	}
	HGDIOBJ OldFont = NULL;
	if (Font != NULL)
	{
		OldFont = SelectObject(Dc, Font);
	}

	RECT TextRect = { 0, 0, 0, 0 };
	DrawTextW(Dc, gReportText, -1, &TextRect, DT_CALCRECT | DT_LEFT | DT_NOPREFIX | DT_EXPANDTABS);
	int TextWidth = TextRect.right - TextRect.left;
	int TextHeight = TextRect.bottom - TextRect.top;

	int MaxTextWidth = Recording__ScaleForDpi(Window, 660);
	if (TextWidth > MaxTextWidth)
	{
		TextRect = (RECT){ 0, 0, MaxTextWidth, 0 };
		DrawTextW(Dc, gReportText, -1, &TextRect,
			DT_CALCRECT | DT_LEFT | DT_NOPREFIX | DT_EXPANDTABS | DT_WORDBREAK);
		TextWidth = TextRect.right - TextRect.left;
		TextHeight = TextRect.bottom - TextRect.top;
	}

	if (OldFont != NULL)
	{
		SelectObject(Dc, OldFont);
	}
	ReleaseDC(Window, Dc);

	if (TextWidth <= 0 || TextHeight <= 0)
	{
		return;
	}

	int Padding = Recording__ScaleForDpi(Window, 8);
	int TextPad = Recording__ScaleForDpi(Window, 2);

	static const int ButtonIds[] = { ID_REPORT_OPEN, IDCANCEL };
	RECT ButtonRects[ARRAYSIZE(ButtonIds)];
	for (size_t Index = 0; Index < ARRAYSIZE(ButtonIds); Index++)
	{
		HWND Button = GetDlgItem(Window, ButtonIds[Index]);
		if (Button == NULL)
		{
			return;
		}
		GetWindowRect(Button, &ButtonRects[Index]);
		MapWindowPoints(NULL, Window, (POINT*)&ButtonRects[Index], 2);
	}
	int ButtonHeight = ButtonRects[0].bottom - ButtonRects[0].top;
	int ButtonRowLeft = ButtonRects[0].left;
	int ButtonRowWidth = ButtonRects[ARRAYSIZE(ButtonRects) - 1].right - ButtonRowLeft;

	int ClientWidth = max(TextWidth, ButtonRowWidth) + 2 * Padding;
	int ClientHeight = Padding + TextHeight + TextPad + Padding + ButtonHeight + Padding;

	RECT WindowRect;
	RECT ClientRect;
	GetWindowRect(Window, &WindowRect);
	GetClientRect(Window, &ClientRect);
	int FrameWidth = (WindowRect.right - WindowRect.left) - ClientRect.right;
	int FrameHeight = (WindowRect.bottom - WindowRect.top) - ClientRect.bottom;
	int WindowWidth = ClientWidth + FrameWidth;
	int WindowHeight = ClientHeight + FrameHeight;

	int X = 0;
	int Y = 0;
	MONITORINFO MonitorInfo = { .cbSize = sizeof(MonitorInfo) };
	HMONITOR Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
	if (Monitor != NULL && GetMonitorInfoW(Monitor, &MonitorInfo))
	{
		int WorkWidth = MonitorInfo.rcWork.right - MonitorInfo.rcWork.left;
		int WorkHeight = MonitorInfo.rcWork.bottom - MonitorInfo.rcWork.top;
		X = MonitorInfo.rcWork.left + max(0, (WorkWidth - WindowWidth) / 2);
		Y = MonitorInfo.rcWork.top + max(0, (WorkHeight - WindowHeight) / 2);
	}

	SetWindowPos(Window, NULL, X, Y, WindowWidth, WindowHeight, SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(Text, NULL, Padding, Padding, ClientWidth - 2 * Padding, TextHeight + TextPad,
		SWP_NOZORDER | SWP_NOACTIVATE);

	int RowX = Padding + max(0, (ClientWidth - 2 * Padding - ButtonRowWidth) / 2);
	int RowY = ClientHeight - Padding - ButtonHeight;
	for (size_t Index = 0; Index < ARRAYSIZE(ButtonIds); Index++)
	{
		HWND Button = GetDlgItem(Window, ButtonIds[Index]);
		int Width = ButtonRects[Index].right - ButtonRects[Index].left;
		SetWindowPos(Button, NULL,
			RowX + (ButtonRects[Index].left - ButtonRowLeft), RowY, Width, ButtonHeight,
			SWP_NOZORDER | SWP_NOACTIVATE);
	}
}

static INT_PTR CALLBACK ReportDoneDialogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	(void)LParam;

	switch (Message)
	{
	case WM_INITDIALOG:
		SetDlgItemTextW(Window, ID_REPORT_TEXT, gReportText);
		Report__LayoutDone(Window);
		return TRUE;

	case WM_COMMAND:
		switch (LOWORD(WParam))
		{
		case ID_REPORT_OPEN:
			if (gReportFolder[0] != 0)
			{
				ShowFileInFolder(gReportFolder);
			}
			return TRUE;
		case IDOK:
		case IDCANCEL:
			DestroyWindow(Window);
			return TRUE;
		}
		break;

	case WM_CLOSE:
		DestroyWindow(Window);
		return TRUE;

	case WM_DESTROY:
		if (gReportWindow == Window)
		{
			gReportWindow = NULL;
		}
		return TRUE;
	}
	return FALSE;
}

static void Report__ShowDone(LPCWSTR Folder, UINT64 TotalBytes, BOOL IncludePaths)
{
	WCHAR Size[64];
	Report__FormatBytes(TotalBytes, Size, _countof(Size));
	_snwprintf_s(gReportText, _countof(gReportText), _TRUNCATE,
		L"Diagnostic report created.\n\nFolder:\n%ls\n\nSize: %ls (%llu bytes)\n"
		L"Full folder paths: %ls\n\nNothing was uploaded. You can open the folder now "
		L"or close this window.",
		Folder, Size, (unsigned long long)TotalBytes,
		IncludePaths ? L"included as written" : L"not included (redacted)");
	StrCpyNW(gReportFolder, Folder, _countof(gReportFolder));

	if (gReportWindow != NULL && IsWindow(gReportWindow))
	{
		DestroyWindow(gReportWindow);
	}
	gReportWindow = NULL;

	BYTE __declspec(align(4)) Data[4096];
	ZeroMemory(Data, sizeof(Data));

	BYTE* End = Data + sizeof(Data);
	BYTE* Ptr = Data;
	DLGTEMPLATE* Dialog = (DLGTEMPLATE*)Ptr;
	Ptr += sizeof(DLGTEMPLATE);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	*(WCHAR*)Ptr = 0;
	Ptr += sizeof(WCHAR);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	*(WCHAR*)Ptr = 0;
	Ptr += sizeof(WCHAR);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	{
		const WCHAR Title[] = L"Diagnostic Report Created";
		CopyMemory(Ptr, Title, sizeof(Title));
		Ptr += sizeof(Title);
	}

	Ptr = Config__Align(Ptr, sizeof(WORD));
	*(WORD*)Ptr = 9;
	Ptr += sizeof(WORD);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	{
		const WCHAR Font[] = L"Segoe UI";
		CopyMemory(Ptr, Font, sizeof(Font));
		Ptr += sizeof(Font);
	}

	int ItemCount = 0;
	Ptr = Config__DoDialogItem(Ptr, "", ID_REPORT_TEXT, CONTROL_STATIC,
		SS_LEFT | SS_NOPREFIX, 8, 8, 324, 104);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Open folder", ID_REPORT_OPEN, CONTROL_BUTTON,
		WS_TABSTOP | BS_DEFPUSHBUTTON, 8, 120, 76, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Close", IDCANCEL, CONTROL_BUTTON,
		WS_TABSTOP | BS_PUSHBUTTON, 268, 120, 64, 14);
	ItemCount++;

	*Dialog = (DLGTEMPLATE)
	{
		.style = DS_SETFONT | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU,
		.dwExtendedStyle = WS_EX_APPWINDOW,
		.cdit = ItemCount,
		.cx = 340,
		.cy = 142,
	};

	Assert(Ptr <= End);
	gReportWindow = CreateDialogIndirectParamW(GetModuleHandleW(NULL),
		(LPCDLGTEMPLATEW)Data, NULL, ReportDoneDialogProc, 0);
	if (gReportWindow != NULL)
	{
		ShowWindow(gReportWindow, SW_SHOWNORMAL);
		SetForegroundWindow(gReportWindow);
		SetWindowPos(gReportWindow, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
		SetWindowPos(gReportWindow, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	}
}

static void Report__CreateInteractive(void)
{
	WCHAR Parent[MAX_PATH];
	BOOL IncludePaths = FALSE;
	HRESULT Pick = Report__PickFolder(Parent, _countof(Parent), &IncludePaths);
	if (Pick == HRESULT_FROM_WIN32(ERROR_CANCELLED) || Pick == S_FALSE)
	{
		return;
	}
	if (FAILED(Pick) || Parent[0] == 0)
	{
		WCHAR Text[512];
		_snwprintf_s(Text, _countof(Text), _TRUNCATE,
			L"Could not open the folder picker.\n\nWindows error: 0x%08X\n\n"
			L"No report was created.", (unsigned)Pick);
		MessageBoxW(gWindow, Text, L"Diagnostic Report", MB_ICONERROR);
		return;
	}

	WCHAR Final[MAX_PATH];
	UINT64 TotalBytes = 0;
	DWORD Error = ERROR_SUCCESS;
	if (!Report__CreateAt(Parent, IncludePaths, Final, _countof(Final), &TotalBytes, &Error))
	{
		WCHAR Reason[300];
		WCHAR Text[1024];
		FormatDiskError(Error, Reason, _countof(Reason));
		_snwprintf_s(Text, _countof(Text), _TRUNCATE,
			L"Could not create the diagnostic report.\n\nFolder: %ls\nWindows error: %ls\n\n"
			L"No partial report was left behind. CamStudio is still running.",
			Parent, Reason);
		MessageBoxW(gWindow, Text, L"Diagnostic Report", MB_ICONERROR);
		return;
	}

	Report__ShowDone(Final, TotalBytes, IncludePaths);
}


static void StopDiskGuard(void)
{
	KillTimer(gWindow, CAMSTUDIO_DISK_GUARD_TIMER);
	gDiskGuardFolder[0] = 0;
	gDiskGuardWarned = FALSE;
	gDiskGuardStopPosted = FALSE;
	gDiskGuardQueryWarned = FALSE;
	gDiskFreeSnapshotBytes = 0;
	gDiskFreeSnapshotValid = FALSE;
	gDiskFreeSnapshotWarn = FALSE;
}

static void StartDiskGuard(LPCWSTR Folder)
{
	StopDiskGuard();
	if (Folder == NULL || Folder[0] == 0)
	{
		return;
	}

	// The free-space query has two consumers: the C6 guard and the C2 HUD.
	// Start the one slow timer when either needs it, so the HUD never adds a
	// second disk query.
	BOOL WantHud = gConfig.ShowRecordingHUD && !gCliOneShot && !gAppClosing;
	if (!DiskGuardEnabled() && !WantHud)
	{
		return;
	}

	StrCpyNW(gDiskGuardFolder, Folder, _countof(gDiskGuardFolder));
	if (SetTimer(gWindow, CAMSTUDIO_DISK_GUARD_TIMER, CAMSTUDIO_DISK_GUARD_INTERVAL, NULL) == 0)
	{
		// Without the timer the guard cannot warn or stop. Recording continues
		// and the encoder write-failure path still catches a truly full disk.
		gDiskGuardFolder[0] = 0;
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		AppendStopTrace(L"disk.timer_failed");
#endif
	}
}

// Stop through the normal path so the file is finalized, renamed, hashed and
// given a manifest. The guard itself is the finalize headroom.
static void StopRecordingForDiskGuard(BOOL FolderUnavailable)
{
	if (gDiskGuardStopPosted)
	{
		return;
	}
	gDiskGuardStopPosted = TRUE;

	UINT64 FreeBytes = 0;
	DWORD Error = ERROR_SUCCESS;
	WCHAR Text[1024];
	if (FolderUnavailable)
	{
		StrFormat(Text,
			L"The output folder is no longer available, so recording is stopping now.\n\n"
			L"Folder: %ls\n\nThe recording will be saved if CamStudio can still write it.",
			gDiskGuardFolder);
	}
	else
	{
		WCHAR FreeText[64] = L"unknown";
		WCHAR GuardText[64];
		if (QueryDiskFreeBytes(gDiskGuardFolder, &FreeBytes, &Error))
		{
			FormatDiskSpace(FreeBytes, FreeText, _countof(FreeText));
		}
		FormatDiskSpace(DiskGuardBytes(), GuardText, _countof(GuardText));
		StrFormat(Text,
			L"Free disk space has reached the recording guard, so recording is stopping now.\n\n"
			L"Folder: %ls\nFree space: %ls\nGuard: %ls\n\n"
			L"Free some space before recording again, or choose another output folder.",
			gDiskGuardFolder, FreeText, GuardText);
	}

	if (gCliOneShot)
	{
		Recording__WriteCliWarning(Text);
	}
	else
	{
		ShowNotification(Text, FolderUnavailable ? L"Output folder unavailable" : L"Low disk space", NIIF_WARNING);
		Tray__SetProblem(FolderUnavailable ? L"output folder unavailable" : L"low disk space");
	}
	// A guard stop is not a normal user stop: scripts get exit code 3. The
	// interactive app is unaffected (NoteRecordingProblem only sets CLI state).
	NoteRecordingProblem();
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	{
		WCHAR Line[192];
		StrFormat(Line, L"%ls guard_mb=%u free_bytes=%llu",
			FolderUnavailable ? L"disk.folder_unavailable" : L"disk.guard_stop",
			gConfig.MinFreeSpaceMB, (unsigned long long)FreeBytes);
		AppendStopTrace(Line);
	}
#endif
	PostMessageW(gWindow, WM_CAMSTUDIO_STOP_CAPTURE, 0, 0);
}

static void CheckDiskGuard(void)
{
	if (!gRecording || gDiskGuardFolder[0] == 0 || gDiskGuardStopPosted)
	{
		return;
	}

	UINT64 FreeBytes = 0;
	DWORD Error = ERROR_SUCCESS;
	if (!QueryDiskFreeBytes(gDiskGuardFolder, &FreeBytes, &Error))
	{
		gDiskFreeSnapshotValid = FALSE;
		gDiskFreeSnapshotWarn = FALSE;
		if (!DiskGuardEnabled())
		{
			// The HUD only reports the value; with the guard off there is no
			// warning or stop behaviour to run.
			return;
		}
		// Report the failure once per failure period instead of retrying
		// silently. A folder that has disappeared cannot receive the rest of
		// the recording, so stop cleanly; a transient unreadable query keeps
		// recording, because the encoder write path is still authoritative.
		BOOL FolderMissing = !PathIsDirectoryW(gDiskGuardFolder);
		if (!gDiskGuardQueryWarned)
		{
			gDiskGuardQueryWarned = TRUE;
			WCHAR ErrorText[320];
			WCHAR Text[1024];
			FormatDiskError(Error, ErrorText, _countof(ErrorText));
			StrFormat(Text,
				L"CamStudio could not check free disk space, so it cannot warn before the disk fills.\n\n"
				L"Folder: %ls\nError: %ls\n\n%ls",
				gDiskGuardFolder, ErrorText,
				FolderMissing
					? L"The folder is no longer available, so recording is stopping."
					: L"Recording continues; a failed file write will still stop it.");
			if (gCliOneShot)
			{
				Recording__WriteCliWarning(Text);
			}
			else
			{
				ShowNotification(Text, L"Disk space check failed", NIIF_WARNING);
				UpdateRecordingTrayTitle();
			}
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
			{
				WCHAR Line[192];
				StrFormat(Line, L"disk.query_failed error=%u missing=%d", Error, FolderMissing ? 1 : 0);
				AppendStopTrace(Line);
			}
#endif
		}
		if (FolderMissing)
		{
			StopRecordingForDiskGuard(TRUE);
		}
		return;
	}
	if (gDiskGuardQueryWarned)
	{
		gDiskGuardQueryWarned = FALSE;
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		AppendStopTrace(L"disk.query_recovered");
#endif
	}

	gDiskFreeSnapshotBytes = FreeBytes;
	gDiskFreeSnapshotValid = TRUE;
	gDiskFreeSnapshotWarn = DiskGuardEnabled() && FreeBytes <= DiskWarningBytes();
	if (!DiskGuardEnabled())
	{
		return;
	}

	UINT64 GuardBytes = DiskGuardBytes();
	UINT64 WarnBytes = DiskWarningBytes();
	UINT64 HysteresisBytes = (UINT64)DISK_WARNING_HYSTERESIS_MB << 20;

	if (FreeBytes <= GuardBytes)
	{
		gDiskGuardWarned = TRUE;
		StopRecordingForDiskGuard(FALSE);
		return;
	}

	if (!gDiskGuardWarned && FreeBytes <= WarnBytes)
	{
		gDiskGuardWarned = TRUE;
		WCHAR FreeText[64];
		WCHAR GuardText[64];
		WCHAR Text[1024];
		FormatDiskSpace(FreeBytes, FreeText, _countof(FreeText));
		FormatDiskSpace(GuardBytes, GuardText, _countof(GuardText));
		StrFormat(Text,
			L"Low disk space: %ls free in %ls.\n\n"
			L"Recording will stop automatically at %ls. Free some space, or stop and choose another output folder.",
			FreeText, gDiskGuardFolder, GuardText);
		if (gCliOneShot)
		{
			Recording__WriteCliWarning(Text);
		}
		else
		{
			ShowNotification(Text, L"Low disk space", NIIF_WARNING);
			UpdateRecordingTrayTitle();
		}
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		{
			WCHAR Line[192];
			StrFormat(Line, L"disk.low_space free_bytes=%llu warn_bytes=%llu guard_bytes=%llu",
				(unsigned long long)FreeBytes, (unsigned long long)WarnBytes, (unsigned long long)GuardBytes);
			AppendStopTrace(Line);
		}
#endif
	}
	else if (gDiskGuardWarned && FreeBytes > WarnBytes + HysteresisBytes)
	{
		gDiskGuardWarned = FALSE;
		if (!gCliOneShot)
		{
			UpdateRecordingTrayTitle();
		}
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		AppendStopTrace(L"disk.low_space_cleared");
#endif
	}
}

// --- C2 recording HUD ---------------------------------------------------------
//
// Two top-level windows, both excluded from capture:
//   * the card is layered + WS_EX_TRANSPARENT, so every click outside the
//     controls goes to the window underneath;
//   * the control strip holds the real buttons and is the only part that takes
//     a click. It never activates, so the recorded application keeps focus.
// The HUD owns its timers; nothing here runs in the capture or encode path.

#ifndef WDA_EXCLUDEFROMCAPTURE
#define WDA_EXCLUDEFROMCAPTURE 0x00000011
#endif

static int Hud__Scale(HWND Window, int Value)
{
	return MulDiv(Value, (int)Recording__GetWindowDpi(Window), 96);
}

static BOOL Hud__HighContrast(void)
{
	HIGHCONTRASTW Info = { .cbSize = sizeof(Info) };
	return SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof(Info), &Info, 0) &&
		(Info.dwFlags & HCF_HIGHCONTRASTON) != 0;
}

static void Hud__DeleteFonts(void)
{
	if (gHudFont)
	{
		DeleteObject(gHudFont);
		gHudFont = NULL;
	}
	if (gHudFontBold)
	{
		DeleteObject(gHudFontBold);
		gHudFontBold = NULL;
	}
}

static void Hud__CreateFonts(HWND Window)
{
	Hud__DeleteFonts();
	int Dpi = (int)Recording__GetWindowDpi(Window);
	gHudFont = CreateFontW(-MulDiv(11, Dpi, 96), 0, 0, 0, FW_NORMAL,
		FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		CLEARTYPE_QUALITY, DEFAULT_PITCH, CAMSTUDIO_UI_FONT);
	gHudFontBold = CreateFontW(-MulDiv(13, Dpi, 96), 0, 0, 0, FW_BOLD,
		FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		CLEARTYPE_QUALITY, DEFAULT_PITCH, CAMSTUDIO_UI_FONT);
}

static int Hud__TextWidth(HDC Dc, HFONT Font, LPCWSTR Text)
{
	if (Dc == NULL || Font == NULL || Text == NULL)
	{
		return 0;
	}
	HGDIOBJ OldFont = SelectObject(Dc, Font);
	SIZE Size = { 0 };
	GetTextExtentPoint32W(Dc, Text, lstrlenW(Text), &Size);
	SelectObject(Dc, OldFont);
	return Size.cx;
}

static int Hud__TextHeight(HDC Dc, HFONT Font)
{
	if (Dc == NULL || Font == NULL)
	{
		return 0;
	}
	HGDIOBJ OldFont = SelectObject(Dc, Font);
	TEXTMETRICW Metrics = { 0 };
	GetTextMetricsW(Dc, &Metrics);
	SelectObject(Dc, OldFont);
	return Metrics.tmHeight;
}

// Every position is measured from the small and bold fonts at the HUD window's
// monitor DPI. The card never relies on dialog units, so 100-200% text fits.
static void Hud__Layout(HWND Window)
{
	if (gHudFont == NULL || gHudFontBold == NULL || gHudControlsWindow == NULL)
	{
		return;
	}

	HDC Dc = GetDC(Window);
	if (Dc == NULL)
	{
		return;
	}

	int Pad = Hud__Scale(Window, 12);
	int Gap = Hud__Scale(Window, 8);
	int MeterWidth = Hud__Scale(Window, 150);
	int MeterHeight = Hud__Scale(Window, 8);
	int ButtonHeight = Hud__Scale(Window, 28);
	int ButtonPad = Hud__Scale(Window, 14);
	int BadgePadX = Hud__Scale(Window, 10);
	int BadgePadY = Hud__Scale(Window, 4);
	int SmallHeight = Hud__TextHeight(Dc, gHudFont);
	int BoldHeight = Hud__TextHeight(Dc, gHudFontBold);
	if (SmallHeight <= 0)
	{
		SmallHeight = Hud__Scale(Window, 14);
	}
	if (BoldHeight <= 0)
	{
		BoldHeight = Hud__Scale(Window, 18);
	}

	int BadgeWidth = max(Hud__TextWidth(Dc, gHudFontBold, L"PAUSED"),
		Hud__TextWidth(Dc, gHudFontBold, L"STARTING")) + 2 * BadgePadX;
	int TimeWidth = Hud__TextWidth(Dc, gHudFontBold, L"000:00:00");
	int LabelWidth = max(Hud__TextWidth(Dc, gHudFont, L"System off"),
		Hud__TextWidth(Dc, gHudFont, L"Mic off"));
	int DiskWidth = max(
		Hud__TextWidth(Dc, gHudFont, L"Free: unknown"),
		max(Hud__TextWidth(Dc, gHudFont, L"Free: 9999.9 GB (low)"),
			Hud__TextWidth(Dc, gHudFont, L"Free: 1023.9 TB (low)")));
	int PauseWidth = max(
		Hud__TextWidth(Dc, gHudFont, L"Pause recording"),
		Hud__TextWidth(Dc, gHudFont, L"Resume recording")) + 2 * ButtonPad;
	int StopWidth = Hud__TextWidth(Dc, gHudFont, L"Stop recording") + 2 * ButtonPad;
	ReleaseDC(Window, Dc);

	int BadgeHeight = BoldHeight + 2 * BadgePadY;
	int StatusRowHeight = max(BadgeHeight, BoldHeight);
	int MeterRowHeight = max(SmallHeight, MeterHeight);
	int ButtonsWidth = PauseWidth + Gap + StopWidth;
	int StatusRowWidth = BadgeWidth + Gap + TimeWidth;
	int MeterRowWidth = LabelWidth + Gap + MeterWidth;
	int ContentWidth = max(max(StatusRowWidth, MeterRowWidth), max(DiskWidth, ButtonsWidth));
	int Width = ContentWidth + 2 * Pad;
	int Height = Pad + StatusRowHeight + Gap + MeterRowHeight + Gap + MeterRowHeight +
		Gap + SmallHeight + Gap + ButtonHeight + Pad;

	int X = Pad;
	int Y = Pad;
	gHudStatusRect = (RECT){ X, Y, X + BadgeWidth, Y + StatusRowHeight };
	gHudTimeRect = (RECT){ X + BadgeWidth + Gap, Y, X + ContentWidth, Y + StatusRowHeight };
	Y += StatusRowHeight + Gap;
	gHudMicLabelRect = (RECT){ X, Y, X + LabelWidth, Y + MeterRowHeight };
	gHudMicMeterRect = (RECT){ X + LabelWidth + Gap,
		Y + (MeterRowHeight - MeterHeight) / 2,
		X + LabelWidth + Gap + MeterWidth,
		Y + (MeterRowHeight - MeterHeight) / 2 + MeterHeight };
	Y += MeterRowHeight + Gap;
	gHudSystemLabelRect = (RECT){ X, Y, X + LabelWidth, Y + MeterRowHeight };
	gHudSystemMeterRect = (RECT){ X + LabelWidth + Gap,
		Y + (MeterRowHeight - MeterHeight) / 2,
		X + LabelWidth + Gap + MeterWidth,
		Y + (MeterRowHeight - MeterHeight) / 2 + MeterHeight };
	Y += MeterRowHeight + Gap;
	gHudDiskRect = (RECT){ X, Y, X + ContentWidth, Y + SmallHeight };
	Y += SmallHeight + Gap;

	MONITORINFO Info = { .cbSize = sizeof(Info) };
	HMONITOR Monitor = gRecordingMonitor;
	if (Monitor == NULL || !GetMonitorInfoW(Monitor, &Info))
	{
		Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
		if (Monitor == NULL || !GetMonitorInfoW(Monitor, &Info))
		{
			return;
		}
	}

	int Margin = Hud__Scale(Window, 16);
	int WindowX = Info.rcWork.right - Width - Margin;
	int WindowY = Info.rcWork.bottom - Height - Margin;
	if (WindowX < Info.rcWork.left)
	{
		WindowX = Info.rcWork.left;
	}
	if (WindowY < Info.rcWork.top)
	{
		WindowY = Info.rcWork.top;
	}

	SetWindowPos(Window, HWND_TOPMOST, WindowX, WindowY, Width, Height, SWP_NOACTIVATE);
	SetWindowPos(gHudControlsWindow, HWND_TOPMOST,
		WindowX + X, WindowY + Y, ButtonsWidth, ButtonHeight, SWP_NOACTIVATE);
	SetWindowPos(gHudPauseButton, NULL, 0, 0, PauseWidth, ButtonHeight,
		SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(gHudStopButton, NULL, PauseWidth + Gap, 0, StopWidth, ButtonHeight,
		SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Hud__FillMeter(HDC Dc, const RECT* Rect, float Level, BOOL Off)
{
	FillRect(Dc, Rect, GetSysColorBrush(COLOR_WINDOW));
	if (!Off && Level > 0.0f)
	{
		int InnerWidth = max(0, Rect->right - Rect->left - 2);
		int FillWidth = (int)(Level * (float)InnerWidth + 0.5f);
		if (FillWidth > 0)
		{
			RECT Fill = { Rect->left + 1, Rect->top + 1,
				Rect->left + 1 + FillWidth, Rect->bottom - 1 };
			FillRect(Dc, &Fill, GetSysColorBrush(COLOR_HIGHLIGHT));
		}
	}
	FrameRect(Dc, Rect, GetSysColorBrush(COLOR_WINDOWFRAME));
}

static void Hud__DrawCard(HWND Window)
{
	PAINTSTRUCT Paint;
	HDC WindowDc = BeginPaint(Window, &Paint);
	RECT Client = { 0 };
	GetClientRect(Window, &Client);
	int Width = Client.right;
	int Height = Client.bottom;
	if (Width <= 0 || Height <= 0)
	{
		EndPaint(Window, &Paint);
		return;
	}

	if (gHudMemDc == NULL)
	{
		gHudMemDc = CreateCompatibleDC(WindowDc);
	}
	if (gHudMemDc != NULL)
	{
		if (gHudMemBitmap != NULL && (gHudMemWidth != Width || gHudMemHeight != Height))
		{
			SelectObject(gHudMemDc, gHudMemOldBitmap);
			DeleteObject(gHudMemBitmap);
			gHudMemBitmap = NULL;
		}
		if (gHudMemBitmap == NULL)
		{
			gHudMemBitmap = CreateCompatibleBitmap(WindowDc, Width, Height);
			gHudMemWidth = Width;
			gHudMemHeight = Height;
			if (gHudMemBitmap != NULL)
			{
				gHudMemOldBitmap = SelectObject(gHudMemDc, gHudMemBitmap);
			}
		}
	}

	HDC Dc = (gHudMemDc != NULL && gHudMemBitmap != NULL) ? gHudMemDc : WindowDc;
	BOOL HighContrast = Hud__HighContrast();
	COLORREF TextColor = GetSysColor(HighContrast ? COLOR_WINDOWTEXT : COLOR_BTNTEXT);
	COLORREF AccentColor = GetSysColor(COLOR_HIGHLIGHT);
	COLORREF AccentText = GetSysColor(COLOR_HIGHLIGHTTEXT);

	FillRect(Dc, &Client, GetSysColorBrush(HighContrast ? COLOR_WINDOW : COLOR_BTNFACE));
	FrameRect(Dc, &Client, GetSysColorBrush(COLOR_WINDOWFRAME));
	if (HighContrast)
	{
		RECT Inner = { 1, 1, Client.right - 1, Client.bottom - 1 };
		FrameRect(Dc, &Inner, GetSysColorBrush(COLOR_WINDOWFRAME));
	}

	SetBkMode(Dc, TRANSPARENT);

	// State badge: STARTING, REC or PAUSED. The word carries the state; colour
	// is never the only signal.
	FillRect(Dc, &gHudStatusRect, GetSysColorBrush(COLOR_HIGHLIGHT));
	SetBkMode(Dc, TRANSPARENT);
	SetTextColor(Dc, AccentText);
	SelectObject(Dc, gHudFontBold);
	RECT Badge = gHudStatusRect;
	LPCWSTR State = !gRecording ? L"STARTING" : (gHudPaused ? L"PAUSED" : L"REC");
	DrawTextW(Dc, State, -1, &Badge,
		DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);

	SetTextColor(Dc, TextColor);
	RECT Time = gHudTimeRect;
	DrawTextW(Dc, gHudTimeText, -1, &Time,
		DT_RIGHT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

	SelectObject(Dc, gHudFont);
	SetTextColor(Dc, gHudMicOff ? GetSysColor(COLOR_GRAYTEXT) : TextColor);
	RECT MicLabel = gHudMicLabelRect;
	DrawTextW(Dc, gHudMicOff ? L"Mic off" : L"Mic", -1, &MicLabel,
		DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
	Hud__FillMeter(Dc, &gHudMicMeterRect, gHudMicLevel, gHudMicOff);

	SetTextColor(Dc, gHudSystemOff ? GetSysColor(COLOR_GRAYTEXT) : TextColor);
	RECT SystemLabel = gHudSystemLabelRect;
	DrawTextW(Dc, gHudSystemOff ? L"System off" : L"System", -1, &SystemLabel,
		DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);
	Hud__FillMeter(Dc, &gHudSystemMeterRect, gHudSystemLevel, gHudSystemOff);

	SetTextColor(Dc, gHudDiskWarn ? AccentColor : TextColor);
	RECT Disk = gHudDiskRect;
	DrawTextW(Dc, gHudDiskText, -1, &Disk,
		DT_LEFT | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX | DT_END_ELLIPSIS);

	if (Dc != WindowDc)
	{
		BitBlt(WindowDc, 0, 0, Width, Height, Dc, 0, 0, SRCCOPY);
	}
	EndPaint(Window, &Paint);
}

static void Hud__DrawControls(HWND Window)
{
	PAINTSTRUCT Paint;
	HDC Dc = BeginPaint(Window, &Paint);
	RECT Client = { 0 };
	GetClientRect(Window, &Client);
	FillRect(Dc, &Client, GetSysColorBrush(Hud__HighContrast() ? COLOR_WINDOW : COLOR_BTNFACE));
	EndPaint(Window, &Paint);
}

static void Hud__UpdateClock(HWND Window)
{
	WCHAR Text[32];
	Recording__FormatElapsedClock(Text, _countof(Text), Recording__ActiveMilliseconds());

	BOOL Paused = gRecordingPaused != 0;
	BOOL Changed = lstrcmpW(Text, gHudTimeText) != 0 || Paused != gHudPaused;
	StrCpyNW(gHudTimeText, Text, _countof(gHudTimeText));
	gHudPaused = Paused;
	if (gHudPauseButton != NULL)
	{
		SetWindowTextW(gHudPauseButton, Paused ? L"Resume recording" : L"Pause recording");
	}
	if (Changed)
	{
		InvalidateRect(Window, NULL, FALSE);
	}
}

static int Hud__MeterPercent(float Level)
{
	if (Level <= 0.0f)
	{
		return 0;
	}
	int Percent = (int)(sqrtf(Level) * 100.0f + 0.5f);
	return min(100, Percent);
}

// Read the capture thread's non-consuming peak. The HUD keeps the running
// session maximum as well, so C1's 5-second test still reports whether a source
// moved even when the HUD sampled it every 100 ms.
static float Hud__ReadPeak(AudioCapture* Capture, BOOL Started, float* SessionMax)
{
	if (!Started || Capture->RecordClient == NULL)
	{
		return -1.0f;
	}
	float Peak = AudioCapture_GetPeakLevel(Capture);
	if (Peak > *SessionMax)
	{
		*SessionMax = Peak;
	}
	return Peak;
}

static void Hud__UpdateAudio(HWND Window)
{
	float Mic = 0.0f;
	float System = 0.0f;
	BOOL MicOff = !gConfig.CaptureMicrophone;
	BOOL SystemOff = !gConfig.CaptureAudio;
	if (gRecording)
	{
		Mic = Hud__ReadPeak(&gMicAudio, gRecordingSession.Microphone, &gRecordingMicAudioPeak);
		System = Hud__ReadPeak(&gAudio, gRecordingSession.SystemAudio, &gRecordingSystemAudioPeak);
		if (gFallbackAudio.RecordClient)
		{
			float Fallback = Hud__ReadPeak(&gFallbackAudio, gRecordingSession.SystemAudio, &gRecordingSystemAudioPeak);
			if (Fallback > System)
			{
				System = Fallback;
			}
			if (Fallback >= 0.0f)
			{
				SystemOff = FALSE;
			}
		}
		MicOff = Mic < 0.0f;
		SystemOff = System < 0.0f;
	}
	if (MicOff)
	{
		Mic = 0.0f;
	}
	if (SystemOff)
	{
		System = 0.0f;
	}

	// Peak-hold decay: one quiet block must not make the bar fall instantly.
	gHudMicLevel = fmaxf(Mic, gHudMicLevel * 0.7f);
	gHudSystemLevel = fmaxf(System, gHudSystemLevel * 0.7f);
	if (gHudMicLevel < 0.003f)
	{
		gHudMicLevel = 0.0f;
	}
	if (gHudSystemLevel < 0.003f)
	{
		gHudSystemLevel = 0.0f;
	}

	int MicPercent = Hud__MeterPercent(gHudMicLevel);
	int SystemPercent = Hud__MeterPercent(gHudSystemLevel);
	if (MicOff != gHudMicOff || SystemOff != gHudSystemOff ||
		abs(MicPercent - gHudMicPercent) >= 1 || abs(SystemPercent - gHudSystemPercent) >= 1)
	{
		gHudMicOff = MicOff;
		gHudSystemOff = SystemOff;
		gHudMicPercent = MicPercent;
		gHudSystemPercent = SystemPercent;
		InvalidateRect(Window, NULL, FALSE);
	}
}

static void Hud__FormatFree(UINT64 Bytes, WCHAR* Out, size_t Count)
{
	UINT64 MB = Bytes / (1024ull * 1024ull);
	if (MB >= 1024ull * 1024ull)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"Free: %.1f TB",
			(double)Bytes / (1024.0 * 1024.0 * 1024.0 * 1024.0));
	}
	else if (MB >= 1024)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"Free: %.1f GB",
			(double)Bytes / (1024.0 * 1024.0 * 1024.0));
	}
	else
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"Free: %llu MB", (unsigned long long)MB);
	}
}

static void Hud__UpdateDisk(HWND Window)
{
	WCHAR Text[96];
	BOOL Warn = FALSE;
	if (gDiskFreeSnapshotValid)
	{
		Hud__FormatFree(gDiskFreeSnapshotBytes, Text, _countof(Text));
		Warn = gDiskFreeSnapshotWarn;
		if (Warn)
		{
			lstrcatW(Text, L" (low)");
		}
	}
	else
	{
		// A failed query is unknown, never zero.
		lstrcpyW(Text, L"Free: unknown");
	}

	if (lstrcmpW(Text, gHudDiskText) != 0 || Warn != gHudDiskWarn)
	{
		lstrcpyW(gHudDiskText, Text);
		gHudDiskWarn = Warn;
		InvalidateRect(Window, NULL, FALSE);
	}
}

static void Hud__Command(HWND Window, int Control)
{
	if (Control == ID_HUD_PAUSE)
	{
		if (gRecording)
		{
			TogglePauseRecording();
			Hud__UpdateClock(Window);
		}
		return;
	}
	if (Control == ID_HUD_STOP)
	{
		if (gRecording)
		{
			PostMessageW(gWindow, WM_CAMSTUDIO_STOP_CAPTURE, 0, 0);
		}
		else
		{
			// Start is still opening devices. Honour the click as soon as the
			// recording reaches its start point.
			gHudStopPending = TRUE;
		}
		return;
	}
}

static LRESULT CALLBACK Hud__WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	if (Window == gHudControlsWindow)
	{
		switch (Message)
		{
		case WM_ERASEBKGND:
			return 1;
		case WM_PAINT:
			Hud__DrawControls(Window);
			return 0;
		case WM_COMMAND:
			Hud__Command(gHudWindow, LOWORD(WParam));
			return 0;
		case WM_MOUSEACTIVATE:
			return MA_NOACTIVATE;
		case WM_DESTROY:
			if (gHudControlsWindow == Window)
			{
				gHudControlsWindow = NULL;
			}
			return 0;
		}
		return DefWindowProcW(Window, Message, WParam, LParam);
	}

	switch (Message)
	{
	case WM_NCHITTEST:
		// The card also carries WS_EX_TRANSPARENT, which is what lets clicks
		// reach other processes. This is a second guard for same-thread windows.
		return HTTRANSPARENT;

	case WM_MOUSEACTIVATE:
		return MA_NOACTIVATE;

	case WM_ERASEBKGND:
		return 1;

	case WM_PAINT:
		Hud__DrawCard(Window);
		return 0;

	case WM_TIMER:
		if (WParam == CAMSTUDIO_HUD_AUDIO_TIMER)
		{
			Hud__UpdateAudio(Window);
			return 0;
		}
		if (WParam == CAMSTUDIO_HUD_CLOCK_TIMER)
		{
			Hud__UpdateClock(Window);
			return 0;
		}
		if (WParam == CAMSTUDIO_HUD_DISK_TIMER)
		{
			Hud__UpdateDisk(Window);
			return 0;
		}
		return 0;

	case WM_DPICHANGED:
		Hud__CreateFonts(Window);
		if (gHudPauseButton != NULL)
		{
			SendMessageW(gHudPauseButton, WM_SETFONT, (WPARAM)gHudFont, TRUE);
		}
		if (gHudStopButton != NULL)
		{
			SendMessageW(gHudStopButton, WM_SETFONT, (WPARAM)gHudFont, TRUE);
		}
		Hud__Layout(Window);
		InvalidateRect(Window, NULL, FALSE);
		return 0;

	case WM_DESTROY:
		KillTimer(Window, CAMSTUDIO_HUD_AUDIO_TIMER);
		KillTimer(Window, CAMSTUDIO_HUD_CLOCK_TIMER);
		KillTimer(Window, CAMSTUDIO_HUD_DISK_TIMER);
		Hud__DeleteFonts();
		if (gHudMemDc != NULL)
		{
			if (gHudMemBitmap != NULL)
			{
				SelectObject(gHudMemDc, gHudMemOldBitmap);
				DeleteObject(gHudMemBitmap);
				gHudMemBitmap = NULL;
			}
			DeleteDC(gHudMemDc);
			gHudMemDc = NULL;
		}
		else if (gHudMemBitmap != NULL)
		{
			DeleteObject(gHudMemBitmap);
			gHudMemBitmap = NULL;
		}
		gHudMemWidth = 0;
		gHudMemHeight = 0;
		if (gHudWindow == Window)
		{
			gHudWindow = NULL;
			gHudPauseButton = NULL;
			gHudStopButton = NULL;
		}
		return 0;
	}

	return DefWindowProcW(Window, Message, WParam, LParam);
}

static void Hud__RegisterClass(void)
{
	if (gHudClassRegistered)
	{
		return;
	}
	WNDCLASSEXW WindowClass =
	{
		.cbSize = sizeof(WindowClass),
		.style = 0,
		.lpfnWndProc = Hud__WindowProc,
		.hInstance = GetModuleHandleW(NULL),
		.hCursor = gCursorArrow,
		.lpszClassName = CAMSTUDIO_HUD_CLASS,
	};
	if (RegisterClassExW(&WindowClass) != 0 || GetLastError() == ERROR_CLASS_ALREADY_EXISTS)
	{
		gHudClassRegistered = TRUE;
	}
}

static void Hud_Close(void)
{
	HWND Window = gHudWindow;
	gHudWindow = NULL;
	gHudPauseButton = NULL;
	gHudStopButton = NULL;
	if (gHudControlsWindow != NULL && IsWindow(gHudControlsWindow))
	{
		DestroyWindow(gHudControlsWindow);
	}
	gHudControlsWindow = NULL;
	if (Window != NULL && IsWindow(Window))
	{
		DestroyWindow(Window);
	}
}

static void Hud_Show(HMONITOR Monitor)
{
	if (!gConfig.ShowRecordingHUD || gCliOneShot || gAppClosing)
	{
		return;
	}
	Hud_Close();

	if (Monitor == NULL)
	{
		Monitor = MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
	}
	MONITORINFO Info = { .cbSize = sizeof(Info) };
	if (Monitor == NULL || !GetMonitorInfoW(Monitor, &Info))
	{
		return;
	}

	Hud__RegisterClass();
	if (!gHudClassRegistered)
	{
		return;
	}

	// Create the card on the recorded monitor so GetDpiForWindow measures the
	// right scaling before the final bottom-right placement.
	int StartX = Info.rcWork.right - 1;
	int StartY = Info.rcWork.bottom - 1;
	HWND Window = CreateWindowExW(
		WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST | WS_EX_LAYERED | WS_EX_TRANSPARENT,
		CAMSTUDIO_HUD_CLASS, L"CamStudio recording HUD", WS_POPUP,
		StartX, StartY, 1, 1, gWindow, NULL, GetModuleHandleW(NULL), NULL);
	if (Window == NULL)
	{
		return;
	}
	gHudWindow = Window;
	Hud__CreateFonts(Window);

	gHudControlsWindow = CreateWindowExW(
		WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TOPMOST,
		CAMSTUDIO_HUD_CLASS, L"CamStudio recording HUD controls", WS_POPUP,
		StartX, StartY, 1, 1, Window, NULL, GetModuleHandleW(NULL), NULL);
	if (gHudControlsWindow == NULL)
	{
		Hud_Close();
		return;
	}

	gHudPauseButton = CreateWindowExW(0, L"BUTTON", L"Pause recording",
		WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
		gHudControlsWindow, (HMENU)(INT_PTR)ID_HUD_PAUSE, GetModuleHandleW(NULL), NULL);
	gHudStopButton = CreateWindowExW(0, L"BUTTON", L"Stop recording",
		WS_CHILD | WS_VISIBLE | BS_PUSHBUTTON, 0, 0, 0, 0,
		gHudControlsWindow, (HMENU)(INT_PTR)ID_HUD_STOP, GetModuleHandleW(NULL), NULL);
	if (gHudPauseButton == NULL || gHudStopButton == NULL)
	{
		Hud_Close();
		return;
	}
	SendMessageW(gHudPauseButton, WM_SETFONT, (WPARAM)gHudFont, TRUE);
	SendMessageW(gHudStopButton, WM_SETFONT, (WPARAM)gHudFont, TRUE);
	// Pause is meaningless until the encoder is actually running. Stop is
	// accepted during setup and honoured as soon as recording starts.
	EnableWindow(gHudPauseButton, FALSE);

	SetLayeredWindowAttributes(Window, 0, 255, LWA_ALPHA);
	Hud__Layout(Window);

	// Set display affinity while both windows are still hidden. If the OS
	// cannot exclude them, do not show a HUD at all: a black or captured card
	// in the recording is worse than no HUD.
	if (!SetWindowDisplayAffinity(Window, WDA_EXCLUDEFROMCAPTURE) ||
		!SetWindowDisplayAffinity(gHudControlsWindow, WDA_EXCLUDEFROMCAPTURE))
	{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		WCHAR Trace[96];
		StrFormat(Trace, L"hud.exclude_failed error=%u", GetLastError());
		AppendStopTrace(Trace);
#endif
		Hud_Close();
		return;
	}

	gHudMicLevel = 0.0f;
	gHudSystemLevel = 0.0f;
	gHudMicPercent = 0;
	gHudSystemPercent = 0;
	gHudMicOff = gRecording ? !gRecordingSession.Microphone : !gConfig.CaptureMicrophone;
	gHudSystemOff = gRecording ? !gRecordingSession.SystemAudio : !gConfig.CaptureAudio;
	gHudPaused = gRecordingPaused != 0;
	gHudStopPending = FALSE;
	lstrcpyW(gHudTimeText, L"00:00:00");
	lstrcpyW(gHudDiskText, L"Free: unknown");
	gHudDiskWarn = FALSE;
	Hud__UpdateClock(Window);
	Hud__UpdateAudio(Window);
	Hud__UpdateDisk(Window);

	SetTimer(Window, CAMSTUDIO_HUD_AUDIO_TIMER, CAMSTUDIO_HUD_AUDIO_INTERVAL, NULL);
	SetTimer(Window, CAMSTUDIO_HUD_CLOCK_TIMER, CAMSTUDIO_HUD_CLOCK_INTERVAL, NULL);
	SetTimer(Window, CAMSTUDIO_HUD_DISK_TIMER, CAMSTUDIO_HUD_DISK_INTERVAL, NULL);

	SetWindowPos(Window, HWND_TOPMOST, 0, 0, 0, 0,
		SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
	SetWindowPos(gHudControlsWindow, HWND_TOPMOST, 0, 0, 0, 0,
		SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW | SWP_NOACTIVATE);
	InvalidateRect(Window, NULL, FALSE);
	InvalidateRect(gHudControlsWindow, NULL, FALSE);

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(L"hud.shown");
#endif
}

static void StartRecording(ID3D11Device* Device, HWND Window)
{
	CancelDelayedCapture();
	Recording__CloseSummary();
	if (gHudWindow == NULL)
	{
		// The capture handlers show the HUD before their slow setup. This is a
		// safety net for any other caller; it still happens before encoder or
		// audio start.
		Hud_Show(gRecordingMonitor);
	}

	if (!gCliOutputPath[0] && !EnsureOutputDirectoryExists(gConfig.OutputFolder))
	{
		ShowNotification(L"Output folder does not exist and could not be created.", L"Cannot Start Recording", NIIF_WARNING);
		Hud_Close();
		ScreenCapture_Stop(&gCapture);
		ID3D11Device_Release(Device);
		return;
	}

	BOOL PathsReady = FALSE;
	if (gCliOutputPath[0])
	{
		PathsReady = BuildRecordingPathsFromCliOutput(gCliOutputPath);
	}
	else
	{
		SYSTEMTIME Time;
		GetLocalTime(&Time);
		PathsReady = BuildRecordingPaths(&Time);
	}

	if (!PathsReady)
	{
		ShowNotification(L"Cannot prepare output file path. Check output folder/path.", L"Cannot Start Recording", NIIF_WARNING);
		Hud_Close();
		ScreenCapture_Stop(&gCapture);
		ID3D11Device_Release(Device);
		return;
	}

	// One stop trace per recording, named after the finished file and fixed for
	// the whole session, so the rename cannot move the rest of the trace.
	BuildRecordingTracePath();

	WCHAR OutputDirectory[MAX_PATH];
	StrCpyNW(OutputDirectory, gRecordingPath, _countof(OutputDirectory));
	if (!PathRemoveFileSpecW(OutputDirectory) || OutputDirectory[0] == 0)
	{
		ShowNotification(L"Cannot prepare output folder. Check output folder/path.", L"Cannot Start Recording", NIIF_WARNING);
		Hud_Close();
		ScreenCapture_Stop(&gCapture);
		ID3D11Device_Release(Device);
		return;
	}

	DWORD OutputWriteError = ERROR_SUCCESS;
	if (!TestOutputDirectoryWritable(OutputDirectory, &OutputWriteError))
	{
		WCHAR Reason[256];
		Reason[0] = 0;
		DWORD ReasonLength = FormatMessageW(FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
			NULL, OutputWriteError, 0, Reason, _countof(Reason), NULL);
		if (ReasonLength > 0)
		{
			while (ReasonLength > 0 && (Reason[ReasonLength - 1] == L'\r' || Reason[ReasonLength - 1] == L'\n'))
			{
				Reason[--ReasonLength] = 0;
			}
		}
		else
		{
			StrCpyW(Reason, L"Unknown system error");
		}

		WCHAR Text[1024];
		StrFormat(Text,
			L"Output folder is not writable.\n\nFolder: %ls\nError: %u (%ls)\n\nIf this is a OneDrive or protected folder, choose a local folder (for example C:\\Users\\<you>\\Videos\\CamStudio) or allow CamStudio through Windows Controlled Folder Access.",
			OutputDirectory, OutputWriteError, Reason);
		Hud_Close();
		Tray__SetProblem(L"recording did not start");
		CamStudio_ShowMessage(Text, L"Cannot Start Recording", MB_ICONWARNING);
		ScreenCapture_Stop(&gCapture);
		ID3D11Device_Release(Device);
		return;
	}

	UINT64 StartupFreeBytes = 0;
	BOOL StartupFreeKnown = FALSE;
	if (DiskGuardEnabled())
	{
		UINT64 FreeBytes = 0;
		DWORD SpaceError = ERROR_SUCCESS;
		if (!QueryDiskFreeBytes(OutputDirectory, &FreeBytes, &SpaceError))
		{
			WCHAR ErrorText[320];
			WCHAR Text[1024];
			FormatDiskError(SpaceError, ErrorText, _countof(ErrorText));
			StrFormat(Text,
				L"CamStudio could not check free disk space, so recording was not started.\n\n"
				L"Folder: %ls\nError: %ls\n\n"
				L"Check that the folder exists and is available, or choose another output folder in Settings.",
				OutputDirectory, ErrorText);
			Hud_Close();
			if (gCliOneShot)
			{
				Recording__WriteCliWarning(Text);
			}
			else
			{
				Tray__SetProblem(L"recording did not start");
				CamStudio_ShowMessage(Text, L"Cannot Start Recording", MB_ICONWARNING);
			}
			ScreenCapture_Stop(&gCapture);
			ID3D11Device_Release(Device);
			return;
		}

		StartupFreeBytes = FreeBytes;
		StartupFreeKnown = TRUE;

		UINT64 GuardBytes = DiskGuardBytes();
		if (FreeBytes < GuardBytes)
		{
			WCHAR FreeText[64];
			WCHAR GuardText[64];
			WCHAR Text[1024];
			FormatDiskSpace(FreeBytes, FreeText, _countof(FreeText));
			FormatDiskSpace(GuardBytes, GuardText, _countof(GuardText));
			StrFormat(Text,
				L"Not enough free disk space to start recording.\n\n"
				L"Folder: %ls\nFree space: %ls\nRequired: %ls (disk guard)\n\n"
				L"Free some space on this drive, or choose another output folder in Settings.",
				OutputDirectory, FreeText, GuardText);
			Hud_Close();
			if (gCliOneShot)
			{
				Recording__WriteCliWarning(Text);
			}
			else
			{
				Tray__SetProblem(L"recording did not start");
				CamStudio_ShowMessage(Text, L"Cannot Start Recording", MB_ICONWARNING);
			}
			ScreenCapture_Stop(&gCapture);
			ID3D11Device_Release(Device);
			return;
		}
	}

	DWM_TIMING_INFO Info = { .cbSize = sizeof(Info) };
	HRESULT TimingResult = DwmGetCompositionTimingInfo(NULL, &Info);

	DWORD FramerateNum = Info.rateCompose.uiNumerator;
	DWORD FramerateDen = Info.rateCompose.uiDenominator;
	if (FAILED(TimingResult) || FramerateNum == 0 || FramerateDen == 0)
	{
		// Composition timing is unavailable (e.g. composition disabled), so the
		// query leaves the rate at 0/0. Assume 60/1 instead of dividing by zero below.
		FramerateNum = 60;
		FramerateDen = 1;
	}
	if (gConfig.VideoMaxFramerate > 0 && gConfig.VideoMaxFramerate * FramerateDen < FramerateNum)
	{
		// limit rate only if max framerate is specified and it is lower than compositor framerate
		gRecordingLimitFramerate = gConfig.VideoMaxFramerate;
		FramerateNum = gConfig.VideoMaxFramerate;
		FramerateDen = 1;
	}
	else
	{
		gRecordingLimitFramerate = 0;
	}

	DWORD RecordingMaxFramerate = DIV_ROUND_UP(FramerateNum, FramerateDen);
	if (RecordingMaxFramerate == 0)
	{
		RecordingMaxFramerate = 1;
	}
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	{
		WCHAR Text[128];
		StrFormat(Text, L"capture.compositor %u/%u effective=%u/%u",
			Info.rateCompose.uiNumerator, Info.rateCompose.uiDenominator,
			FramerateNum, FramerateDen);
		AppendStopTrace(Text);
	}
#endif

	if (gConfig.EnableAdaptiveGovernor)
	{
		DWORD BitrateFloorFps = 1;
		if (gConfig.VideoBitrate > 0)
		{
			BitrateFloorFps = (DWORD)(((UINT64)RecordingMaxFramerate * gConfig.MinAdaptiveBitrateKbps + gConfig.VideoBitrate - 1) / gConfig.VideoBitrate);
			BitrateFloorFps = max(1, BitrateFloorFps);
		}
		gRecordingAdaptiveMaxFramerate = RecordingMaxFramerate;
		gRecordingAdaptiveMinFramerate = max(1, max(gConfig.MinAdaptiveFps, BitrateFloorFps));
		gRecordingAdaptiveMinFramerate = min(gRecordingAdaptiveMinFramerate, gRecordingAdaptiveMaxFramerate);
	gRecordingAdaptiveFramerate = gRecordingAdaptiveMaxFramerate;
	}
	else
	{
		gRecordingAdaptiveMaxFramerate = 0;
		gRecordingAdaptiveMinFramerate = 0;
		gRecordingAdaptiveFramerate = 0;
	}

	EncoderConfig EncConfig =
	{
		.Width = gCapture.Rect.right - gCapture.Rect.left,
		.Height = gCapture.Rect.bottom - gCapture.Rect.top,
		.FramerateNum = FramerateNum,
		.FramerateDen = FramerateDen,
		.Config = &gConfig,
	};
	if (EncConfig.Width == 0 || EncConfig.Height == 0)
	{
		// ScreenCapture__GetRect returns {0} when the DWM bounds query fails, and a
		// zero-sized encoder would copy into a null texture on the first frame.
		ShowNotification(L"The selected window has no capture area. It may be minimized or off-screen.", L"Cannot Start Recording", NIIF_WARNING);
		Hud_Close();
		ScreenCapture_Stop(&gCapture);
		ID3D11Device_Release(Device);
		return;
	}
	BOOL StartedSystemAudio = FALSE;
	BOOL StartedFallbackAudio = FALSE;
	BOOL UsingApplicationLocal = FALSE;
	BOOL StartedMicrophone = FALSE;
	BOOL AnyAudioRequested = gConfig.CaptureAudio || gConfig.CaptureMicrophone;
	BOOL AnyAudioStarted = FALSE;
	ZeroMemory(&gAudio, sizeof(gAudio));
	ZeroMemory(&gMicAudio, sizeof(gMicAudio));
	ZeroMemory(&gFallbackAudio, sizeof(gFallbackAudio));
	gUsingFallbackAudio = FALSE;
	gFallbackLastProcessSignal = GetTickCount();

	if (AnyAudioRequested)
	{

		if (gConfig.CaptureAudio)
		{
			HWND ApplicationWindow = gConfig.ApplicationLocalAudio && AudioCapture_CanCaptureApplicationLocal() ? Window : NULL;
			UsingApplicationLocal = ApplicationWindow != NULL;
			if (!AudioCapture_Start(&gAudio, ApplicationWindow))
			{
				Hud_Close();
				ShowNotification(L"Cannot capture audio!", L"Cannot Start Recording", NIIF_WARNING);
				ScreenCapture_Stop(&gCapture);
				ID3D11Device_Release(Device);
				return;
			}
			StartedSystemAudio = TRUE;
			AnyAudioStarted = TRUE;
			EncConfig.AudioFormat = gAudio.Format;

			if (UsingApplicationLocal && gConfig.ApplicationLocalAudioFallback)
			{
				// The process stream cannot see Communications-category audio
				// (Teams/Zoom calls). Run endpoint loopback beside it, in the
				// same format, and let the encoder switch when the target is
				// silent. Off by default; no effect unless the user opts in.
				if (AudioCapture_StartEndpoint(&gFallbackAudio, gAudio.Format))
				{
					StartedFallbackAudio = TRUE;
				}
			}
		}

		if (gConfig.CaptureMicrophone)
		{
			LPCWSTR MicDeviceId = (gConfig.MicrophoneDeviceId[0] != L'\0') ? gConfig.MicrophoneDeviceId : NULL;
			const WAVEFORMATEX* MicPreferredFormat = StartedSystemAudio ? gAudio.Format : NULL;
			if (!AudioCapture_StartMicrophone(&gMicAudio, MicDeviceId, MicPreferredFormat))
			{
				ShowNotification(L"Microphone capture failed.", L"Warning", NIIF_WARNING);
				if (!StartedSystemAudio)
				{
					Hud_Close();
					ScreenCapture_Stop(&gCapture);
					ID3D11Device_Release(Device);
					return;
				}
			}
			else
			{
				StartedMicrophone = TRUE;
				AnyAudioStarted = TRUE;
				if (!StartedSystemAudio)
				{
					EncConfig.AudioFormat = gMicAudio.Format;
				}
			}
		}

		// The microphone is mixed into the single audio track. There is no
		// second (dual-track) stream any more (B13).
		EncConfig.CaptureMicrophone = FALSE;
		EncConfig.MicFormat = NULL;
	}
	BOOL StartedEncoder = Encoder_Start(&gEncoder, Device, gRecordingTempPath, &EncConfig);
	if (!StartedEncoder)
	{
		gRecordingTempPath[0] = 0;
		if (AnyAudioStarted)
		{
			if (StartedFallbackAudio)
			{
				AudioCapture_Stop(&gFallbackAudio);
				ZeroMemory(&gFallbackAudio, sizeof(gFallbackAudio));
			}
			if (StartedMicrophone)
			{
				AudioCapture_Stop(&gMicAudio);
				ZeroMemory(&gMicAudio, sizeof(gMicAudio));
			}
			if (StartedSystemAudio)
			{
				AudioCapture_Stop(&gAudio);
				ZeroMemory(&gAudio, sizeof(gAudio));
			}
		}
		Hud_Close();
		ScreenCapture_Stop(&gCapture);
		ID3D11Device_Release(Device);
		return;
	}

	gRecordingNextTooltip = 0;
	gRecordingNextEncode = 0;
	gRecordingEncodeFramerate = 0;
	gRecordingLastFrame = 0;
	gRecordingDroppedFrames = 0;
	InterlockedExchange(&gRecordingWriteFailed, 0);
	InterlockedExchange(&gRecordingEncoderStalled, 0);
	InterlockedExchange(&gVideoEncoderBusyCount, 0);
	InterlockedExchange(&gVideoFrameEncodeBusyCount, 0);
	InterlockedExchange(&gVideoUpdateEncodeBusyCount, 0);

	// Snapshot the session now. Settings cannot change mid-recording, and the
	// manifest must describe the encoder that was actually started.
	ZeroMemory(&gRecordingSession, sizeof(gRecordingSession));
	gRecordingSession.CaptureMode = gRecordingCaptureMode != 0 ? gRecordingCaptureMode : HOT_RECORD_MONITOR;
	gRecordingSession.VideoCodec = gConfig.VideoCodec;
	gRecordingSession.VideoProfile = gConfig.VideoProfile;
	gRecordingSession.HardwareEncoder = gConfig.HardwareEncoder;
	gRecordingSession.Fragmented = OutputUsesFragmentedContainer();
	gRecordingSession.SystemAudio = StartedSystemAudio;
	gRecordingSession.Microphone = StartedMicrophone;
	gRecordingSession.AudioCodec = gConfig.AudioCodec;
	gRecordingSession.AudioChannels = gConfig.AudioChannels;
	gRecordingSession.AudioSampleRate = gConfig.AudioSamplerate;
	GetSystemTimePreciseAsFileTime(&gRecordingSession.StartedAt);
	gRecordingSession.HaveStartedAt = TRUE;

	gRecordingHaveEndUtc = FALSE;
	gRecordingSystemAudioOverflow = 0;
	gRecordingMicAudioOverflow = 0;
	gRecordingSystemAudioPeak = 0.0f;
	gRecordingMicAudioPeak = 0.0f;

	LARGE_INTEGER RecordingStartTime;
	QueryPerformanceCounter(&RecordingStartTime);
	gRecordingStartTime = RecordingStartTime.QuadPart;
	gRecordingMediaStartTime = 0;
	gRecordingPaused = FALSE;
	gRecordingPauseStartTime = 0;
	gRecordingPausedTime = 0;
	gAudioOutputTime = 0;
	gAudioOutputRemainder = 0;
	gAudioClockJumpCount = 0;
	gAudioClockJumpTotalMs = 0;
	ZeroMemory(&gPendingSystemAudio, sizeof(gPendingSystemAudio));
	ZeroMemory(&gPendingMicAudio, sizeof(gPendingMicAudio));
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	gDiagFrameCallbackCount = 0;
	gDiagFrameCallbackMaxGap = 0;
	gDiagFrameWorkTotal = 0;
	gDiagFrameWorkCount = 0;
	gDiagFrameLastEnter = 0;
	gDiagFrameIntervalTotal = 0;
	gDiagFrameCallbackLastTime = 0;
	gDiagTraceNextHeartbeat = RecordingStartTime.QuadPart + gTickFreq.QuadPart;
#endif
	ResetAdaptiveWindow();
	ScreenCapture_Start(&gCapture, gConfig.MouseCursor, gConfig.ShowRecordingBorder);

	if (HasActiveAudioCapture())
	{
		SetTimer(gWindow, CAMSTUDIO_AUDIO_CAPTURE_TIMER, CAMSTUDIO_AUDIO_CAPTURE_INTERVAL, NULL);
	}
	UINT_PTR UpdateTimer = SetTimer(gWindow, CAMSTUDIO_VIDEO_UPDATE_TIMER, CAMSTUDIO_VIDEO_UPDATE_INTERVAL, NULL);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	{
		WCHAR Text[96];
		StrFormat(Text, L"timer.video_set ret=%llu", (unsigned long long)UpdateTimer);
		AppendStopTrace(Text);
	}
#else
	UNREFERENCED_PARAMETER(UpdateTimer);
#endif
	gRecording = TRUE;
	Tray__ClearProblem();
	StartDiskGuard(OutputDirectory);
	if (StartupFreeKnown)
	{
		// The start-time guard check already has a fresh value; seed the HUD
		// snapshot so free space is visible immediately.
		gDiskFreeSnapshotBytes = StartupFreeBytes;
		gDiskFreeSnapshotValid = TRUE;
		gDiskFreeSnapshotWarn = DiskGuardEnabled() && StartupFreeBytes <= DiskWarningBytes();
	}
	if (gHudWindow != NULL)
	{
		// The HUD was shown before the slow setup; refresh it now that audio
		// and encoder state are final. A Stop clicked during setup is honoured
		// here rather than being ignored.
		EnableWindow(gHudPauseButton, TRUE);
		Hud__UpdateClock(gHudWindow);
		Hud__UpdateAudio(gHudWindow);
		Hud__UpdateDisk(gHudWindow);
		InvalidateRect(gHudWindow, NULL, FALSE);
		if (gHudStopPending)
		{
			gHudStopPending = FALSE;
			PostMessageW(gWindow, WM_CAMSTUDIO_STOP_CAPTURE, 0, 0);
		}
	}
	UpdateTrayIcon(GetCurrentTrayIcon());
	UpdateRecordingTrayTitle();
	Tray__StartClock();
	gRecordingState = SetThreadExecutionState(ES_CONTINUOUS | ES_DISPLAY_REQUIRED);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(L"recording.started");
#endif

	ID3D11Device_Release(Device);
}

static BOOL OutputUsesFragmentedContainer(void)
{
	// Matches the container selection in Encoder_Start: only H.264 supports
	// MFTranscodeContainerType_FMPEG4 in this build.
	return gConfig.FragmentedOutput && gConfig.VideoCodec == CONFIG_VIDEO_H264;
}

static void StopRecording(void)
{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(L"stop.begin");
#endif
	// Remove the HUD before any stop work so it is gone before the last frames
	// and cannot outlive the recording.
	Hud_Close();
	Tray__StopClock();
	gRecordingMonitor = NULL;

	// The summary and manifest report the wall-clock window as well as the
	// file timeline; capture it before any stop work can take seconds.
	GetSystemTimePreciseAsFileTime(&gRecordingEndUtc);
	gRecordingHaveEndUtc = TRUE;

	BOOL WasPaused = gRecordingPaused;
	if (WasPaused)
	{
		LARGE_INTEGER Time;
		QueryPerformanceCounter(&Time);
		gRecordingPausedTime += Time.QuadPart - gRecordingPauseStartTime;
		gRecordingPauseStartTime = 0;
		gRecordingPaused = FALSE;
	}

	BOOL SavedWithFinalName = FALSE;

	gRecording = FALSE;
	gRecordingStartTime = 0;
	SetThreadExecutionState(gRecordingState);

	if (HasActiveAudioCapture())
	{
		KillTimer(gWindow, CAMSTUDIO_AUDIO_CAPTURE_TIMER);
		InterlockedExchange(&gAudioEncodeRequested, 0);
	}

	KillTimer(gWindow, CAMSTUDIO_VIDEO_UPDATE_TIMER);
	InterlockedExchange(&gVideoUpdateRequested, 0);
	StopDiskGuard();
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(L"stop.video_timer_stopped");
#endif

	// Stop capture callbacks first so audio drain does not compete with new video work during shutdown.
	ScreenCapture_Stop(&gCapture);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(L"stop.capture_stopped");
	AppendStopTrace(L"stop.video_state_wait_begin");
#endif
	EnterCriticalSection(&gVideoEncodeLock);
	LeaveCriticalSection(&gVideoEncodeLock);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(L"stop.video_state_wait_done");
	AppendStopTrace(L"stop.video_encoder_wait_begin");
	AppendVideoEncoderWaitCountsTrace(L"stop.video_encoder_wait_counts");
#endif
	// Producers no longer perform writer calls, so this is normally immediate.
	// It still has a deadline: a producer stuck in GPU work must not stop us.
	BOOL ProducersIdle = WaitForVideoEncoderIdle(STOP_PRODUCER_WAIT_MS);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(ProducersIdle ? L"stop.video_encoder_wait_done" : L"stop.video_encoder_wait_timeout");
#else
	(void)ProducersIdle;
#endif

	BOOL AudioLockHeld = FALSE;

	if (HasActiveAudioCapture())
	{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		AppendStopTrace(L"stop.audio_drain_begin");
#endif
		// Bounded: the audio thread can be busy, and it must not be able to
		// freeze the window on the way out.
		if (EnterAudioEncodeLockWithTimeout(STOP_AUDIO_LOCK_WAIT_MS))
		{
			AudioLockHeld = TRUE;
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
			AppendStopTrace(L"stop.audio_lock_acquired");
#endif
			if (gAudio.RecordClient)
			{
				AudioCapture_Flush(&gAudio);
			}
			if (gMicAudio.RecordClient)
			{
				AudioCapture_Flush(&gMicAudio);
			}
			if (gFallbackAudio.RecordClient)
			{
				AudioCapture_Flush(&gFallbackAudio);
			}
			if (WasPaused)
			{
				DrainCapturedAudio();
			}
			else
			{
				EncodeCapturedAudio(TRUE, NowQpc() + (UINT64)STOP_AUDIO_DRAIN_BUDGET_MS * (UINT64)gTickFreq.QuadPart / 1000);
			}
			ResetPendingCapturedAudio();
			LeaveCriticalSection(&gAudioEncodeLock);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
			AppendStopTrace(L"stop.audio_drain_done");
#endif
		}
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		else
		{
			AppendStopTrace(L"stop.audio_lock_timeout");
		}
#endif
	}
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	// Unconditionally: this used to sit inside the audio block, so a recording
	// without audio produced no sidecar at all. The audio clients are still live
	// here, so the audio counters are still captured when audio was used.
	AppendStopTrace(L"stop.diag_begin");
	WriteCaptureDiagnosticsSidecar();
	AppendStopTrace(L"stop.diag_done");
#endif
	// Capture ring drops are zeroed when the clients stop. Keep them for the
	// summary and manifest; the clients are still alive here.
	gRecordingSystemAudioOverflow = gAudio.RecordClient
		? atomic_load_explicit(&gAudio.OverflowCount, memory_order_relaxed) : 0;
	if (gFallbackAudio.RecordClient)
	{
		gRecordingSystemAudioOverflow += atomic_load_explicit(&gFallbackAudio.OverflowCount, memory_order_relaxed);
	}
	gRecordingMicAudioOverflow = gMicAudio.RecordClient
		? atomic_load_explicit(&gMicAudio.OverflowCount, memory_order_relaxed) : 0;
	// The pre-flight test reports whether the source was actually moving. Read
	// the capture thread's peak before the clients are stopped and zeroed. The
	// HUD reads the same non-consuming peak every 100 ms and keeps a running
	// maximum, so combine that with the last snapshot instead of overwriting it.
	if (gAudio.RecordClient)
	{
		float Peak = AudioCapture_GetPeakLevel(&gAudio);
		if (Peak > gRecordingSystemAudioPeak)
		{
			gRecordingSystemAudioPeak = Peak;
		}
	}
	if (gMicAudio.RecordClient)
	{
		float Peak = AudioCapture_GetPeakLevel(&gMicAudio);
		if (Peak > gRecordingMicAudioPeak)
		{
			gRecordingMicAudioPeak = Peak;
		}
	}
	if (gFallbackAudio.RecordClient)
	{
		float Peak = AudioCapture_GetPeakLevel(&gFallbackAudio);
		if (Peak > gRecordingSystemAudioPeak)
		{
			gRecordingSystemAudioPeak = Peak;
		}
	}
	// Only tear down the audio clients if we actually own them. A timed-out
	// acquire means the audio thread is still inside them; touching them then
	// would be a use-after-free, so the recording is abandoned instead.
	if (AudioLockHeld && HasActiveAudioCapture())
	{
		if (gFallbackAudio.RecordClient)
		{
			AudioCapture_Stop(&gFallbackAudio);
			ZeroMemory(&gFallbackAudio, sizeof(gFallbackAudio));
		}
		if (gMicAudio.RecordClient)
		{
			AudioCapture_Stop(&gMicAudio);
			ZeroMemory(&gMicAudio, sizeof(gMicAudio));
		}
		if (gAudio.RecordClient)
		{
			AudioCapture_Stop(&gAudio);
			ZeroMemory(&gAudio, sizeof(gAudio));
		}
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		AppendStopTrace(L"stop.audio_capture_stopped");
#endif
	}
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(L"stop.encoder_stop_begin");
#endif
	// Bounded join: the encoder thread empties the queue and finalizes. If it
	// stopped making progress inside MF, stop fails after the deadline and the
	// unreadable .tmp is kept instead of hanging the app.
	BOOL Finalized = FALSE;
	BOOL EncoderTimedOut = FALSE;
	if (!ProducersIdle || (HasActiveAudioCapture() && !AudioLockHeld))
	{
		// A producer or the audio thread still owns encoder/client resources.
		// Finalizing would race it, so leave everything alive and exit instead.
		gStopUnsafeToJoinWorkers = TRUE;
		Encoder_Abandon(&gEncoder);
		EncoderTimedOut = TRUE;
	}
	else
	{
		Finalized = Encoder_Stop(&gEncoder);
		EncoderTimedOut = gEncoder.StopTimedOut;
		if (EncoderTimedOut)
		{
			gStopUnsafeToJoinWorkers = TRUE;
		}
	}
	BOOL HaveContent = EncoderTimedOut ? FALSE : gEncoder.VideoHaveLastFrame;
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(EncoderTimedOut ? L"stop.encoder_stop_timeout" : L"stop.encoder_stop_done");
#endif
	BOOL WriteFailed = InterlockedCompareExchange(&gRecordingWriteFailed, 0, 0) != 0;
	if (gRecordingTempPath[0])
	{
		BOOL Renamed = FALSE;
		if (Finalized)
		{
			Renamed = MoveFileExW(gRecordingTempPath, gRecordingPath, MOVEFILE_COPY_ALLOWED | MOVEFILE_REPLACE_EXISTING);
		}

		if (EncoderTimedOut)
		{
			NoteRecordingProblem();
			Tray__SetProblem(L"recording ended early");
			if (!gCliOneShot)
			{
				WCHAR Text[1024];
				if (OutputUsesFragmentedContainer())
				{
					StrFormat(Text,
						L"CamStudio's encoder stopped responding, so the recording was ended early.\n\n"
						L"The file was written in a crash-safe format, so it plays up to the point where it stopped. "
						L"It has been kept here:\n\n%ls\n\n"
						L"CamStudio will now close; please start it again before recording.",
						gRecordingTempPath);
				}
				else
				{
					StrFormat(Text,
						L"CamStudio's encoder stopped responding and the recording could not be finished.\n\n"
						L"The unfinished file has been kept here:\n\n%ls\n\n"
						L"It will not play until it is repaired. CamStudio will now close; "
						L"please start it again before recording.",
						gRecordingTempPath);
				}
				MessageBoxW(NULL, Text,
					OutputUsesFragmentedContainer() ? L"Recording Stopped Early" : L"Recording Not Saved",
					OutputUsesFragmentedContainer() ? MB_ICONWARNING : MB_ICONERROR);
			}
			StrCpyW(gRecordingPath, gRecordingTempPath);
		}
		else if (!HaveContent && !WriteFailed)
		{
			// No frame was ever encoded, so there is no usable recording to keep.
			// Remove it rather than presenting an empty file as a normal save.
			DeleteFileW(Renamed ? gRecordingPath : gRecordingTempPath);
			gRecordingPath[0] = 0;
			NoteRecordingProblem();
			CamStudio_ShowMessage(
				L"Nothing was recorded.\n\nThe recording was too short to capture a picture, so no file was saved.",
				L"Nothing Recorded", MB_ICONINFORMATION);
		}
		else if (Finalized && Renamed)
		{
			SavedWithFinalName = TRUE;
			if (InterlockedCompareExchange(&gRecordingEncoderStalled, 0, 0) != 0)
			{
				NoteRecordingProblem();
				Tray__SetProblem(L"recording ended early");
				if (!gCliOneShot)
				{
					WCHAR Text[1024];
					StrFormat(Text,
						L"The encoder stopped responding for several seconds, so the recording was ended early. "
						L"Everything recorded up to that point was saved here:\n\n%ls\n\n"
						L"You can still play this file.",
						gRecordingPath);
					MessageBoxW(NULL, Text, L"Recording Stopped Early", MB_ICONWARNING);
				}
			}
			else if (WriteFailed)
			{
				NoteRecordingProblem();
				Tray__SetProblem(L"recording ended early");
				WCHAR Text[1024];
				StrFormat(Text,
					L"The recording stopped early because the file could not be written. "
					L"This usually means the disk is full or the output folder is no longer available.\n\n"
					L"Everything recorded up to that point was saved here:\n\n%ls\n\n"
					L"You can still play this file.",
					gRecordingPath);
				MessageBoxW(NULL, Text, L"Recording Stopped", MB_ICONERROR);
			}
		}
		else if (WriteFailed)
		{
			NoteRecordingProblem();
			Tray__SetProblem(L"recording ended early");
			WCHAR Text[1024];
			StrFormat(Text,
				L"The recording was stopped because the file could not be written. "
				L"This usually means the disk is full or the output folder is no longer available.\n\n"
				L"Your recording has been kept here:\n\n%ls\n\n%ls",
				gRecordingTempPath,
				Finalized
					? L"You can rename this file yourself; it is a complete recording."
					: (OutputUsesFragmentedContainer()
						? L"It plays up to the point where it stopped."
						: L"The file is unfinished and will not play until it is repaired."));
			CamStudio_ShowMessage(Text, L"Recording Not Saved", MB_ICONERROR);
			StrCpyW(gRecordingPath, gRecordingTempPath);
		}
		else if (!Finalized)
		{
			NoteRecordingProblem();
			Tray__SetProblem(L"recording ended early");
			WCHAR Text[1024];
			StrFormat(Text,
				L"The recording could not be finished, so the unfinished file has been kept:\n\n%ls\n\n"
				L"This usually means the disk is full or the output folder is no longer writable. %ls",
				gRecordingTempPath,
				OutputUsesFragmentedContainer()
					? L"It plays up to the point where it stopped."
					: L"The file will not play until it is repaired.");
			CamStudio_ShowMessage(Text, L"Recording Not Saved", MB_ICONERROR);
			StrCpyW(gRecordingPath, gRecordingTempPath);
		}
		else
		{
			NoteRecordingProblem();
			WCHAR Text[1024];
			StrFormat(Text,
				L"The recording was saved but could not be given its final name. It remains here:\n\n%ls\n\n"
				L"You can rename this file yourself; it is a complete recording.",
				gRecordingTempPath);
			CamStudio_ShowMessage(Text, L"Recording Saved With a Temporary Name", MB_ICONWARNING);
			StrCpyW(gRecordingPath, gRecordingTempPath);
		}
		gRecordingTempPath[0] = 0;
	}
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(L"stop.rename_done");
#endif
	if (gConfig.OpenFolder && gRecordingPath[0])
	{
		ShowFileInFolder(gRecordingPath);
	}

	if (SavedWithFinalName)
	{
		BOOL StoppedEarly = WriteFailed ||
			InterlockedCompareExchange(&gRecordingEncoderStalled, 0, 0) != 0;
		Recording__FillResult(&gRecordingResult, StoppedEarly);
		BOOL ManifestWritten = Recording__WriteManifest(&gRecordingResult);
		if (!ManifestWritten)
		{
			Recording__WarnManifestFailure(&gRecordingResult);
		}
		if (!gCliOneShot && !StoppedEarly)
		{
			Cloud__SetLatestRecording(&gRecordingResult);
		}
		// Interactive normal saves only. A CLI one-shot gets the manifest and
		// exits; an app shutdown or an early stop keeps the existing warnings.
		if (!gCliOneShot && !gAppClosing && !StoppedEarly)
		{
			Recording__ShowSummary(&gRecordingResult, ManifestWritten);
		}
	}

	if (gPreflightTestActive)
	{
		Preflight_TestFinished();
	}

	SetWindowPos(gWindow, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE);
	SetWindowLongW(gWindow, GWL_EXSTYLE, 0);

	UpdateTrayIcon(GetCurrentTrayIcon());
	UpdateRecordingTrayTitle();
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	DeleteStopTrace();
#endif

	// A wedged encoder cannot be reused: its worker still owns the writer and
	// everything the finalize would release. Leave it for process exit.
	if (EncoderTimedOut || gCliOneShot)
	{
		PostMessageW(gWindow, WM_CLOSE, 0, 0);
	}
}

static ID3D11Device* CreateDevice(void)
{
	IDXGIAdapter* Adapter = NULL;

	if (gConfig.HardwareEncoder)
	{
		IDXGIFactory* Factory;
		if (SUCCEEDED(CreateDXGIFactory(&IID_IDXGIFactory, (void**)&Factory)))
		{
			IDXGIFactory6* Factory6;
			if (SUCCEEDED(IDXGIFactory_QueryInterface(Factory, &IID_IDXGIFactory6, (void**)&Factory6)))
			{
				DXGI_GPU_PREFERENCE Preference = gConfig.HardwarePreferIntegrated ? DXGI_GPU_PREFERENCE_MINIMUM_POWER : DXGI_GPU_PREFERENCE_HIGH_PERFORMANCE;
				if (FAILED(IDXGIFactory6_EnumAdapterByGpuPreference(Factory6, 0, Preference, &IID_IDXGIAdapter, &Adapter)))
				{
					// just to be safe
					Adapter = NULL;
				}
				IDXGIFactory6_Release(Factory6);
			}
			IDXGIFactory_Release(Factory);
		}
	}

	ID3D11Device* Device;

	UINT flags = 0;
#ifndef NDEBUG
	flags |= D3D11_CREATE_DEVICE_DEBUG;
#endif
	// if adapter is selected then driver type must be unknown
	D3D_DRIVER_TYPE Driver = Adapter ? D3D_DRIVER_TYPE_UNKNOWN : D3D_DRIVER_TYPE_HARDWARE;
	if (FAILED(D3D11CreateDevice(Adapter, Driver, NULL, flags, (D3D_FEATURE_LEVEL[]) { D3D_FEATURE_LEVEL_11_0 }, 1, D3D11_SDK_VERSION, &Device, NULL, NULL)))
	{
		ShowNotification(L"Cannot to create D3D11 device!", L"Error", NIIF_ERROR);
		Device = NULL;
	}
	if (Adapter)
	{
		IDXGIAdapter_Release(Adapter);
	}

	if (flags & D3D11_CREATE_DEVICE_DEBUG)
	{
		ID3D11InfoQueue* Info;
		if (SUCCEEDED(ID3D11Device_QueryInterface(Device, &IID_ID3D11InfoQueue, &Info)))
		{
			ID3D11InfoQueue_SetBreakOnSeverity(Info, D3D11_MESSAGE_SEVERITY_CORRUPTION, TRUE);
			ID3D11InfoQueue_SetBreakOnSeverity(Info, D3D11_MESSAGE_SEVERITY_ERROR, TRUE);
			ID3D11InfoQueue_Release(Info);
		}
	}

	return Device;
}

static void CaptureWindowHandle(HWND Window)
{
	if (Window == NULL)
	{
		ShowNotification(L"No window is selected!", L"Cannot Start Recording", NIIF_WARNING);
		return;
	}

	// figure out who is owner of child window if somehow child window is selected (happens for fancy winamp skins)
	HWND Parent = GetParent(Window);
	while (Parent != NULL)
	{
		Window = Parent;
		Parent = GetParent(Window);
	}

	DWORD Affinity;
	BOOL Success = GetWindowDisplayAffinity(Window, &Affinity);
	Assert(Success);

	if (Affinity != WDA_NONE)
	{
		ShowNotification(L"Window is excluded from capture!", L"Cannot Start Recording", NIIF_WARNING);
		return;
	}

	LONG ExStyle = GetWindowLongW(Window, GWL_EXSTYLE);
	if (ExStyle & WS_EX_TOOLWINDOW)
	{
		ShowNotification(L"Cannot capture toolbar window!", L"Cannot Start Recording", NIIF_WARNING);
		return;
	}

	// The recorded monitor is the one holding the largest part of the window,
	// not the tray window's monitor.
	gRecordingMonitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONEAREST);
	if (gRecordingMonitor == NULL)
	{
		gRecordingMonitor = MonitorFromPoint((POINT){ 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
	}
	Hud_Show(gRecordingMonitor);

	ID3D11Device* Device = CreateDevice();
	if (!Device)
	{
		Hud_Close();
		return;
	}

	if (!ScreenCapture_CreateForWindow(&gCapture, Device, Window, gConfig.OnlyClientArea, !gConfig.KeepRoundedWindowCorners))
	{
		ID3D11Device_Release(Device);
		Hud_Close();
		ShowNotification(L"Cannot record selected window!", L"Error", NIIF_WARNING);
		return;
	}

	StartRecording(Device, Window);
}

static void CaptureWindow(void)
{
	CaptureWindowHandle(GetForegroundWindow());
}

static void CaptureMonitorHandle(HMONITOR Monitor)
{
	if (Monitor == NULL)
	{
		ShowNotification(L"Unknown monitor!", L"Cannot Start Recording", NIIF_WARNING);
		return;
	}

	gRecordingMonitor = Monitor;
	Hud_Show(gRecordingMonitor);

	ID3D11Device* Device = CreateDevice();
	if (!Device)
	{
		Hud_Close();
		return;
	}

	if (!ScreenCapture_CreateForMonitor(&gCapture, Device, Monitor, NULL))
	{
		Hud_Close();
		ShowNotification(L"Cannot record selected monitor!", L"Error", NIIF_WARNING);
		return;
	}

	StartRecording(Device, NULL);
}

static void CaptureMonitor(void)
{
	POINT Mouse;
	GetCursorPos(&Mouse);
	CaptureMonitorHandle(MonitorFromPoint(Mouse, MONITOR_DEFAULTTONULL));
}

// Start a region capture from a stored monitor-relative rectangle. The panel
// uses this so the region it previewed is the region Start records.
static void CaptureRegionTarget(HMONITOR Monitor, const RECT* Rect)
{
	if (Monitor == NULL || Rect == NULL || Rect->right <= Rect->left || Rect->bottom <= Rect->top)
	{
		ShowNotification(L"The selected region is empty. Choose the region again.", L"Cannot Start Recording", NIIF_WARNING);
		return;
	}

	gRecordingMonitor = Monitor;
	Hud_Show(gRecordingMonitor);

	ID3D11Device* Device = CreateDevice();
	if (!Device)
	{
		Hud_Close();
		return;
	}

	if (!ScreenCapture_CreateForMonitor(&gCapture, Device, Monitor, Rect))
	{
		Hud_Close();
		ShowNotification(L"Cannot record monitor!", L"Error", NIIF_WARNING);
		return;
	}

	StartRecording(Device, NULL);
}

static void CaptureRegionInit(void)
{
	POINT Mouse;
	GetCursorPos(&Mouse);

	HMONITOR Monitor = MonitorFromPoint(Mouse, MONITOR_DEFAULTTONULL);
	if (Monitor == NULL)
	{
		ShowNotification(L"Unknown monitor!", L"Cannot Start Recording", NIIF_WARNING);
		return;
	}

	MONITORINFOEXW Info = { .cbSize = sizeof(Info) };
	GetMonitorInfoW(Monitor, (LPMONITORINFO)&Info);

	HDC DeviceContext = CreateDCW(L"DISPLAY", Info.szDevice, NULL, NULL);
	if (DeviceContext == NULL)
	{
		ShowNotification(L"Error getting HDC of monitor!", L"Cannot Start Recording", NIIF_WARNING);
		return;
	}

	DWORD Width = Info.rcMonitor.right - Info.rcMonitor.left;
	DWORD Height = Info.rcMonitor.bottom - Info.rcMonitor.top;

	// capture image from desktop

	HDC MemoryContext = CreateCompatibleDC(DeviceContext);
	Assert(MemoryContext);

	HBITMAP MemoryBitmap = CreateCompatibleBitmap(DeviceContext, Width, Height);
	Assert(MemoryBitmap);

	SelectObject(MemoryContext, MemoryBitmap);
	BitBlt(MemoryContext, 0, 0, Width, Height, DeviceContext, 0, 0, SRCCOPY);

	// prepare darkened image by doing alpha blend

	HDC MemoryDarkContext = CreateCompatibleDC(DeviceContext);
	Assert(MemoryDarkContext);

	HBITMAP MemoryDarkBitmap = CreateCompatibleBitmap(DeviceContext, Width, Height);
	Assert(MemoryDarkBitmap);

	BLENDFUNCTION Blend =
	{
		.BlendOp = AC_SRC_OVER,
		.SourceConstantAlpha = 0x40,
	};

	SelectObject(MemoryDarkContext, MemoryDarkBitmap);
	AlphaBlend(MemoryDarkContext, 0, 0, Width, Height, MemoryContext, 0, 0, Width, Height, Blend);

	// done

	DeleteDC(DeviceContext);

	gRectMonitor = Monitor;
	gRectContext = MemoryContext;
	gRectDarkContext = MemoryDarkContext;
	gRectBitmap = MemoryBitmap;
	gRectDarkBitmap = MemoryDarkBitmap;
	gRectWidth = Width;
	gRectHeight = Height;
	gRectSelected = FALSE;
	gRectResize = CAMSTUDIO_RESIZE_NONE;
	gRectSetSize[0] = gRectSetSize[1] = 0;
	gRectSetSizeClick = FALSE;

	SetCursor(gCursorResize[CAMSTUDIO_RESIZE_NONE]);
	SetWindowPos(gWindow, HWND_TOPMOST, Info.rcMonitor.left, Info.rcMonitor.top, Width, Height, SWP_SHOWWINDOW);
	SetForegroundWindow(gWindow);
	InvalidateRect(gWindow, NULL, FALSE);
}

static void CaptureRegionRelease(void)
{
	SetWindowPos(gWindow, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE);
	SetWindowLongW(gWindow, GWL_EXSTYLE, 0);

	if (gRectContext)
	{
		DeleteDC(gRectContext);
		gRectContext = NULL;

		DeleteObject(gRectBitmap);
		gRectBitmap = NULL;

		DeleteDC(gRectDarkContext);
		gRectDarkContext = NULL;

		DeleteObject(gRectDarkBitmap);
		gRectDarkBitmap = NULL;
	}
}

static void CaptureRegionDone(void)
{
	SetCursor(gCursorArrow);
	ReleaseCapture();

	CaptureRegionRelease();
}

static void CaptureRegion(void)
{
	CaptureRegionDone();

	MONITORINFO Info = { .cbSize = sizeof(Info) };
	GetMonitorInfoW(gRectMonitor, &Info);

	RECT Rect =
	{
		.left   = gRectSelection[0].x,
		.right  = gRectSelection[1].x,
		.top    = gRectSelection[0].y,
		.bottom = gRectSelection[1].y,
	};

	LONG ExStyle = WS_EX_LAYERED | WS_EX_TRANSPARENT;
	SetWindowLongW(gWindow, GWL_EXSTYLE, ExStyle);
	SetLayeredWindowAttributes(gWindow, RGB(255, 0, 255), 0, LWA_COLORKEY);

	gRecordingMonitor = gRectMonitor;
	Hud_Show(gRecordingMonitor);

	ID3D11Device* Device = CreateDevice();
	if (!Device)
	{
		Hud_Close();
		CaptureRegionRelease();
		return;
	}

	if (!ScreenCapture_CreateForMonitor(&gCapture, Device, gRectMonitor, &Rect))
	{
		Hud_Close();
		ShowNotification(L"Cannot record monitor!", L"Error", NIIF_WARNING);
		CaptureRegionRelease();
		return;
	}

	StartRecording(Device, NULL);

	if (gRecording)
	{
		int X = Info.rcMonitor.left + Rect.left - (CAMSTUDIO_RECT_BORDER + 1);
		int Y = Info.rcMonitor.top + Rect.top - (CAMSTUDIO_RECT_BORDER + 1);
		int W = Rect.right - Rect.left + 2 * (CAMSTUDIO_RECT_BORDER + 1);
		int H = Rect.bottom - Rect.top + 2 * (CAMSTUDIO_RECT_BORDER + 1);
		SetWindowPos(gWindow, HWND_TOPMOST, X, Y, W, H, SWP_SHOWWINDOW);
		InvalidateRect(gWindow, NULL, FALSE);
	}
	else
	{
		Tray__SetProblem(L"recording did not start");
		CaptureRegionRelease();
	}
}

// --- C1 pre-flight check panel ------------------------------------------------

static int Preflight__Scale(HWND Window, int Value)
{
	return MulDiv(Value, (int)Recording__GetWindowDpi(Window), 96);
}

static void Preflight__CreateFont(HWND Window)
{
	if (gPreflightFont != NULL)
	{
		DeleteObject(gPreflightFont);
		gPreflightFont = NULL;
	}

	int Dpi = (int)Recording__GetWindowDpi(Window);
	gPreflightFont = CreateFontW(-MulDiv(12, Dpi, 96), 0, 0, 0, FW_NORMAL,
		FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		CLEARTYPE_QUALITY, DEFAULT_PITCH, CAMSTUDIO_UI_FONT);
}

static HWND Preflight__Control(HWND Window, LPCWSTR Class, LPCWSTR Text, DWORD Style,
	int Id, int X, int Y, int Width, int Height)
{
	HWND Control = CreateWindowExW(0, Class, Text, WS_CHILD | WS_VISIBLE | Style,
		X, Y, max(0, Width), max(0, Height), Window, (HMENU)(INT_PTR)Id,
		GetModuleHandleW(NULL), NULL);
	if (Control != NULL && gPreflightFont != NULL)
	{
		SendMessageW(Control, WM_SETFONT, (WPARAM)gPreflightFont, TRUE);
	}
	return Control;
}

static int Preflight__TextHeight(HWND Window, LPCWSTR Text, int Width)
{
	if (Text == NULL || Text[0] == 0 || Width <= 0)
	{
		return 0;
	}

	HDC Dc = GetDC(Window);
	if (Dc == NULL)
	{
		return 0;
	}

	HGDIOBJ OldFont = NULL;
	if (gPreflightFont != NULL)
	{
		OldFont = SelectObject(Dc, gPreflightFont);
	}

	RECT Rect = { 0, 0, Width, 0 };
	DrawTextW(Dc, Text, -1, &Rect, DT_CALCRECT | DT_LEFT | DT_NOPREFIX | DT_WORDBREAK | DT_EXPANDTABS);

	if (OldFont != NULL)
	{
		SelectObject(Dc, OldFont);
	}
	ReleaseDC(Window, Dc);

	return Rect.bottom - Rect.top;
}

static void Preflight__SetControlText(HWND Window, int Id, LPCWSTR Text)
{
	HWND Control = GetDlgItem(Window, Id);
	if (Control != NULL)
	{
		SetWindowTextW(Control, Text != NULL ? Text : L"");
	}
}

static BOOL CALLBACK Preflight__EnumMonitorProc(HMONITOR Monitor, HDC Dc, LPRECT Rect, LPARAM Param)
{
	UNREFERENCED_PARAMETER(Dc);
	UNREFERENCED_PARAMETER(Rect);
	UNREFERENCED_PARAMETER(Param);

	if (gPreflightMonitorCount >= PREFLIGHT_MAX_MONITORS)
	{
		return FALSE;
	}

	MONITORINFOEXW Info = { .cbSize = sizeof(Info) };
	if (!GetMonitorInfoW(Monitor, (LPMONITORINFO)&Info))
	{
		return TRUE;
	}

	PreflightMonitorInfo* Item = &gPreflightMonitors[gPreflightMonitorCount];
	ZeroMemory(Item, sizeof(*Item));
	Item->Handle = Monitor;
	Item->Rect = Info.rcMonitor;
	Item->Primary = (Info.dwFlags & MONITORINFOF_PRIMARY) != 0;
	StrFormat(Item->Label, L"Monitor %d%ls",
		gPreflightMonitorCount + 1,
		Item->Primary ? L" (primary)" : L"");
	gPreflightMonitorCount++;
	return TRUE;
}

static BOOL CALLBACK Preflight__EnumWindowProc(HWND Window, LPARAM Param)
{
	UNREFERENCED_PARAMETER(Param);

	if (gPreflightWindowCount >= PREFLIGHT_MAX_WINDOWS)
	{
		return FALSE;
	}
	if (!IsWindowVisible(Window) || IsIconic(Window) || GetWindowTextLengthW(Window) == 0)
	{
		return TRUE;
	}

	LONG ExStyle = GetWindowLongW(Window, GWL_EXSTYLE);
	if (ExStyle & WS_EX_TOOLWINDOW)
	{
		return TRUE;
	}

	DWORD ProcessId = 0;
	GetWindowThreadProcessId(Window, &ProcessId);
	if (ProcessId == 0 || ProcessId == GetCurrentProcessId())
	{
		return TRUE;
	}

	DWORD Affinity = WDA_NONE;
	if (GetWindowDisplayAffinity(Window, &Affinity) && Affinity != WDA_NONE)
	{
		return TRUE;
	}

	BOOL Cloaked = FALSE;
	if (SUCCEEDED(DwmGetWindowAttribute(Window, DWMWA_CLOAKED, &Cloaked, sizeof(Cloaked))) && Cloaked)
	{
		return TRUE;
	}

	RECT Rect;
	if (!GetWindowRect(Window, &Rect) || Rect.right <= Rect.left || Rect.bottom <= Rect.top)
	{
		return TRUE;
	}

	WCHAR Title[200];
	Title[0] = 0;
	GetWindowTextW(Window, Title, _countof(Title));
	if (Title[0] == 0)
	{
		return TRUE;
	}

	WCHAR ProcessPath[MAX_PATH];
	ProcessPath[0] = 0;
	HANDLE Process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, ProcessId);
	if (Process != NULL)
	{
		DWORD Size = _countof(ProcessPath);
		if (!QueryFullProcessImageNameW(Process, 0, ProcessPath, &Size))
		{
			ProcessPath[0] = 0;
		}
		CloseHandle(Process);
	}

	PreflightWindowInfo* Item = &gPreflightWindows[gPreflightWindowCount];
	ZeroMemory(Item, sizeof(*Item));
	Item->Handle = Window;
	if (ProcessPath[0] != 0)
	{
		StrFormat(Item->Label, L"%ls  (%ls)", Title, PathFindFileNameW(ProcessPath));
	}
	else
	{
		StrCpyNW(Item->Label, Title, _countof(Item->Label));
	}
	gPreflightWindowCount++;
	return TRUE;
}

static void Preflight__EnumerateTargets(void)
{
	gPreflightMonitorCount = 0;
	gPreflightWindowCount = 0;
	EnumDisplayMonitors(NULL, NULL, Preflight__EnumMonitorProc, 0);
	EnumWindows(Preflight__EnumWindowProc, 0);
}

static int Preflight__MonitorIndex(HMONITOR Monitor)
{
	for (int Index = 0; Index < gPreflightMonitorCount; Index++)
	{
		if (gPreflightMonitors[Index].Handle == Monitor)
		{
			return Index;
		}
	}
	return -1;
}

static int Preflight__WindowIndex(HWND Window)
{
	for (int Index = 0; Index < gPreflightWindowCount; Index++)
	{
		if (gPreflightWindows[Index].Handle == Window)
		{
			return Index;
		}
	}
	return -1;
}

static LPCWSTR Preflight__MonitorLabel(HMONITOR Monitor)
{
	int Index = Preflight__MonitorIndex(Monitor);
	return Index >= 0 ? gPreflightMonitors[Index].Label : L"Unknown monitor";
}

static LPCWSTR Preflight__WindowLabel(HWND Window)
{
	int Index = Preflight__WindowIndex(Window);
	return Index >= 0 ? gPreflightWindows[Index].Label : L"Unknown window";
}

static int Preflight__ModeFromCombo(HWND Window)
{
	HWND Combo = GetDlgItem(Window, ID_PREFLIGHT_MODE);
	LRESULT Index = Combo != NULL ? SendMessageW(Combo, CB_GETCURSEL, 0, 0) : CB_ERR;
	if (Index == CB_ERR)
	{
		return HOT_RECORD_MONITOR;
	}
	LRESULT Data = SendMessageW(Combo, CB_GETITEMDATA, (WPARAM)Index, 0);
	return Data == CB_ERR ? HOT_RECORD_MONITOR : (int)Data;
}

static void Preflight__SetModeCombo(HWND Window, int Mode)
{
	HWND Combo = GetDlgItem(Window, ID_PREFLIGHT_MODE);
	if (Combo == NULL)
	{
		return;
	}

	SendMessageW(Combo, CB_RESETCONTENT, 0, 0);
	int MonitorIndex = (int)SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)L"Monitor");
	SendMessageW(Combo, CB_SETITEMDATA, (WPARAM)MonitorIndex, HOT_RECORD_MONITOR);
	int WindowIndex = (int)SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)L"Window");
	SendMessageW(Combo, CB_SETITEMDATA, (WPARAM)WindowIndex, HOT_RECORD_WINDOW);
	int RegionIndex = (int)SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)L"Region");
	SendMessageW(Combo, CB_SETITEMDATA, (WPARAM)RegionIndex, HOT_RECORD_REGION);

	LRESULT Select = MonitorIndex;
	if (Mode == HOT_RECORD_WINDOW) Select = WindowIndex;
	else if (Mode == HOT_RECORD_REGION) Select = RegionIndex;
	SendMessageW(Combo, CB_SETCURSEL, (WPARAM)Select, 0);
}

static void Preflight__PopulateTargetCombo(HWND Window)
{
	HWND Combo = GetDlgItem(Window, ID_PREFLIGHT_TARGET);
	if (Combo == NULL)
	{
		return;
	}

	SendMessageW(Combo, CB_RESETCONTENT, 0, 0);
	int Selected = 0;
	if (gPreflightMode == HOT_RECORD_MONITOR)
	{
		for (int Index = 0; Index < gPreflightMonitorCount; Index++)
		{
			int Item = (int)SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)gPreflightMonitors[Index].Label);
			SendMessageW(Combo, CB_SETITEMDATA, (WPARAM)Item, (LPARAM)Index);
			if (gPreflightMonitors[Index].Handle == gPreflightMonitor) Selected = Item;
		}
	}
	else if (gPreflightMode == HOT_RECORD_WINDOW)
	{
		for (int Index = 0; Index < gPreflightWindowCount; Index++)
		{
			int Item = (int)SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)gPreflightWindows[Index].Label);
			SendMessageW(Combo, CB_SETITEMDATA, (WPARAM)Item, (LPARAM)Index);
			if (gPreflightWindows[Index].Handle == gPreflightTargetWindow) Selected = Item;
		}
	}

	if (gPreflightMode == HOT_RECORD_REGION)
	{
		SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)(gPreflightRegionSelected ? L"Region selected (see preview)" : L"No region selected"));
		SendMessageW(Combo, CB_SETITEMDATA, 0, 0);
		Selected = 0;
	}

	if (SendMessageW(Combo, CB_GETCOUNT, 0, 0) == 0)
	{
		SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)L"No targets found");
		Selected = 0;
	}
	SendMessageW(Combo, CB_SETCURSEL, (WPARAM)Selected, 0);
	EnableWindow(Combo, gPreflightMode != HOT_RECORD_REGION);
	EnableWindow(GetDlgItem(Window, ID_PREFLIGHT_REGION), TRUE);
}

static void Preflight__SelectDefaultTarget(HWND Window)
{
	if (gPreflightMode == HOT_RECORD_MONITOR)
	{
		if (gPreflightMonitor == NULL || Preflight__MonitorIndex(gPreflightMonitor) < 0)
		{
			POINT Cursor;
			GetCursorPos(&Cursor);
			gPreflightMonitor = MonitorFromPoint(Cursor, MONITOR_DEFAULTTOPRIMARY);
			if (Preflight__MonitorIndex(gPreflightMonitor) < 0 && gPreflightMonitorCount > 0)
			{
				gPreflightMonitor = gPreflightMonitors[0].Handle;
			}
		}
	}
	else if (gPreflightMode == HOT_RECORD_WINDOW)
	{
		if (gPreflightTargetWindow == NULL || Preflight__WindowIndex(gPreflightTargetWindow) < 0)
		{
			HWND Foreground = GetForegroundWindow();
			gPreflightTargetWindow = Preflight__WindowIndex(Foreground) >= 0 ? Foreground : NULL;
			if (gPreflightTargetWindow == NULL && gPreflightWindowCount > 0)
			{
				gPreflightTargetWindow = gPreflightWindows[0].Handle;
			}
		}
	}
	else if (gPreflightRegionSelected && Preflight__MonitorIndex(gPreflightMonitor) < 0)
	{
		gPreflightRegionSelected = FALSE;
	}

	Preflight__PopulateTargetCombo(Window);
}

static void Preflight__SyncTargetFromSelection(HWND Window)
{
	HWND Combo = GetDlgItem(Window, ID_PREFLIGHT_TARGET);
	if (Combo == NULL)
	{
		return;
	}
	LRESULT Index = SendMessageW(Combo, CB_GETCURSEL, 0, 0);
	if (Index == CB_ERR)
	{
		return;
	}
	LRESULT Data = SendMessageW(Combo, CB_GETITEMDATA, (WPARAM)Index, 0);
	if (Data == CB_ERR)
	{
		return;
	}
	int Target = (int)Data;
	if (gPreflightMode == HOT_RECORD_MONITOR && Target >= 0 && Target < gPreflightMonitorCount)
	{
		gPreflightMonitor = gPreflightMonitors[Target].Handle;
	}
	else if (gPreflightMode == HOT_RECORD_WINDOW && Target >= 0 && Target < gPreflightWindowCount)
	{
		gPreflightTargetWindow = gPreflightWindows[Target].Handle;
	}
}

static void Preflight__TargetInputSize(DWORD* Width, DWORD* Height)
{
	*Width = 0;
	*Height = 0;

	if (gPreflightMode == HOT_RECORD_MONITOR && gPreflightMonitor != NULL)
	{
		MONITORINFO Info = { .cbSize = sizeof(Info) };
		if (GetMonitorInfoW(gPreflightMonitor, &Info))
		{
			*Width = Info.rcMonitor.right - Info.rcMonitor.left;
			*Height = Info.rcMonitor.bottom - Info.rcMonitor.top;
		}
	}
	else if (gPreflightMode == HOT_RECORD_REGION && gPreflightRegionSelected)
	{
		*Width = gPreflightRegion.right - gPreflightRegion.left;
		*Height = gPreflightRegion.bottom - gPreflightRegion.top;
	}
	else if (gPreflightMode == HOT_RECORD_WINDOW && gPreflightTargetWindow != NULL)
	{
		RECT Rect = { 0 };
		if (gConfig.OnlyClientArea)
		{
			GetClientRect(gPreflightTargetWindow, &Rect);
		}
		else if (FAILED(DwmGetWindowAttribute(gPreflightTargetWindow, DWMWA_EXTENDED_FRAME_BOUNDS, &Rect, sizeof(Rect))))
		{
			GetWindowRect(gPreflightTargetWindow, &Rect);
		}
		*Width = Rect.right - Rect.left;
		*Height = Rect.bottom - Rect.top;
	}
}

static void Preflight__TargetDetail(WCHAR* Out, size_t Count)
{
	if (gPreflightMode == HOT_RECORD_MONITOR && gPreflightMonitor != NULL)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"Target: %ls\nWhole-monitor capture.", Preflight__MonitorLabel(gPreflightMonitor));
	}
	else if (gPreflightMode == HOT_RECORD_WINDOW && gPreflightTargetWindow != NULL)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"Target: %ls\nWindow capture.", Preflight__WindowLabel(gPreflightTargetWindow));
	}
	else if (gPreflightMode == HOT_RECORD_REGION && gPreflightRegionSelected)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"Target: region %ldx%ld on %ls.",
			gPreflightRegion.right - gPreflightRegion.left,
			gPreflightRegion.bottom - gPreflightRegion.top,
			Preflight__MonitorLabel(gPreflightMonitor));
	}
	else if (gPreflightMode == HOT_RECORD_REGION)
	{
		StrCpyW(Out, L"Target: no region selected yet.\nChoose Select region, drag the area, then press Enter.");
	}
	else
	{
		StrCpyW(Out, L"Target: not selected.");
	}
}

static void Preflight__FreePreview(void)
{
	if (gPreflightPreviewBitmap != NULL)
	{
		DeleteObject(gPreflightPreviewBitmap);
		gPreflightPreviewBitmap = NULL;
	}
	gPreflightPreviewWidth = 0;
	gPreflightPreviewHeight = 0;
	gPreflightPreviewHasHighlight = FALSE;
}

static HBITMAP Preflight__CreateDib(HDC* OutDc, int Width, int Height)
{
	if (Width <= 0 || Height <= 0)
	{
		return NULL;
	}

	BITMAPINFO Info = { 0 };
	Info.bmiHeader.biSize = sizeof(Info.bmiHeader);
	Info.bmiHeader.biWidth = Width;
	Info.bmiHeader.biHeight = -Height;
	Info.bmiHeader.biPlanes = 1;
	Info.bmiHeader.biBitCount = 32;
	Info.bmiHeader.biCompression = BI_RGB;

	void* Bits = NULL;
	HBITMAP Bitmap = CreateDIBSection(NULL, &Info, DIB_RGB_COLORS, &Bits, NULL, 0);
	if (Bitmap == NULL)
	{
		return NULL;
	}

	HDC Dc = CreateCompatibleDC(NULL);
	if (Dc == NULL)
	{
		DeleteObject(Bitmap);
		return NULL;
	}
	SelectObject(Dc, Bitmap);
	*OutDc = Dc;
	return Bitmap;
}

static void Preflight__CapturePreview(HWND Window)
{
	BOOL WasVisible = IsWindowVisible(Window) != FALSE;
	HWND Focus = GetFocus();
	Preflight__FreePreview();

	// BitBlt would include this panel when the target is its own monitor. Hide
	// for the instant of the still capture, then restore focus.
	if (WasVisible && (gPreflightMode == HOT_RECORD_MONITOR || gPreflightMode == HOT_RECORD_REGION))
	{
		ShowWindow(Window, SW_HIDE);
		DwmFlush();
	}

	if ((gPreflightMode == HOT_RECORD_MONITOR || gPreflightMode == HOT_RECORD_REGION) && gPreflightMonitor != NULL)
	{
		MONITORINFOEXW Info = { .cbSize = sizeof(Info) };
		if (GetMonitorInfoW(gPreflightMonitor, (LPMONITORINFO)&Info))
		{
			int Width = Info.rcMonitor.right - Info.rcMonitor.left;
			int Height = Info.rcMonitor.bottom - Info.rcMonitor.top;
			HDC Dc = NULL;
			HBITMAP Bitmap = Preflight__CreateDib(&Dc, Width, Height);
			if (Bitmap != NULL)
			{
				HDC Screen = CreateDCW(L"DISPLAY", Info.szDevice, NULL, NULL);
				BOOL Captured = FALSE;
				if (Screen != NULL)
				{
					Captured = BitBlt(Dc, 0, 0, Width, Height, Screen, 0, 0, SRCCOPY);
					DeleteDC(Screen);
				}
				DeleteDC(Dc);
				if (Captured)
				{
					gPreflightPreviewBitmap = Bitmap;
					gPreflightPreviewWidth = Width;
					gPreflightPreviewHeight = Height;
					if (gPreflightMode == HOT_RECORD_REGION && gPreflightRegionSelected)
					{
						gPreflightPreviewHighlight = gPreflightRegion;
						gPreflightPreviewHasHighlight = TRUE;
					}
				}
				else
				{
					DeleteObject(Bitmap);
				}
			}
		}
	}
	else if (gPreflightMode == HOT_RECORD_WINDOW && gPreflightTargetWindow != NULL &&
		IsWindow(gPreflightTargetWindow) && !IsHungAppWindow(gPreflightTargetWindow))
	{
		RECT Rect = { 0 };
		if (FAILED(DwmGetWindowAttribute(gPreflightTargetWindow, DWMWA_EXTENDED_FRAME_BOUNDS, &Rect, sizeof(Rect))))
		{
			GetWindowRect(gPreflightTargetWindow, &Rect);
		}
		int Width = Rect.right - Rect.left;
		int Height = Rect.bottom - Rect.top;
		HDC Dc = NULL;
		HBITMAP Bitmap = Preflight__CreateDib(&Dc, Width, Height);
		if (Bitmap != NULL)
		{
			BOOL Captured = PrintWindow(gPreflightTargetWindow, Dc, PW_RENDERFULLCONTENT);
			if (!Captured)
			{
				HDC Screen = GetDC(NULL);
				if (Screen != NULL)
				{
					Captured = BitBlt(Dc, 0, 0, Width, Height, Screen, Rect.left, Rect.top, SRCCOPY);
					ReleaseDC(NULL, Screen);
				}
			}
			DeleteDC(Dc);
			if (Captured)
			{
				gPreflightPreviewBitmap = Bitmap;
				gPreflightPreviewWidth = Width;
				gPreflightPreviewHeight = Height;
			}
			else
			{
				DeleteObject(Bitmap);
			}
		}
	}

	if (WasVisible && (gPreflightMode == HOT_RECORD_MONITOR || gPreflightMode == HOT_RECORD_REGION))
	{
		ShowWindow(Window, SW_SHOWNA);
		if (Focus != NULL)
		{
			SetFocus(Focus);
		}
	}

	InvalidateRect(GetDlgItem(Window, ID_PREFLIGHT_PREVIEW), NULL, FALSE);
}

static void Preflight__DrawPreview(HWND Window, const DRAWITEMSTRUCT* Draw)
{
	RECT Client;
	GetClientRect(Draw->hwndItem, &Client);
	FillRect(Draw->hDC, &Client, GetSysColorBrush(COLOR_WINDOW));

	if (gPreflightPreviewBitmap != NULL && gPreflightPreviewWidth > 0 && gPreflightPreviewHeight > 0)
	{
		int ClientWidth = Client.right - Client.left;
		int ClientHeight = Client.bottom - Client.top;
		int ScaleWidth = ClientWidth;
		int ScaleHeight = ScaleWidth * gPreflightPreviewHeight / gPreflightPreviewWidth;
		if (ScaleHeight > ClientHeight)
		{
			ScaleHeight = ClientHeight;
			ScaleWidth = ScaleHeight * gPreflightPreviewWidth / gPreflightPreviewHeight;
		}
		int X = (ClientWidth - ScaleWidth) / 2;
		int Y = (ClientHeight - ScaleHeight) / 2;

		HDC Mem = CreateCompatibleDC(Draw->hDC);
		if (Mem != NULL)
		{
			HGDIOBJ Old = SelectObject(Mem, gPreflightPreviewBitmap);
			SetStretchBltMode(Draw->hDC, HALFTONE);
			SetBrushOrgEx(Draw->hDC, 0, 0, NULL);
			StretchBlt(Draw->hDC, X, Y, ScaleWidth, ScaleHeight, Mem, 0, 0,
				gPreflightPreviewWidth, gPreflightPreviewHeight, SRCCOPY);
			SelectObject(Mem, Old);
			DeleteDC(Mem);
		}

		if (gPreflightPreviewHasHighlight)
		{
			int Left = X + MulDiv(gPreflightPreviewHighlight.left, ScaleWidth, gPreflightPreviewWidth);
			int Top = Y + MulDiv(gPreflightPreviewHighlight.top, ScaleHeight, gPreflightPreviewHeight);
			int Right = X + MulDiv(gPreflightPreviewHighlight.right, ScaleWidth, gPreflightPreviewWidth);
			int Bottom = Y + MulDiv(gPreflightPreviewHighlight.bottom, ScaleHeight, gPreflightPreviewHeight);
			HPEN Pen = CreatePen(PS_SOLID, max(1, Preflight__Scale(Window, 2)), RGB(220, 40, 40));
			HGDIOBJ OldPen = SelectObject(Draw->hDC, Pen);
			HGDIOBJ OldBrush = SelectObject(Draw->hDC, GetStockObject(NULL_BRUSH));
			Rectangle(Draw->hDC, Left, Top, Right, Bottom);
			SelectObject(Draw->hDC, OldBrush);
			SelectObject(Draw->hDC, OldPen);
			DeleteObject(Pen);
		}
	}
	else
	{
		SetBkMode(Draw->hDC, TRANSPARENT);
		SetTextColor(Draw->hDC, GetSysColor(COLOR_GRAYTEXT));
		DrawTextW(Draw->hDC, L"Preview unavailable", -1, &Client,
			DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
	}

	FrameRect(Draw->hDC, &Client, GetSysColorBrush(COLOR_3DSHADOW));
}

static void Preflight__DrawMeter(const DRAWITEMSTRUCT* Draw, float Level)
{
	RECT Client;
	GetClientRect(Draw->hwndItem, &Client);
	FillRect(Draw->hDC, &Client, GetSysColorBrush(COLOR_WINDOW));

	if (Level > 0.0f)
	{
		if (Level > 1.0f)
		{
			Level = 1.0f;
		}
		RECT Fill = Client;
		Fill.left += 1;
		Fill.top += 1;
		Fill.bottom -= 1;
		Fill.right = Fill.left + (LONG)((Client.right - Client.left - 2) * Level);
		FillRect(Draw->hDC, &Fill, GetSysColorBrush(COLOR_HIGHLIGHT));
	}

	FrameRect(Draw->hDC, &Client, GetSysColorBrush(COLOR_3DSHADOW));
}

static void Preflight__DrainAudio(AudioCapture* Capture)
{
	if (Capture == NULL || Capture->RecordClient == NULL)
	{
		return;
	}
	AudioCaptureData Data;
	int Guard = 0;
	while (AudioCapture_GetData(Capture, &Data, 0))
	{
		AudioCapture_ReleaseData(Capture, &Data);
		if (++Guard > 1000)
		{
			break;
		}
	}
}

static void Preflight__StopAudio(void)
{
	if (gPreflightAudio.RecordClient != NULL)
	{
		AudioCapture_Stop(&gPreflightAudio);
		ZeroMemory(&gPreflightAudio, sizeof(gPreflightAudio));
	}
	if (gPreflightMicAudio.RecordClient != NULL)
	{
		AudioCapture_Stop(&gPreflightMicAudio);
		ZeroMemory(&gPreflightMicAudio, sizeof(gPreflightMicAudio));
	}
}

static void Preflight__OpenAudio(HWND Window)
{
	Preflight__StopAudio();
	gPreflightAudioFailed = FALSE;
	gPreflightMicFailed = FALSE;
	gPreflightUsingApplicationLocal = FALSE;
	gPreflightSystemLevel = 0.0f;
	gPreflightMicLevel = 0.0f;
	UINT64 Now = NowQpc();
	gPreflightSystemLastSignal = Now;
	gPreflightMicLastSignal = Now;

	if (gConfig.CaptureAudio)
	{
		ZeroMemory(&gPreflightAudio, sizeof(gPreflightAudio));
		HWND ApplicationWindow = NULL;
		if (gConfig.ApplicationLocalAudio && AudioCapture_CanCaptureApplicationLocal() &&
			gPreflightMode == HOT_RECORD_WINDOW && gPreflightTargetWindow != NULL)
		{
			ApplicationWindow = gPreflightTargetWindow;
		}
		if (!AudioCapture_Start(&gPreflightAudio, ApplicationWindow))
		{
			// A target process with no audio session can refuse process
			// loopback. Fall back to the normal system mix for the meter; the
			// recording still uses the configured application-local setting.
			if (ApplicationWindow != NULL)
			{
				ZeroMemory(&gPreflightAudio, sizeof(gPreflightAudio));
				if (AudioCapture_Start(&gPreflightAudio, NULL))
				{
					ApplicationWindow = NULL;
				}
			}
			if (ApplicationWindow != NULL || gPreflightAudio.RecordClient == NULL)
			{
				gPreflightAudioFailed = TRUE;
				ZeroMemory(&gPreflightAudio, sizeof(gPreflightAudio));
			}
		}
		else if (ApplicationWindow != NULL)
		{
			gPreflightUsingApplicationLocal = TRUE;
		}
	}

	if (gConfig.CaptureMicrophone)
	{
		ZeroMemory(&gPreflightMicAudio, sizeof(gPreflightMicAudio));
		LPCWSTR DeviceId = gConfig.MicrophoneDeviceId[0] != 0 ? gConfig.MicrophoneDeviceId : NULL;
		if (!AudioCapture_StartMicrophone(&gPreflightMicAudio, DeviceId, NULL))
		{
			gPreflightMicFailed = TRUE;
			ZeroMemory(&gPreflightMicAudio, sizeof(gPreflightMicAudio));
		}
	}

	UNREFERENCED_PARAMETER(Window);
}

static void Preflight__FormatAudioStatus(WCHAR* Out, size_t Count, BOOL Enabled, BOOL Failed,
	float Level, UINT64 LastSignal, BOOL Microphone)
{
	if (!Enabled)
	{
		StrCpyW(Out, L"Off");
	}
	else if (Failed)
	{
		StrCpyW(Out, Microphone ? L"Unavailable - choose another device" : L"Unavailable");
	}
	else if (ElapsedMsSince(LastSignal) >= PREFLIGHT_SILENCE_MS)
	{
		StrCpyW(Out, Microphone ? L"No sound detected - check the microphone" : L"No audio playing");
	}
	else if (Level > 0.00001f)
	{
		float Db = 20.0f * log10f(Level);
		if (Db < -60.0f)
		{
			Db = -60.0f;
		}
		_snwprintf_s(Out, Count, _TRUNCATE, L"%.0f dBFS", Db);
	}
	else
	{
		StrCpyW(Out, L"Listening...");
	}
}

static void Preflight__UpdateAudio(HWND Window)
{
	float SystemPeak = 0.0f;
	float MicPeak = 0.0f;

	if (gPreflightAudio.RecordClient != NULL)
	{
		Preflight__DrainAudio(&gPreflightAudio);
		SystemPeak = AudioCapture_GetPeakLevel(&gPreflightAudio);
	}
	if (gPreflightMicAudio.RecordClient != NULL)
	{
		Preflight__DrainAudio(&gPreflightMicAudio);
		MicPeak = AudioCapture_GetPeakLevel(&gPreflightMicAudio);
		float Gain = (float)min(200, gConfig.MicrophoneVolume) / 100.0f;
		MicPeak *= Gain;
	}

	if (SystemPeak > PREFLIGHT_SIGNAL_LEVEL)
	{
		gPreflightSystemLastSignal = NowQpc();
	}
	if (MicPeak > PREFLIGHT_SIGNAL_LEVEL)
	{
		gPreflightMicLastSignal = NowQpc();
	}

	gPreflightSystemLevel = fmaxf(SystemPeak, gPreflightSystemLevel * 0.72f);
	gPreflightMicLevel = fmaxf(MicPeak, gPreflightMicLevel * 0.72f);

	WCHAR Text[160];
	Preflight__FormatAudioStatus(Text, _countof(Text), gConfig.CaptureAudio, gPreflightAudioFailed,
		gPreflightSystemLevel, gPreflightSystemLastSignal, FALSE);
	if (gPreflightUsingApplicationLocal &&
		ElapsedMsSince(gPreflightSystemLastSignal) >= PREFLIGHT_SILENCE_MS)
	{
		StrCpyW(Text, L"No app audio - try Local Audio off");
	}
	Preflight__SetControlText(Window, ID_PREFLIGHT_SYS_STATUS, Text);
	Preflight__FormatAudioStatus(Text, _countof(Text), gConfig.CaptureMicrophone, gPreflightMicFailed,
		gPreflightMicLevel, gPreflightMicLastSignal, TRUE);
	Preflight__SetControlText(Window, ID_PREFLIGHT_MIC_STATUS, Text);

	InvalidateRect(GetDlgItem(Window, ID_PREFLIGHT_SYS_METER), NULL, FALSE);
	InvalidateRect(GetDlgItem(Window, ID_PREFLIGHT_MIC_METER), NULL, FALSE);
}

static void Preflight__FormatDuration(UINT64 Seconds, WCHAR* Out, size_t Count)
{
	if (Seconds >= 3600)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"about %llu h %llu min",
			(unsigned long long)(Seconds / 3600),
			(unsigned long long)((Seconds % 3600) / 60));
	}
	else if (Seconds >= 60)
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"about %llu min",
			(unsigned long long)(Seconds / 60));
	}
	else
	{
		_snwprintf_s(Out, Count, _TRUNCATE, L"about %llu s",
			(unsigned long long)Seconds);
	}
}

static void Preflight__BuildDiskText(WCHAR* Out, size_t Count)
{
	UINT64 FreeBytes = 0;
	DWORD Error = ERROR_SUCCESS;
	BOOL HaveFree = QueryDiskFreeBytes(gConfig.OutputFolder, &FreeBytes, &Error);
	WCHAR FreeText[64] = L"unknown";
	if (HaveFree)
	{
		FormatDiskSpace(FreeBytes, FreeText, _countof(FreeText));
	}

	UINT64 GuardBytes = DiskGuardEnabled() ? DiskGuardBytes() : 0;
	UINT64 UsableBytes = HaveFree && FreeBytes > GuardBytes ? FreeBytes - GuardBytes : 0;
	BOOL AudioOn = gConfig.CaptureAudio || gConfig.CaptureMicrophone;
	BOOL AudioFixed = gConfig.AudioCodec == CONFIG_AUDIO_AAC;
	double Kilobits = (double)gConfig.VideoBitrate;
	if (AudioOn && AudioFixed)
	{
		Kilobits += (double)gConfig.AudioBitrate;
	}

	WCHAR Estimate[64] = L"unknown";
	if (HaveFree && Kilobits > 0.0)
	{
		UINT64 Seconds = (UINT64)((double)UsableBytes * 8.0 / (Kilobits * 1000.0));
		Preflight__FormatDuration(Seconds, Estimate, _countof(Estimate));
	}

	WCHAR GuardText[64] = L"off";
	if (DiskGuardEnabled())
	{
		FormatDiskSpace(GuardBytes, GuardText, _countof(GuardText));
	}

	WCHAR Text[2048];
	if (!HaveFree)
	{
		WCHAR ErrorText[320];
		FormatDiskError(Error, ErrorText, _countof(ErrorText));
		_snwprintf_s(Text, _countof(Text), _TRUNCATE,
			L"Disk and time\nFolder: %ls\nFree space: could not be checked (%ls)\nGuard: %ls",
			gConfig.OutputFolder, ErrorText, GuardText);
	}
	else
	{
		_snwprintf_s(Text, _countof(Text), _TRUNCATE,
			L"Disk and time\nFolder: %ls\nFree space: %ls\nDisk guard: %ls (reserved)\nEstimated recording time: %ls\n"
			L"Assumes a constant %u kbit/s video bitrate%ls. Container overhead and any file-size limit are not included.",
			gConfig.OutputFolder, FreeText, GuardText, Estimate,
			gConfig.VideoBitrate,
			AudioOn && AudioFixed ? L" and the configured AAC audio bitrate" : L"");
	}

	if (AudioOn && !AudioFixed)
	{
		StrCpyW(Text + lstrlenW(Text), L"\nFLAC has no fixed bitrate, so the estimate uses video bitrate only and may overestimate.");
	}
	if (!AudioOn)
	{
		StrCpyW(Text + lstrlenW(Text), L"\nAudio is off.");
	}
	if (gConfig.EnableLimitLength && gConfig.LimitLength > 0)
	{
		WCHAR Limit[128];
		StrFormat(Limit, L"\nThe %u-second recording limit may stop earlier.", gConfig.LimitLength);
		StrCpyW(Text + lstrlenW(Text), Limit);
	}
	StrCpyNW(Out, Text, (int)Count);
}

static void Preflight__BuildEncoderText(WCHAR* Out, size_t Count)
{
	DWORD InputWidth = 0;
	DWORD InputHeight = 0;
	Preflight__TargetInputSize(&InputWidth, &InputHeight);

	DWORD OutputWidth = InputWidth;
	DWORD OutputHeight = InputHeight;
	if (InputWidth > 0 && InputHeight > 0)
	{
		Encoder_ComputeOutputSize(InputWidth, InputHeight,
			gConfig.VideoMaxWidth, gConfig.VideoMaxHeight, &OutputWidth, &OutputHeight);
	}

	WCHAR Fps[64];
	if (gConfig.VideoMaxFramerate > 0)
	{
		StrFormat(Fps, L"%u fps (max)", gConfig.VideoMaxFramerate);
	}
	else
	{
		HMONITOR Monitor = NULL;
		if (gPreflightMode == HOT_RECORD_MONITOR)
		{
			Monitor = gPreflightMonitor;
		}
		else if (gPreflightMode == HOT_RECORD_WINDOW && gPreflightTargetWindow != NULL)
		{
			Monitor = MonitorFromWindow(gPreflightTargetWindow, MONITOR_DEFAULTTONEAREST);
		}
		else if (gPreflightMode == HOT_RECORD_REGION)
		{
			Monitor = gPreflightMonitor;
		}

		MONITORINFOEXW Info = { .cbSize = sizeof(Info) };
		DEVMODEW Mode = { .dmSize = sizeof(Mode) };
		if (Monitor != NULL && GetMonitorInfoW(Monitor, (LPMONITORINFO)&Info) &&
			EnumDisplaySettingsW(Info.szDevice, ENUM_CURRENT_SETTINGS, &Mode) && Mode.dmDisplayFrequency > 1)
		{
			StrFormat(Fps, L"automatic (display, %u Hz)", Mode.dmDisplayFrequency);
		}
		else
		{
			StrCpyW(Fps, L"automatic (display rate)");
		}
	}

	WCHAR SizeText[64] = L"unknown target size";
	if (OutputWidth > 0 && OutputHeight > 0)
	{
		StrFormat(SizeText, L"%ux%u", OutputWidth, OutputHeight);
	}

	_snwprintf_s(Out, Count, _TRUNCATE,
		L"Encoder\n%ls (%ls), %ls\n%ls at %ls, %u kbit/s\nContainer: %ls",
		Recording__VideoCodecName(gConfig.VideoCodec),
		Recording__ProfileName(gConfig.VideoProfile),
		gConfig.HardwareEncoder ? L"GPU encoder requested" : L"software encoder",
		SizeText, Fps, gConfig.VideoBitrate,
		OutputUsesFragmentedContainer() ? L"fragmented MP4" : L"standard MP4");
}

static void Preflight__RefreshTexts(HWND Window)
{
	WCHAR Detail[512];
	Preflight__TargetDetail(Detail, _countof(Detail));
	Preflight__SetControlText(Window, ID_PREFLIGHT_DETAIL, Detail);

	WCHAR Disk[2048];
	Preflight__BuildDiskText(Disk, _countof(Disk));
	Preflight__SetControlText(Window, ID_PREFLIGHT_DISK, Disk);

	WCHAR Encoder[512];
	Preflight__BuildEncoderText(Encoder, _countof(Encoder));
	Preflight__SetControlText(Window, ID_PREFLIGHT_ENCODER, Encoder);

	Preflight__SetControlText(Window, ID_PREFLIGHT_RESULT, gPreflightTestResult);
	CheckDlgButton(Window, ID_PREFLIGHT_MIC_ENABLE, gConfig.CaptureMicrophone);
	CheckDlgButton(Window, ID_PREFLIGHT_SYS_ENABLE, gConfig.CaptureAudio);
	Preflight__UpdateAudio(Window);
}

static void Preflight__Layout(HWND Window)
{
	int Pad = Preflight__Scale(Window, 10);
	int Gap = Preflight__Scale(Window, 6);
	int Row = Preflight__Scale(Window, 20);
	int LabelWidth = Preflight__Scale(Window, 58);
	int MeterHeight = Preflight__Scale(Window, 14);
	int LeftWidth = Preflight__Scale(Window, 240);
	int RightWidth = Preflight__Scale(Window, 420);
	int ButtonHeight = Preflight__Scale(Window, 28);
	int PreviewHeight = LeftWidth * 9 / 16;

	RECT ClientFrame;
	RECT WindowFrame;
	GetClientRect(Window, &ClientFrame);
	GetWindowRect(Window, &WindowFrame);
	int FrameWidth = (WindowFrame.right - WindowFrame.left) - ClientFrame.right;
	int FrameHeight = (WindowFrame.bottom - WindowFrame.top) - ClientFrame.bottom;

	int LeftX = Pad;
	int RightX = Pad + LeftWidth + Gap;
	int Y = Pad;

	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_MODE_LABEL), NULL, LeftX, Y,
		LabelWidth, Row, SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_TARGET_LABEL), NULL, LeftX, Y + Row + Gap,
		LabelWidth, Row, SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_MODE), NULL, LeftX + LabelWidth, Y,
		LeftWidth - LabelWidth, Row, SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_TARGET), NULL, LeftX + LabelWidth, Y + Row + Gap,
		LeftWidth - LabelWidth, Row, SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_REGION), NULL, LeftX, Y + 2 * (Row + Gap),
		Preflight__Scale(Window, 120), Row, SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_REFRESH), NULL,
		LeftX + Preflight__Scale(Window, 128), Y + 2 * (Row + Gap),
		Preflight__Scale(Window, 90), Row, SWP_NOZORDER | SWP_NOACTIVATE);

	int PreviewY = Y + 3 * (Row + Gap);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_PREVIEW), NULL, LeftX, PreviewY,
		LeftWidth, PreviewHeight, SWP_NOZORDER | SWP_NOACTIVATE);

	WCHAR Detail[512];
	GetDlgItemTextW(Window, ID_PREFLIGHT_DETAIL, Detail, _countof(Detail));
	int DetailHeight = Preflight__TextHeight(Window, Detail, LeftWidth - 2) + Preflight__Scale(Window, 4);
	if (DetailHeight < Row)
	{
		DetailHeight = Row;
	}
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_DETAIL), NULL, LeftX,
		PreviewY + PreviewHeight + Gap, LeftWidth, DetailHeight, SWP_NOZORDER | SWP_NOACTIVATE);
	int LeftBottom = PreviewY + PreviewHeight + Gap + DetailHeight;

	WCHAR Encoder[512];
	GetDlgItemTextW(Window, ID_PREFLIGHT_ENCODER, Encoder, _countof(Encoder));
	int EncoderHeight = Preflight__TextHeight(Window, Encoder, LeftWidth) + Preflight__Scale(Window, 4);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_ENCODER), NULL, LeftX, LeftBottom + Gap,
		LeftWidth, EncoderHeight, SWP_NOZORDER | SWP_NOACTIVATE);
	LeftBottom += Gap + EncoderHeight;

	int RightY = Pad;
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_MIC_ENABLE), NULL, RightX, RightY,
		RightWidth, Row, SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_MIC_DEVICE), NULL, RightX, RightY + Row,
		RightWidth, Row, SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_MIC_METER), NULL, RightX, RightY + 2 * Row + Preflight__Scale(Window, 4),
		RightWidth, MeterHeight, SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_MIC_STATUS), NULL, RightX, RightY + 2 * Row + MeterHeight + Preflight__Scale(Window, 8),
		RightWidth, Row, SWP_NOZORDER | SWP_NOACTIVATE);
	RightY += 3 * Row + MeterHeight + Preflight__Scale(Window, 8);

	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_SYS_ENABLE), NULL, RightX, RightY,
		RightWidth, Row, SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_SYS_METER), NULL, RightX, RightY + Row + Preflight__Scale(Window, 4),
		RightWidth, MeterHeight, SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_SYS_STATUS), NULL, RightX, RightY + Row + MeterHeight + Preflight__Scale(Window, 8),
		RightWidth, Row, SWP_NOZORDER | SWP_NOACTIVATE);
	RightY += 2 * Row + MeterHeight + Preflight__Scale(Window, 8);

	WCHAR Disk[2048];
	GetDlgItemTextW(Window, ID_PREFLIGHT_DISK, Disk, _countof(Disk));
	int DiskHeight = Preflight__TextHeight(Window, Disk, RightWidth) + Preflight__Scale(Window, 4);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_DISK), NULL, RightX, RightY,
		RightWidth, DiskHeight, SWP_NOZORDER | SWP_NOACTIVATE);
	RightY += DiskHeight + Preflight__Scale(Window, 6);
	int RightBottom = RightY;

	int ClientWidth = Pad + LeftWidth + Gap + RightWidth + Pad;
	int BodyBottom = max(LeftBottom, RightBottom);

	WCHAR Result[1024];
	GetDlgItemTextW(Window, ID_PREFLIGHT_RESULT, Result, _countof(Result));
	int ResultHeight = Preflight__TextHeight(Window, Result, ClientWidth - 2 * Pad);
	if (ResultHeight > 0)
	{
		ResultHeight += Preflight__Scale(Window, 4);
	}
	int ResultY = BodyBottom + (ResultHeight > 0 ? Gap : 0);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_RESULT), NULL, Pad, ResultY,
		ClientWidth - 2 * Pad, ResultHeight, SWP_NOZORDER | SWP_NOACTIVATE);
	if (ResultHeight > 0)
	{
		BodyBottom = ResultY + ResultHeight;
	}

	int ButtonY = BodyBottom + Gap;
	int ButtonX = ClientWidth - Pad;
	int CloseWidth = Preflight__Scale(Window, 80);
	int SettingsWidth = Preflight__Scale(Window, 100);
	int TestWidth = Preflight__Scale(Window, 140);
	int StartWidth = Preflight__Scale(Window, 150);
	ButtonX -= CloseWidth;
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_CLOSE), NULL, ButtonX, ButtonY,
		CloseWidth, ButtonHeight, SWP_NOZORDER | SWP_NOACTIVATE);
	ButtonX -= Gap + SettingsWidth;
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_SETTINGS), NULL, ButtonX, ButtonY,
		SettingsWidth, ButtonHeight, SWP_NOZORDER | SWP_NOACTIVATE);
	ButtonX -= Gap + TestWidth;
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_TEST), NULL, ButtonX, ButtonY,
		TestWidth, ButtonHeight, SWP_NOZORDER | SWP_NOACTIVATE);
	ButtonX -= Gap + StartWidth;
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_START), NULL, ButtonX, ButtonY,
		StartWidth, ButtonHeight, SWP_NOZORDER | SWP_NOACTIVATE);

	int ClientHeight = ButtonY + ButtonHeight + Pad;
	int WindowWidth = ClientWidth + FrameWidth;
	int WindowHeight = ClientHeight + FrameHeight;

	POINT Cursor;
	GetCursorPos(&Cursor);
	MONITORINFO Info = { .cbSize = sizeof(Info) };
	HMONITOR Monitor = MonitorFromPoint(Cursor, MONITOR_DEFAULTTONEAREST);
	int CenterX = 0;
	int CenterY = 0;
	if (Monitor != NULL && GetMonitorInfoW(Monitor, &Info))
	{
		int WorkWidth = Info.rcWork.right - Info.rcWork.left;
		int WorkHeight = Info.rcWork.bottom - Info.rcWork.top;
		CenterX = Info.rcWork.left + max(0, (WorkWidth - WindowWidth) / 2);
		CenterY = Info.rcWork.top + max(0, (WorkHeight - WindowHeight) / 2);
	}
	SetWindowPos(Window, NULL, CenterX, CenterY, WindowWidth, WindowHeight, SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Preflight__CreateControls(HWND Window)
{
	Preflight__CreateFont(Window);
	SendMessageW(Window, WM_SETFONT, (WPARAM)gPreflightFont, TRUE);

	Preflight__Control(Window, WC_STATIC, L"Mode:", SS_LEFT | SS_NOPREFIX, ID_PREFLIGHT_MODE_LABEL, 0, 0, 0, 0);
	Preflight__Control(Window, WC_STATIC, L"Target:", SS_LEFT | SS_NOPREFIX, ID_PREFLIGHT_TARGET_LABEL, 0, 0, 0, 0);
	Preflight__Control(Window, WC_COMBOBOX, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
		ID_PREFLIGHT_MODE, 0, 0, 0, 0);
	Preflight__Control(Window, WC_COMBOBOX, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
		ID_PREFLIGHT_TARGET, 0, 0, 0, 0);
	Preflight__Control(Window, WC_BUTTON, L"Select region...", WS_TABSTOP | BS_PUSHBUTTON,
		ID_PREFLIGHT_REGION, 0, 0, 0, 0);
	Preflight__Control(Window, WC_BUTTON, L"Refresh", WS_TABSTOP | BS_PUSHBUTTON,
		ID_PREFLIGHT_REFRESH, 0, 0, 0, 0);
	Preflight__Control(Window, WC_STATIC, L"", SS_OWNERDRAW, ID_PREFLIGHT_PREVIEW, 0, 0, 0, 0);
	Preflight__Control(Window, WC_STATIC, L"", SS_LEFT | SS_NOPREFIX, ID_PREFLIGHT_DETAIL, 0, 0, 0, 0);

	Preflight__Control(Window, WC_BUTTON, L"Microphone", WS_TABSTOP | BS_AUTOCHECKBOX,
		ID_PREFLIGHT_MIC_ENABLE, 0, 0, 0, 0);
	Preflight__Control(Window, WC_COMBOBOX, L"", CBS_DROPDOWNLIST | WS_VSCROLL | WS_TABSTOP,
		ID_PREFLIGHT_MIC_DEVICE, 0, 0, 0, 0);
	Preflight__Control(Window, WC_STATIC, L"", SS_OWNERDRAW, ID_PREFLIGHT_MIC_METER, 0, 0, 0, 0);
	Preflight__Control(Window, WC_STATIC, L"", SS_LEFT | SS_NOPREFIX, ID_PREFLIGHT_MIC_STATUS, 0, 0, 0, 0);

	Preflight__Control(Window, WC_BUTTON, L"System audio", WS_TABSTOP | BS_AUTOCHECKBOX,
		ID_PREFLIGHT_SYS_ENABLE, 0, 0, 0, 0);
	Preflight__Control(Window, WC_STATIC, L"", SS_OWNERDRAW, ID_PREFLIGHT_SYS_METER, 0, 0, 0, 0);
	Preflight__Control(Window, WC_STATIC, L"", SS_LEFT | SS_NOPREFIX, ID_PREFLIGHT_SYS_STATUS, 0, 0, 0, 0);

	Preflight__Control(Window, WC_STATIC, L"", SS_LEFT | SS_NOPREFIX, ID_PREFLIGHT_DISK, 0, 0, 0, 0);
	Preflight__Control(Window, WC_STATIC, L"", SS_LEFT | SS_NOPREFIX, ID_PREFLIGHT_ENCODER, 0, 0, 0, 0);
	Preflight__Control(Window, WC_STATIC, L"", SS_LEFT | SS_NOPREFIX, ID_PREFLIGHT_RESULT, 0, 0, 0, 0);

	Preflight__Control(Window, WC_BUTTON, L"Settings...", WS_TABSTOP | BS_PUSHBUTTON,
		ID_PREFLIGHT_SETTINGS, 0, 0, 0, 0);
	Preflight__Control(Window, WC_BUTTON, L"Test 5 seconds", WS_TABSTOP | BS_PUSHBUTTON,
		ID_PREFLIGHT_TEST, 0, 0, 0, 0);
	Preflight__Control(Window, WC_BUTTON, L"Start recording", WS_TABSTOP | BS_DEFPUSHBUTTON,
		ID_PREFLIGHT_START, 0, 0, 0, 0);
	Preflight__Control(Window, WC_BUTTON, L"Close", WS_TABSTOP | BS_PUSHBUTTON,
		ID_PREFLIGHT_CLOSE, 0, 0, 0, 0);

	// The two labels are siblings of their combo boxes and are positioned in
	// Preflight__Layout with the rest of the controls.
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_MODE_LABEL), NULL, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
	SetWindowPos(GetDlgItem(Window, ID_PREFLIGHT_TARGET_LABEL), NULL, 0, 0, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
}

static void Preflight__FreeMicDevices(HWND Window);

static void Preflight__PopulateMicDevices(HWND Window)
{
	HWND Combo = GetDlgItem(Window, ID_PREFLIGHT_MIC_DEVICE);
	if (Combo == NULL)
	{
		return;
	}

	Preflight__FreeMicDevices(Window);
	SendMessageW(Combo, CB_RESETCONTENT, 0, 0);
	int DefaultItem = (int)SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)L"Default microphone");
	SendMessageW(Combo, CB_SETITEMDATA, (WPARAM)DefaultItem, 0);

	LPWSTR Names[64] = { 0 };
	LPWSTR Ids[64] = { 0 };
	DWORD Count = AudioCapture_EnumerateMicrophones(Names, Ids, _countof(Names));
	int Selected = DefaultItem;
	for (DWORD Index = 0; Index < Count; Index++)
	{
		if (Names[Index] == NULL)
		{
			if (Ids[Index] != NULL)
			{
				CoTaskMemFree(Ids[Index]);
			}
			continue;
		}
		int Item = (int)SendMessageW(Combo, CB_ADDSTRING, 0, (LPARAM)Names[Index]);
		SendMessageW(Combo, CB_SETITEMDATA, (WPARAM)Item, (LPARAM)Ids[Index]);
		if (gConfig.MicrophoneDeviceId[0] != 0 && Ids[Index] != NULL &&
			lstrcmpW(Ids[Index], gConfig.MicrophoneDeviceId) == 0)
		{
			Selected = Item;
		}
		if (Names[Index] != NULL)
		{
			CoTaskMemFree(Names[Index]);
		}
	}
	SendMessageW(Combo, CB_SETCURSEL, (WPARAM)Selected, 0);
}

static void Preflight__FreeMicDevices(HWND Window)
{
	HWND Combo = GetDlgItem(Window, ID_PREFLIGHT_MIC_DEVICE);
	if (Combo == NULL)
	{
		return;
	}
	LRESULT Count = SendMessageW(Combo, CB_GETCOUNT, 0, 0);
	for (LRESULT Index = 1; Index < Count; Index++)
	{
		LPWSTR Id = (LPWSTR)SendMessageW(Combo, CB_GETITEMDATA, (WPARAM)Index, 0);
		if (Id != NULL && Id != (LPWSTR)CB_ERR)
		{
			CoTaskMemFree(Id);
		}
	}
}

static void Preflight__SaveConfig(void)
{
	Config_Save(&gConfig, gConfigPath);
}

static void Preflight__RefreshAll(HWND Window)
{
	Preflight__SyncTargetFromSelection(Window);
	Preflight__RefreshTexts(Window);
	Preflight__CapturePreview(Window);
	Preflight__Layout(Window);
}

static void Preflight__RefreshTargets(HWND Window)
{
	HWND Combo = GetDlgItem(Window, ID_PREFLIGHT_TARGET);
	LRESULT Index = Combo != NULL ? SendMessageW(Combo, CB_GETCURSEL, 0, 0) : CB_ERR;
	HMONITOR SelectedMonitor = gPreflightMonitor;
	HWND SelectedWindow = gPreflightTargetWindow;
	if (Index != CB_ERR)
	{
		LRESULT Data = SendMessageW(Combo, CB_GETITEMDATA, (WPARAM)Index, 0);
		if (Data != CB_ERR)
		{
			int Target = (int)Data;
			if (gPreflightMode == HOT_RECORD_MONITOR && Target >= 0 && Target < gPreflightMonitorCount)
			{
				SelectedMonitor = gPreflightMonitors[Target].Handle;
			}
			else if (gPreflightMode == HOT_RECORD_WINDOW && Target >= 0 && Target < gPreflightWindowCount)
			{
				SelectedWindow = gPreflightWindows[Target].Handle;
			}
		}
	}

	Preflight__EnumerateTargets();
	gPreflightMonitor = SelectedMonitor;
	gPreflightTargetWindow = SelectedWindow;
	Preflight__SelectDefaultTarget(Window);
	Preflight__RefreshAll(Window);
}

static void Preflight__RestoreTestLimits(void)
{
	gConfig.EnableLimitLength = gPreflightTestSavedEnableLimitLength;
	gConfig.LimitLength = gPreflightTestSavedLimitLengthValue;
	gConfig.EnableLimitSize = gPreflightTestSavedEnableLimitSize;
}

static void Preflight__StartCapture(HWND Window, BOOL Test)
{
	if (gRecording)
	{
		return;
	}

	if (gPreflightMode == HOT_RECORD_MONITOR && gPreflightMonitor == NULL)
	{
		StrCpyW(gPreflightTestResult, L"Choose a monitor before starting.");
		Preflight__RefreshAll(Window);
		return;
	}
	if (gPreflightMode == HOT_RECORD_WINDOW &&
		(gPreflightTargetWindow == NULL || !IsWindow(gPreflightTargetWindow) || !IsWindowVisible(gPreflightTargetWindow)))
	{
		StrCpyW(gPreflightTestResult, L"The selected window is no longer available. Choose Refresh and pick another window.");
		Preflight__RefreshAll(Window);
		return;
	}
	if (gPreflightMode == HOT_RECORD_REGION &&
		(!gPreflightRegionSelected || gPreflightRegion.right <= gPreflightRegion.left || gPreflightRegion.bottom <= gPreflightRegion.top))
	{
		StrCpyW(gPreflightTestResult, L"Choose Select region, drag the area, then press Enter before starting.");
		Preflight__RefreshAll(Window);
		return;
	}

	gPreflightTestActive = Test;
	gPreflightReopenAfterTest = FALSE;
	gPreflightTestPath[0] = 0;
	gPreflightTestResult[0] = 0;
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	{
		WCHAR Trace[128];
		StrFormat(Trace, L"preflight.start mode=%d test=%d", gPreflightMode, Test ? 1 : 0);
		AppendStopTrace(Trace);
	}
#endif

	if (Test)
	{
		gPreflightTestSavedEnableLimitLength = gConfig.EnableLimitLength;
		gPreflightTestSavedLimitLengthValue = gConfig.LimitLength;
		gPreflightTestSavedEnableLimitSize = gConfig.EnableLimitSize;
		gConfig.EnableLimitLength = TRUE;
		gConfig.LimitLength = 5;
		gConfig.EnableLimitSize = FALSE;
		gPreflightReopenAfterTest = TRUE;
	}

	Preflight__StopAudio();
	gRecordingCaptureMode = gPreflightMode;
	Preflight_Close();

	// Start after the dialog has gone and its WM_COMMAND has returned. WGC
	// item creation fails if it is invoked from inside the dialog teardown.
	PostMessageW(gWindow, WM_CAMSTUDIO_PREFLIGHT_START, (WPARAM)(Test ? 1 : 0), 0);
}

static void Preflight__StartPosted(BOOL Test)
{
	if (gAppClosing || gRecording)
	{
		if (Test)
		{
			Preflight__RestoreTestLimits();
			gPreflightTestActive = FALSE;
			gPreflightReopenAfterTest = FALSE;
		}
		return;
	}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	AppendStopTrace(L"preflight.deferred_start");
#endif

	gRecordingStarted = TRUE;
	if (gPreflightMode == HOT_RECORD_MONITOR)
	{
		CaptureMonitorHandle(gPreflightMonitor);
	}
	else if (gPreflightMode == HOT_RECORD_WINDOW)
	{
		CaptureWindowHandle(gPreflightTargetWindow);
	}
	else
	{
		CaptureRegionTarget(gPreflightMonitor, &gPreflightRegion);
	}
	gRecordingStarted = FALSE;

	if (!gRecording)
	{
		Tray__SetProblem(L"recording did not start");
	}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	{
		WCHAR Trace[96];
		StrFormat(Trace, L"preflight.started recording=%d", gRecording ? 1 : 0);
		AppendStopTrace(Trace);
	}
#endif
	if (gRecording)
	{
		if (Test)
		{
			StrCpyNW(gPreflightTestPath, gRecordingPath, _countof(gPreflightTestPath));
		}
	}
	else
	{
		if (Test)
		{
			Preflight__RestoreTestLimits();
			gPreflightTestActive = FALSE;
			gPreflightReopenAfterTest = FALSE;
		}
		StrCpyW(gPreflightTestResult, L"Recording did not start. Check the target and audio devices, then try again.");
		Preflight_Show();
	}
}

static void Preflight_TestFinished(void)
{
	if (!gPreflightTestActive)
	{
		return;
	}

	Preflight__RestoreTestLimits();
	gPreflightTestActive = FALSE;
	BOOL Reopen = gPreflightReopenAfterTest && !gAppClosing;
	gPreflightReopenAfterTest = FALSE;

	WCHAR Mic[160];
	WCHAR System[160];
	if (!gConfig.CaptureMicrophone)
	{
		StrCpyW(Mic, L"Microphone: off");
	}
	else if (!gRecordingSession.Microphone)
	{
		StrCpyW(Mic, L"Microphone: did not start");
	}
	else if (gRecordingMicAudioPeak > PREFLIGHT_SIGNAL_LEVEL)
	{
		float Db = 20.0f * log10f(gRecordingMicAudioPeak);
		if (Db < -60.0f) Db = -60.0f;
		_snwprintf_s(Mic, _countof(Mic), _TRUNCATE, L"Microphone: signal detected (%.0f dBFS)", Db);
	}
	else
	{
		StrCpyW(Mic, L"Microphone: no signal - check the device or mute");
	}

	if (!gConfig.CaptureAudio)
	{
		StrCpyW(System, L"System audio: off");
	}
	else if (!gRecordingSession.SystemAudio)
	{
		StrCpyW(System, L"System audio: did not start");
	}
	else if (gRecordingSystemAudioPeak > PREFLIGHT_SIGNAL_LEVEL)
	{
		float Db = 20.0f * log10f(gRecordingSystemAudioPeak);
		if (Db < -60.0f) Db = -60.0f;
		_snwprintf_s(System, _countof(System), _TRUNCATE, L"System audio: signal detected (%.0f dBFS)", Db);
	}
	else if (gConfig.ApplicationLocalAudio && gRecordingSession.CaptureMode == HOT_RECORD_WINDOW)
	{
		StrCpyW(System, L"System audio: silent (calls need Local Audio off)");
	}
	else
	{
		StrCpyW(System, L"System audio: no sound was playing");
	}

	WCHAR FileName[MAX_PATH];
	FileName[0] = 0;
	if (gPreflightTestPath[0] != 0)
	{
		StrCpyNW(FileName, PathFindFileNameW(gPreflightTestPath), _countof(FileName));
	}
	else if (gRecordingPath[0] != 0)
	{
		StrCpyNW(FileName, PathFindFileNameW(gRecordingPath), _countof(FileName));
	}

	if (FileName[0] != 0)
	{
		WCHAR Manifest[128];
		if (gRecordingResult.ManifestPath[0] != 0 && PathFileExistsW(gRecordingResult.ManifestPath))
		{
			StrCpyW(Manifest, L"Manifest written beside the test file. ");
		}
		else
		{
			StrCpyW(Manifest, L"Manifest was not written. ");
		}
		_snwprintf_s(gPreflightTestResult, _countof(gPreflightTestResult), _TRUNCATE,
			L"5-second test saved as %ls.\n%ls. %ls. %lsTest file kept.",
			FileName, Mic, System, Manifest);
	}
	else
	{
		_snwprintf_s(gPreflightTestResult, _countof(gPreflightTestResult), _TRUNCATE,
			L"The 5-second test did not save a file.\n%ls\n%ls", Mic, System);
	}

	if (Reopen)
	{
		Preflight_Show();
	}
}

static INT_PTR CALLBACK Preflight__DialogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	switch (Message)
	{
	case WM_INITDIALOG:
	{
		gPreflightWindow = Window;
		Preflight__CreateControls(Window);

		HWND Mode = GetDlgItem(Window, ID_PREFLIGHT_MODE);
		HWND Target = GetDlgItem(Window, ID_PREFLIGHT_TARGET);
		HWND Region = GetDlgItem(Window, ID_PREFLIGHT_REGION);
		HWND Mic = GetDlgItem(Window, ID_PREFLIGHT_MIC_ENABLE);
		HWND Sys = GetDlgItem(Window, ID_PREFLIGHT_SYS_ENABLE);

		// The two labels above the combos are separate controls.
		SetWindowTextW(GetDlgItem(Window, ID_PREFLIGHT_MODE_LABEL), L"Mode:");
		SetWindowTextW(GetDlgItem(Window, ID_PREFLIGHT_TARGET_LABEL), L"Target:");

		if (Mode == NULL || Target == NULL || Region == NULL || Mic == NULL || Sys == NULL)
		{
			DestroyWindow(Window);
			return FALSE;
		}

		SetWindowLongPtrW(Window, DWLP_MSGRESULT, 0);
		SendMessageW(Window, DM_SETDEFID, ID_PREFLIGHT_START, 0);
		Preflight__SetModeCombo(Window, gPreflightMode);
		Preflight__PopulateMicDevices(Window);
		Preflight__EnumerateTargets();
		Preflight__SelectDefaultTarget(Window);
		Preflight__SyncTargetFromSelection(Window);
		Preflight__OpenAudio(Window);
		Preflight__RefreshAll(Window);

		SetTimer(Window, CAMSTUDIO_PREFLIGHT_AUDIO_TIMER, CAMSTUDIO_PREFLIGHT_AUDIO_INTERVAL, NULL);
		SetTimer(Window, CAMSTUDIO_PREFLIGHT_INFO_TIMER, CAMSTUDIO_PREFLIGHT_INFO_INTERVAL, NULL);
		if (gPreflightMode != HOT_RECORD_REGION)
		{
			SetFocus(Mode);
		}
		else
		{
			SetFocus(Region);
		}
		return TRUE;
	}

	case WM_COMMAND:
		switch (LOWORD(WParam))
		{
		case ID_PREFLIGHT_MODE:
			if (HIWORD(WParam) == CBN_SELCHANGE)
			{
				gPreflightMode = Preflight__ModeFromCombo(Window);
				Preflight__SelectDefaultTarget(Window);
				Preflight__SyncTargetFromSelection(Window);
				Preflight__OpenAudio(Window);
				Preflight__RefreshAll(Window);
				return TRUE;
			}
			break;

		case ID_PREFLIGHT_TARGET:
			if (HIWORD(WParam) == CBN_SELCHANGE)
			{
				Preflight__SyncTargetFromSelection(Window);
				Preflight__OpenAudio(Window);
				Preflight__RefreshAll(Window);
				return TRUE;
			}
			break;

		case ID_PREFLIGHT_MIC_ENABLE:
			gConfig.CaptureMicrophone = IsDlgButtonChecked(Window, ID_PREFLIGHT_MIC_ENABLE);
			Preflight__SaveConfig();
			Preflight__OpenAudio(Window);
			Preflight__RefreshAll(Window);
			return TRUE;

		case ID_PREFLIGHT_SYS_ENABLE:
			gConfig.CaptureAudio = IsDlgButtonChecked(Window, ID_PREFLIGHT_SYS_ENABLE);
			Preflight__SaveConfig();
			Preflight__OpenAudio(Window);
			Preflight__RefreshAll(Window);
			return TRUE;

		case ID_PREFLIGHT_MIC_DEVICE:
			if (HIWORD(WParam) == CBN_SELCHANGE)
			{
				HWND Combo = GetDlgItem(Window, ID_PREFLIGHT_MIC_DEVICE);
				LRESULT Index = SendMessageW(Combo, CB_GETCURSEL, 0, 0);
				LPWSTR Id = Index == CB_ERR ? NULL : (LPWSTR)SendMessageW(Combo, CB_GETITEMDATA, (WPARAM)Index, 0);
				if (Id == NULL || Id == (LPWSTR)CB_ERR)
				{
					gConfig.MicrophoneDeviceId[0] = 0;
				}
				else
				{
					StrCpyNW(gConfig.MicrophoneDeviceId, Id, _countof(gConfig.MicrophoneDeviceId));
				}
				Preflight__SaveConfig();
				Preflight__OpenAudio(Window);
				Preflight__RefreshAll(Window);
				return TRUE;
			}
			break;

		case ID_PREFLIGHT_REGION:
		{
			Preflight__StopAudio();
			KillTimer(Window, CAMSTUDIO_PREFLIGHT_AUDIO_TIMER);
			KillTimer(Window, CAMSTUDIO_PREFLIGHT_INFO_TIMER);
			ShowWindow(Window, SW_HIDE);
			gRectSelectForPreflight = TRUE;
			CaptureRegionInit();
			if (gRectContext == NULL)
			{
				gRectSelectForPreflight = FALSE;
				Preflight_Show();
			}
			return TRUE;
		}

		case ID_PREFLIGHT_REFRESH:
			Preflight__RefreshTargets(Window);
			return TRUE;

		case ID_PREFLIGHT_SETTINGS:
		{
			EnableWindow(Window, FALSE);
			if (Config_ShowDialog(&gConfig))
			{
				Preflight__SaveConfig();
				DisableHotKeys();
				if (!EnableHotKeys())
				{
					ShowHotkeyConflictMessage();
				}
			}
			EnableWindow(Window, TRUE);
			Preflight__PopulateMicDevices(Window);
			Preflight__OpenAudio(Window);
			Preflight__RefreshAll(Window);
			SetForegroundWindow(Window);
			return TRUE;
		}

		case ID_PREFLIGHT_TEST:
			Preflight__StartCapture(Window, TRUE);
			return TRUE;

		case ID_PREFLIGHT_START:
		case IDOK:
			Preflight__StartCapture(Window, FALSE);
			return TRUE;

		case ID_PREFLIGHT_CLOSE:
		case IDCANCEL:
			DestroyWindow(Window);
			return TRUE;
		}
		break;

	case WM_TIMER:
		if (WParam == CAMSTUDIO_PREFLIGHT_AUDIO_TIMER)
		{
			Preflight__UpdateAudio(Window);
			return TRUE;
		}
		if (WParam == CAMSTUDIO_PREFLIGHT_INFO_TIMER)
		{
			Preflight__RefreshTexts(Window);
			Preflight__Layout(Window);
			return TRUE;
		}
		break;

	case WM_DRAWITEM:
	{
		const DRAWITEMSTRUCT* Draw = (const DRAWITEMSTRUCT*)LParam;
		if (Draw == NULL)
		{
			return FALSE;
		}
		if (Draw->CtlID == ID_PREFLIGHT_PREVIEW)
		{
			Preflight__DrawPreview(Window, Draw);
			return TRUE;
		}
		if (Draw->CtlID == ID_PREFLIGHT_SYS_METER)
		{
			Preflight__DrawMeter(Draw, gPreflightSystemLevel);
			return TRUE;
		}
		if (Draw->CtlID == ID_PREFLIGHT_MIC_METER)
		{
			Preflight__DrawMeter(Draw, gPreflightMicLevel);
			return TRUE;
		}
		break;
	}

	case WM_CTLCOLORSTATIC:
		SetBkMode((HDC)WParam, TRANSPARENT);
		return (INT_PTR)GetSysColorBrush(COLOR_BTNFACE);

	case WM_CLOSE:
		DestroyWindow(Window);
		return TRUE;

	case WM_DESTROY:
		KillTimer(Window, CAMSTUDIO_PREFLIGHT_AUDIO_TIMER);
		KillTimer(Window, CAMSTUDIO_PREFLIGHT_INFO_TIMER);
		Preflight__StopAudio();
		Preflight__FreePreview();
		Preflight__FreeMicDevices(Window);
		if (gPreflightFont != NULL)
		{
			DeleteObject(gPreflightFont);
			gPreflightFont = NULL;
		}
		if (gPreflightWindow == Window)
		{
			gPreflightWindow = NULL;
		}
		return TRUE;
	}

	return FALSE;
}

static void Preflight_Show(void)
{
	if (gPreflightWindow != NULL && IsWindow(gPreflightWindow))
	{
		ShowWindow(gPreflightWindow, SW_SHOWNORMAL);
		SetForegroundWindow(gPreflightWindow);
		Preflight__OpenAudio(gPreflightWindow);
		Preflight__SelectDefaultTarget(gPreflightWindow);
		Preflight__RefreshAll(gPreflightWindow);
		SetFocus(GetDlgItem(gPreflightWindow,
			gPreflightMode == HOT_RECORD_REGION ? ID_PREFLIGHT_REGION : ID_PREFLIGHT_MODE));
		return;
	}

	if (gPreflightMode != HOT_RECORD_MONITOR && gPreflightMode != HOT_RECORD_WINDOW &&
		gPreflightMode != HOT_RECORD_REGION)
	{
		gPreflightMode = HOT_RECORD_MONITOR;
	}

	BYTE __declspec(align(4)) Data[2048];
	ZeroMemory(Data, sizeof(Data));
	BYTE* Ptr = Data;
	DLGTEMPLATE* Dialog = (DLGTEMPLATE*)Ptr;
	Ptr += sizeof(DLGTEMPLATE);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	*(WCHAR*)Ptr = 0;
	Ptr += sizeof(WCHAR);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	*(WCHAR*)Ptr = 0;
	Ptr += sizeof(WCHAR);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	{
		const WCHAR Title[] = L"Pre-flight check";
		CopyMemory(Ptr, Title, sizeof(Title));
		Ptr += sizeof(Title);
	}

	Ptr = Config__Align(Ptr, sizeof(WORD));
	*(WORD*)Ptr = 9;
	Ptr += sizeof(WORD);

	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	{
		const WCHAR Font[] = L"Segoe UI";
		CopyMemory(Ptr, Font, sizeof(Font));
		Ptr += sizeof(Font);
	}

	*Dialog = (DLGTEMPLATE)
	{
		.style = DS_SETFONT | WS_POPUP | WS_CAPTION | WS_SYSMENU,
		.dwExtendedStyle = WS_EX_APPWINDOW,
		.cdit = 0,
		.cx = 100,
		.cy = 100,
	};

	gPreflightWindow = CreateDialogIndirectParamW(GetModuleHandleW(NULL),
		(LPCDLGTEMPLATEW)Data, NULL, Preflight__DialogProc, 0);
	if (gPreflightWindow == NULL)
	{
		return;
	}

	ShowWindow(gPreflightWindow, SW_SHOWNORMAL);
	SetForegroundWindow(gPreflightWindow);
	SetWindowPos(gPreflightWindow, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
	SetWindowPos(gPreflightWindow, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
	SetFocus(GetDlgItem(gPreflightWindow,
		gPreflightMode == HOT_RECORD_REGION ? ID_PREFLIGHT_REGION : ID_PREFLIGHT_MODE));
}

static void Preflight_ShowForHotkey(DWORD Hotkey)
{
	gPreflightMode = (int)Hotkey;
	if (gPreflightMode == HOT_RECORD_MONITOR)
	{
		POINT Cursor;
		GetCursorPos(&Cursor);
		gPreflightMonitor = MonitorFromPoint(Cursor, MONITOR_DEFAULTTOPRIMARY);
	}
	else if (gPreflightMode == HOT_RECORD_WINDOW)
	{
		gPreflightTargetWindow = GetForegroundWindow();
	}
	else if (gPreflightMode == HOT_RECORD_REGION)
	{
		gPreflightRegionSelected = FALSE;
		POINT Cursor;
		GetCursorPos(&Cursor);
		gPreflightMonitor = MonitorFromPoint(Cursor, MONITOR_DEFAULTTOPRIMARY);
	}

	if (gPreflightWindow != NULL && IsWindow(gPreflightWindow))
	{
		Preflight_Close();
	}
	Preflight_Show();
}

static void Preflight_Close(void)
{
	if (gPreflightWindow != NULL && IsWindow(gPreflightWindow))
	{
		DestroyWindow(gPreflightWindow);
	}
	gPreflightWindow = NULL;
}

static void Preflight__CancelRegionSelect(void)
{
	if (!gRectSelectForPreflight)
	{
		return;
	}
	gRectSelectForPreflight = FALSE;
	if (gRectContext)
	{
		CaptureRegionDone();
	}
	Preflight_Show();
}

static int GetPointResize(int X, int Y)
{
	int BorderX = GetSystemMetrics(SM_CXSIZEFRAME);
	int BorderY = GetSystemMetrics(SM_CYSIZEFRAME);

	int X0 = min(gRectSelection[0].x, gRectSelection[1].x);
	int Y0 = min(gRectSelection[0].y, gRectSelection[1].y);
	int X1 = max(gRectSelection[0].x, gRectSelection[1].x);
	int Y1 = max(gRectSelection[0].y, gRectSelection[1].y);

	POINT P = { X, Y };

	RECT TL = { X0 - BorderX, Y0 - BorderY, X0 + BorderX, Y0 + BorderY };
	if (PtInRect(&TL, P)) return CAMSTUDIO_RESIZE_TL;

	RECT TR = { X1 - BorderX, Y0 - BorderY, X1 + BorderX, Y0 + BorderY };
	if (PtInRect(&TR, P)) return CAMSTUDIO_RESIZE_TR;

	RECT BL = { X0 - BorderX, Y1 - BorderY, X0 + BorderX, Y1 + BorderY };
	if (PtInRect(&BL, P)) return CAMSTUDIO_RESIZE_BL;

	RECT BR = { X1 - BorderX, Y1 - BorderY, X1 + BorderX, Y1 + BorderY };
	if (PtInRect(&BR, P)) return CAMSTUDIO_RESIZE_BR;

	RECT T = { X0, Y0 - BorderY, X1, Y0 + BorderY };
	if (PtInRect(&T, P)) return CAMSTUDIO_RESIZE_T;

	RECT B = { X0, Y1 - BorderY, X1, Y1 + BorderY };
	if (PtInRect(&B, P)) return CAMSTUDIO_RESIZE_B;

	RECT L = { X0 - BorderX, Y0, X0 + BorderX, Y1 };
	if (PtInRect(&L, P)) return CAMSTUDIO_RESIZE_L;

	RECT R = { X1 - BorderX, Y0, X1 + BorderX, Y1 };
	if (PtInRect(&R, P)) return CAMSTUDIO_RESIZE_R;

	RECT M = { X0, Y0, X1, Y1 };
	if (PtInRect(&M, P)) return CAMSTUDIO_RESIZE_M;

	return CAMSTUDIO_RESIZE_NONE;
}

static LPCWSTR CaptureHotkeyName(DWORD Hotkey)
{
	switch (Hotkey)
	{
	case HOT_RECORD_WINDOW: return L"window";
	case HOT_RECORD_MONITOR: return L"monitor";
	case HOT_RECORD_REGION: return L"region";
	default: return L"capture";
	}
}

static HMONITOR GetStartDelayMonitor(DWORD Hotkey)
{
	if (Hotkey == HOT_RECORD_WINDOW)
	{
		HWND Window = GetForegroundWindow();
		if (Window)
		{
			HMONITOR Monitor = MonitorFromWindow(Window, MONITOR_DEFAULTTONULL);
			if (Monitor)
			{
				return Monitor;
			}
		}
	}

	POINT Mouse;
	GetCursorPos(&Mouse);
	HMONITOR Monitor = MonitorFromPoint(Mouse, MONITOR_DEFAULTTONULL);
	if (!Monitor)
	{
		Monitor = MonitorFromPoint((POINT) { 0, 0 }, MONITOR_DEFAULTTOPRIMARY);
	}
	return Monitor;
}

static void HideStartDelayOverlay(void)
{
	if (!gStartDelayOverlayVisible)
	{
		return;
	}

	gStartDelayOverlayVisible = FALSE;
	SetWindowPos(gWindow, HWND_NOTOPMOST, 0, 0, 0, 0,
		SWP_HIDEWINDOW | SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
	SetWindowLongW(gWindow, GWL_EXSTYLE, 0);
}

static void ShowStartDelayOverlay(DWORD Hotkey)
{
	if (!gConfig.ShowStartCountdownOverlay)
	{
		return;
	}

	HMONITOR Monitor = GetStartDelayMonitor(Hotkey);
	if (!Monitor)
	{
		return;
	}

	MONITORINFO Info = { .cbSize = sizeof(Info) };
	if (!GetMonitorInfoW(Monitor, &Info))
	{
		return;
	}

	gStartDelayOverlayVisible = TRUE;
	LONG ExStyle = WS_EX_LAYERED | WS_EX_NOACTIVATE | WS_EX_TOOLWINDOW | WS_EX_TRANSPARENT;
	SetWindowLongW(gWindow, GWL_EXSTYLE, ExStyle);
	SetLayeredWindowAttributes(gWindow, 0, 216, LWA_ALPHA);

	int Width = Info.rcMonitor.right - Info.rcMonitor.left;
	int Height = Info.rcMonitor.bottom - Info.rcMonitor.top;
	SetWindowPos(gWindow, HWND_TOPMOST, Info.rcMonitor.left, Info.rcMonitor.top, Width, Height,
		SWP_SHOWWINDOW | SWP_NOACTIVATE);
	InvalidateRect(gWindow, NULL, FALSE);
}

static void ExecuteCaptureHotkey(DWORD Hotkey)
{
	gRecordingStarted = TRUE;
	gRecordingCaptureMode = Hotkey;
	if (Hotkey == HOT_RECORD_WINDOW)
	{
		CaptureWindow();
	}
	else if (Hotkey == HOT_RECORD_MONITOR)
	{
		CaptureMonitor();
	}
	else if (Hotkey == HOT_RECORD_REGION)
	{
		CaptureRegionInit();
	}
	gRecordingStarted = FALSE;

	// A window or monitor start that returned with no recording failed before
	// the encoder ran. A region overlay that opened successfully is not a
	// failure yet; CaptureRegion reports its own start result later.
	if (!gRecording && (Hotkey != HOT_RECORD_REGION || gRectContext == NULL))
	{
		Tray__SetProblem(L"recording did not start");
	}
}

static void CancelDelayedCapture(void)
{
	if (gPendingCaptureHotkey || gStartDelayOverlayVisible)
	{
		gPendingCaptureHotkey = 0;
		gStartDelayRemaining = 0;
		KillTimer(gWindow, CAMSTUDIO_START_DELAY_TIMER);
		HideStartDelayOverlay();
		UpdateRecordingTrayTitle();
	}
}

static void StartCaptureOrDelay(DWORD Hotkey)
{
	if (gConfig.ShowPreflight && !gCliOneShot)
	{
		Preflight_ShowForHotkey(Hotkey);
		return;
	}

	DWORD Delay = min(5, gConfig.StartDelaySec);
	if (Delay == 0)
	{
		ExecuteCaptureHotkey(Hotkey);
		return;
	}

	gPendingCaptureHotkey = Hotkey;
	gStartDelayRemaining = Delay;
	SetTimer(gWindow, CAMSTUDIO_START_DELAY_TIMER, CAMSTUDIO_START_DELAY_INTERVAL, NULL);
	ShowStartDelayOverlay(Hotkey);

	WCHAR Text[128];
	StrFormat(Text, L"Starting %ls capture in %u...", CaptureHotkeyName(Hotkey), Delay);
	UpdateTrayTitle(Text);
}

static void ShowHotkeyConflictMessage(void)
{
	WCHAR Text[512];
	if (gHotkeyRegisterErrors[0])
	{
		StrFormat(Text,
			L"Cannot register CamStudio keyboard shortcuts.\nConflicting keys: %ls\nPlease adjust these shortcuts in Settings.",
			gHotkeyRegisterErrors);
	}
	else
	{
		StrCpyW(Text, L"Cannot register CamStudio keyboard shortcuts.\nPlease adjust the settings.");
	}
	CamStudio_ShowMessage(Text, CAMSTUDIO_TITLE, MB_ICONEXCLAMATION);
}

static BOOL RegisterConfiguredHotkey(int HotkeyId, DWORD Shortcut, LPCWSTR Name)
{
	if (Shortcut == 0)
	{
		return TRUE;
	}

	if (RegisterHotKey(gWindow, HotkeyId, HOT_GET_MOD(Shortcut), HOT_GET_KEY(Shortcut)))
	{
		return TRUE;
	}

	if (gHotkeyRegisterErrors[0] != 0)
	{
		StrCatW(gHotkeyRegisterErrors, L", ");
	}
	StrCatW(gHotkeyRegisterErrors, Name);
	return FALSE;
}

void DisableHotKeys(void)
{
	UnregisterHotKey(gWindow, HOT_RECORD_MONITOR);
	UnregisterHotKey(gWindow, HOT_RECORD_WINDOW);
	UnregisterHotKey(gWindow, HOT_RECORD_REGION);
	UnregisterHotKey(gWindow, HOT_RECORD_PAUSE);
}

BOOL EnableHotKeys(void)
{
	BOOL Success = TRUE;
	gHotkeyRegisterErrors[0] = 0;
	Success = RegisterConfiguredHotkey(HOT_RECORD_MONITOR, gConfig.ShortcutMonitor, L"Capture Monitor") && Success;
	Success = RegisterConfiguredHotkey(HOT_RECORD_WINDOW, gConfig.ShortcutWindow, L"Capture Window") && Success;
	Success = RegisterConfiguredHotkey(HOT_RECORD_REGION, gConfig.ShortcutRegion, L"Capture Region") && Success;
	Success = RegisterConfiguredHotkey(HOT_RECORD_PAUSE, gConfig.ShortcutPause, L"Pause / Resume") && Success;
	return Success;
}

static void AdjustRectSizeMultipleOf2(int Adjust, int Ref)
{
	int W = gRectSelection[Ref].x - gRectSelection[Adjust].x;
	W = (W + (W > 0)) & ~1;
	gRectSelection[Adjust].x = gRectSelection[Ref].x - W;

	int H = gRectSelection[Ref].y - gRectSelection[Adjust].y;
	H = (H + (H > 0)) & ~1;
	gRectSelection[Adjust].y = gRectSelection[Ref].y - H;
}

static LRESULT CALLBACK WindowProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	if (Message == WM_CREATE)
	{
		HR(BufferedPaintInit());
		AddTrayIcon(Window);
		return 0;
	}
	else if (Message == WM_DESTROY)
	{
		gAppClosing = TRUE;
		Preflight_Close();
		CancelDelayedCapture();
		Hud_Close();
		if (gRecording)
		{
			StopRecording();
		}
		// If a producer could not be stopped, a worker thread may still be
		// inside a lock or client we would otherwise tear down. Do not join it:
		// quit and let process exit reclaim everything.
		if (gStopUnsafeToJoinWorkers)
		{
			Cloud__Shutdown();
			RemoveTrayIcon(Window);
			PostQuitMessage(0);
			return 0;
		}
		gAudioEncodeThreadStop = TRUE;
		gVideoUpdateThreadStop = TRUE;
		if (gAudioEncodeEvent)
		{
			SetEvent(gAudioEncodeEvent);
		}
		if (gVideoUpdateEvent)
		{
			SetEvent(gVideoUpdateEvent);
		}
		if (gAudioEncodeThread)
		{
			WaitForSingleObject(gAudioEncodeThread, INFINITE);
			CloseHandle(gAudioEncodeThread);
			gAudioEncodeThread = NULL;
		}
		if (gVideoUpdateThread)
		{
			WaitForSingleObject(gVideoUpdateThread, INFINITE);
			CloseHandle(gVideoUpdateThread);
			gVideoUpdateThread = NULL;
		}
		if (gAudioEncodeEvent)
		{
			CloseHandle(gAudioEncodeEvent);
			gAudioEncodeEvent = NULL;
		}
		if (gVideoUpdateEvent)
		{
			CloseHandle(gVideoUpdateEvent);
			gVideoUpdateEvent = NULL;
		}
		DeleteCriticalSection(&gAudioEncodeLock);
		DeleteCriticalSection(&gVideoEncodeLock);
		Cloud__Shutdown();
		RemoveTrayIcon(Window);
		PostQuitMessage(0);
		return 0;
	}
	else if (Message == WM_CLOSE)
	{
		if (gRectContext)
		{
			gRectSelectForPreflight = FALSE;
			CaptureRegionDone();
			return 0;
		}
		if (Cloud__HandleClose(Window))
		{
			return 0;
		}
		DestroyWindow(Window);
		return 0;
	}
	else if (Message == WM_CAMSTUDIO_CLOUD_PROMPT)
	{
		Cloud__HandleResumePrompt(Window);
		return 0;
	}
	else if (Message == WM_QUERYENDSESSION)
	{
		Cloud__OnQueryEndSession();
		return TRUE;
	}
	else if (Message == WM_ENDSESSION)
	{
		if (WParam)
		{
			Cloud__OnEndSession();
			DestroyWindow(Window);
		}
		return 0;
	}
	else if (Message == WM_ACTIVATEAPP)
	{
		if (gRectContext)
		{
			if (WParam == FALSE)
			{
				if (gRectSelectForPreflight)
				{
					Preflight__CancelRegionSelect();
				}
				else
				{
					CaptureRegionDone();
				}
				return 0;
			}
		}
	}
	else if (Message == WM_KEYDOWN)
	{
		if (gRectContext)
		{
			if (WParam == VK_ESCAPE)
			{
				if (gRectSelectForPreflight)
				{
					Preflight__CancelRegionSelect();
				}
				else
				{
					CaptureRegionDone();
				}
				return 0;
			}
			else if (WParam == VK_RETURN)
			{
				if (gRectSelected)
				{
					if (gRectSelectForPreflight)
					{
						HMONITOR Monitor = gRectMonitor;
						RECT Rect =
						{
							.left = min(gRectSelection[0].x, gRectSelection[1].x),
							.top = min(gRectSelection[0].y, gRectSelection[1].y),
							.right = max(gRectSelection[0].x, gRectSelection[1].x),
							.bottom = max(gRectSelection[0].y, gRectSelection[1].y),
						};
						gRectSelectForPreflight = FALSE;
						CaptureRegionDone();
						gPreflightMode = HOT_RECORD_REGION;
						gPreflightMonitor = Monitor;
						gPreflightRegion = Rect;
						gPreflightRegionSelected = TRUE;
						Preflight_Show();
					}
					else
					{
						CaptureRegion();
					}
				}
				return 0;
			}
		}
	}
	else if (Message == WM_LBUTTONDOWN)
	{
		if (gRectContext)
		{
			if (gRectSetSize[0])
			{
				gRectSetSizeClick = TRUE;
				gRectSelection[1].x = gRectSelection[0].x + gRectSetSize[0];
				gRectSelection[1].y = gRectSelection[0].y + gRectSetSize[1];
				InvalidateRect(Window, NULL, FALSE);
			}
			else
			{
				int X = GET_X_LPARAM(LParam);
				int Y = GET_Y_LPARAM(LParam);

				int Resize = gRectSelected ? GetPointResize(X, Y) : CAMSTUDIO_RESIZE_NONE;
				if (Resize == CAMSTUDIO_RESIZE_NONE)
				{
					// inital rectangle will be empty
					gRectSelection[0].x = gRectSelection[1].x = X;
					gRectSelection[0].y = gRectSelection[1].y = Y;
					gRectSelected = FALSE;

					InvalidateRect(Window, NULL, FALSE);
				}
				else
				{
					// resizing direction
					gRectMousePos = (POINT){ X, Y };
				}

				gRectResize = Resize;
				SetCapture(Window);
			}
			return 0;
		}
	}
	else if (Message == WM_LBUTTONUP)
	{
		if (gRectContext)
		{
			if (gRectSetSizeClick)
			{
				gRectSetSizeClick = FALSE;
			}
			else
			{
				if (gRectSelected)
				{
					// fix the selected rectangle coordinates, so next resizing starts on the correct side
					int X0 = min(gRectSelection[0].x, gRectSelection[1].x);
					int Y0 = min(gRectSelection[0].y, gRectSelection[1].y);
					int X1 = max(gRectSelection[0].x, gRectSelection[1].x);
					int Y1 = max(gRectSelection[0].y, gRectSelection[1].y);
					gRectSelection[0] = (POINT){ X0, Y0 };
					gRectSelection[1] = (POINT){ X1, Y1 };
				}
				ReleaseCapture();
			}
			return 0;
		}
	}
	else if (Message == WM_MOUSEMOVE)
	{
		if (gRectContext)
		{
			int X = GET_X_LPARAM(LParam);
			int Y = GET_Y_LPARAM(LParam);

			if (gRectSetSize[0])
			{
				SetCursor(gCursorClick);
				InvalidateRect(Window, NULL, FALSE);
			}
			else if (gRectSetSizeClick)
			{
				InvalidateRect(Window, NULL, FALSE);
			}
			else if (WParam & MK_LBUTTON)
			{
				BOOL Update = FALSE;

				if (gRectResize == CAMSTUDIO_RESIZE_TL || gRectResize == CAMSTUDIO_RESIZE_L || gRectResize == CAMSTUDIO_RESIZE_BL)
				{
					// left moved
					gRectSelection[0].x = X;
					AdjustRectSizeMultipleOf2(0, 1);
					Update = TRUE;
				}
				else if (gRectResize == CAMSTUDIO_RESIZE_TR || gRectResize == CAMSTUDIO_RESIZE_R || gRectResize == CAMSTUDIO_RESIZE_BR)
				{
					// right moved
					gRectSelection[1].x = X;
					AdjustRectSizeMultipleOf2(1, 0);
					Update = TRUE;
				}

				if (gRectResize == CAMSTUDIO_RESIZE_TL || gRectResize == CAMSTUDIO_RESIZE_T || gRectResize == CAMSTUDIO_RESIZE_TR)
				{
					// top moved
					gRectSelection[0].y = Y;
					AdjustRectSizeMultipleOf2(0, 1);
					Update = TRUE;
				}
				else if (gRectResize == CAMSTUDIO_RESIZE_BL || gRectResize == CAMSTUDIO_RESIZE_B || gRectResize == CAMSTUDIO_RESIZE_BR)
				{
					// bottom moved
					gRectSelection[1].y = Y;
					AdjustRectSizeMultipleOf2(1, 0);
					Update = TRUE;
				}

				if (gRectResize == CAMSTUDIO_RESIZE_M)
				{
					// if moving whole rectangle update both
					int DX = X - gRectMousePos.x;
					int DY = Y - gRectMousePos.y;
					gRectMousePos = (POINT){ X, Y };

					gRectSelection[0].x += DX;
					gRectSelection[0].y += DY;
					gRectSelection[1].x += DX;
					gRectSelection[1].y += DY;

					Update = TRUE;
				}
				else if (gRectResize == CAMSTUDIO_RESIZE_NONE)
				{
					// no resize means we're selecting initial rectangle
					gRectSelection[1].x = X;
					gRectSelection[1].y = Y;
					AdjustRectSizeMultipleOf2(1, 0);
					if (gRectSelection[0].x != gRectSelection[1].x && gRectSelection[0].y != gRectSelection[1].y)
					{
						// when we have non-zero size rectangle, we're good with initial stage
						gRectSelected = TRUE;
						Update = TRUE;
					}
				}

				if (Update)
				{
					InvalidateRect(Window, NULL, FALSE);
				}
			}
			else
			{
				int Resize = gRectSelected ? GetPointResize(X, Y) : CAMSTUDIO_RESIZE_NONE;
				SetCursor(gCursorResize[Resize]);

				if (Resize == CAMSTUDIO_RESIZE_NONE)
				{
					// in case hovering over resize text
					InvalidateRect(Window, NULL, FALSE);
				}
			}

			return 0;
		}
	}
	else if (Message == WM_TIMER)
	{
		if (WParam == CAMSTUDIO_START_DELAY_TIMER)
		{
			if (gPendingCaptureHotkey && !gRecording)
			{
				if (gStartDelayRemaining > 0)
				{
					gStartDelayRemaining--;
				}

				if (gStartDelayRemaining == 0)
				{
					DWORD Hotkey = gPendingCaptureHotkey;
					CancelDelayedCapture();
					ExecuteCaptureHotkey(Hotkey);
				}
				else
				{
					WCHAR Text[128];
					StrFormat(Text, L"Starting %ls capture in %u...", CaptureHotkeyName(gPendingCaptureHotkey), gStartDelayRemaining);
					UpdateTrayTitle(Text);
					if (gStartDelayOverlayVisible)
					{
						InvalidateRect(gWindow, NULL, FALSE);
					}
				}
			}
			else
			{
				CancelDelayedCapture();
			}
			return 0;
		}

		if (gRecording)
		{
			if (WParam == CAMSTUDIO_AUDIO_CAPTURE_TIMER)
			{
				InterlockedExchange(&gAudioEncodeRequested, 1);
				SetEvent(gAudioEncodeEvent);
				return 0;
			}
			else if (WParam == CAMSTUDIO_DISK_GUARD_TIMER)
			{
				CheckDiskGuard();
				return 0;
			}
			else if (WParam == CAMSTUDIO_TRAY_HEALTH_TIMER)
			{
				if (!gRecordingPaused)
				{
					Tray__RefreshStatus();
				}
				return 0;
			}
			else if (WParam == CAMSTUDIO_VIDEO_UPDATE_TIMER)
			{
				if (!gRecordingPaused)
				{
					LARGE_INTEGER Time;
					QueryPerformanceCounter(&Time);
					UINT64 RecordingTime = AdjustRecordingTime(Time.QuadPart);
					InterlockedExchange(&gVideoUpdateRequested, 1);
					if (gVideoUpdateEvent)
					{
						SetEvent(gVideoUpdateEvent);
					}

					// Frame callbacks can stall for long periods (e.g. overlay/protected video);
					// keep timed recording limits enforced by wall-clock time as a fallback.
					UINT64 TimerLimitStart = gRecordingMediaStartTime != 0 ? gRecordingMediaStartTime : gRecordingStartTime;
					if (gConfig.EnableLimitLength && gConfig.LimitLength > 0 && TimerLimitStart != 0)
					{
						UINT64 LengthLimit = (UINT64)gConfig.LimitLength * gTickFreq.QuadPart;
						if (RecordingTime >= TimerLimitStart && RecordingTime - TimerLimitStart >= LengthLimit)
						{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
							AppendStopTrace(L"timer.limit_stop");
#endif
							PostMessageW(gWindow, WM_CAMSTUDIO_STOP_CAPTURE, 0, 0);
						}
					}
				}
				return 0;
			}
		}
	}
	else if (Message == WM_POWERBROADCAST)
	{
		if (WParam == PBT_APMQUERYSUSPEND)
		{
			if (gRecording)
			{
				if (LParam & 1)
				{
					// reject request to suspend when recording
					return BROADCAST_QUERY_DENY;
				}
				else
				{
					// if cannot prevent suspend, need to stop recording
					StopRecording();
				}
			}
			else
			{
				// allow to suspend when not recording
			}
		}
		return TRUE;
	}
	else if (Message == WM_CAMSTUDIO_CLOUD_STATE)
	{
		Tray__RefreshStatus();
		return 0;
	}
	else if (Message == WM_CAMSTUDIO_COMMAND)
	{
		if (LOWORD(LParam) == WM_RBUTTONUP)
		{
			HMENU Menu = CreatePopupMenu();
			Assert(Menu);

			AppendMenuW(Menu, MF_STRING, CMD_CAMSTUDIO, CAMSTUDIO_TITLE);
			AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
			BOOL CloudUploadEnabled = !gRecording && !gCliOneShot && !gAppClosing && Cloud__TrayMenuEnabled();
			AppendMenuW(Menu, MF_STRING | (CloudUploadEnabled ? 0 : MF_DISABLED), CMD_CLOUD_UPLOAD, L"Upload latest recording...");
			AppendMenuW(Menu, MF_SEPARATOR, 0, NULL);
			AppendMenuW(Menu, MF_STRING | (gRecording ? MF_DISABLED : 0), CMD_PREFLIGHT, L"Pre-flight check...");
			AppendMenuW(Menu, MF_STRING | (gRecording ? MF_DISABLED : 0), CMD_CREATE_REPORT, L"Create diagnostic report...");
			AppendMenuW(Menu, MF_STRING | (gRecording ? MF_DISABLED : 0), CMD_SETTINGS, L"Settings");
			AppendMenuW(Menu, MF_STRING, CMD_DONATE, L"Donate");
			AppendMenuW(Menu, MF_STRING, CMD_QUIT, L"Exit");

			POINT Mouse;
			GetCursorPos(&Mouse);

			SetForegroundWindow(Window);
			int Command = TrackPopupMenu(Menu, TPM_RETURNCMD | TPM_NONOTIFY, Mouse.x, Mouse.y, 0, Window, NULL);
			if (Command == CMD_CAMSTUDIO)
			{
				ShellExecuteW(NULL, L"open", CAMSTUDIO_URL, NULL, NULL, SW_SHOWNORMAL);
			}
			else if (Command == CMD_QUIT)
			{
				if (!Cloud__HandleClose(Window))
				{
					DestroyWindow(Window);
				}
			}
			else if (Command == CMD_CLOUD_UPLOAD)
			{
				if (!gRecording && !gCliOneShot && !gAppClosing)
				{
					Cloud__OpenFromTray(Window);
				}
			}
			else if (Command == CMD_PREFLIGHT)
			{
				if (!gRecording)
				{
					Preflight_Show();
				}
			}
			else if (Command == CMD_CREATE_REPORT)
			{
				if (!gRecording && !gCliOneShot && !gAppClosing)
				{
					Report__CreateInteractive();
				}
			}
			else if (Command == CMD_SETTINGS)
			{
				if (Config_ShowDialog(&gConfig))
				{
					Config_Save(&gConfig, gConfigPath);
					DisableHotKeys();
					if (!EnableHotKeys())
					{
						ShowHotkeyConflictMessage();
					}
				}
			}
			else if (Command == CMD_DONATE)
			{
				Config_ShowDonateDialog(Window);
			}

			DestroyMenu(Menu);
		}
		else if (LOWORD(LParam) == WM_LBUTTONDBLCLK)
		{
			if (!gRecording)
			{
				if (Config_ShowDialog(&gConfig))
				{
					Config_Save(&gConfig, gConfigPath);
					DisableHotKeys();
					if (!EnableHotKeys())
					{
						ShowHotkeyConflictMessage();
					}
				}
			}
		}
		else if (LOWORD(LParam) == NIN_BALLOONUSERCLICK)
		{
			// TODO: no idea how to prevent this happening for right-click on tray icon...
			ShowFileInFolder(gRecordingPath);
		}
		return 0;
	}
	else if (Message == WM_HOTKEY)
	{
		if (gRecording)
		{
			if (WParam == HOT_RECORD_PAUSE)
			{
				TogglePauseRecording();
			}
			else
			{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
				AppendStopTrace(L"message.hotkey_stop");
#endif
				PostMessageW(gWindow, WM_CAMSTUDIO_STOP_CAPTURE, 0, 0);
			}
		}
		else if (!gRecordingStarted)
		{
			if (gPreflightWindow != NULL && IsWindow(gPreflightWindow))
			{
				Preflight_Close();
			}
			if (gPendingCaptureHotkey)
			{
				CancelDelayedCapture();
				return 0;
			}

			if (gRectContext == NULL)
			{
				if (WParam == HOT_RECORD_WINDOW || WParam == HOT_RECORD_MONITOR || WParam == HOT_RECORD_REGION)
				{
					StartCaptureOrDelay((DWORD)WParam);
				}
			}
		}
		return 0;
	}
	else if (Message == WM_CAMSTUDIO_TRAY_TITLE)
	{
		if (gRecording)
		{
			return 0;
		}
		return 0;
	}
	else if (Message == WM_CAMSTUDIO_PREFLIGHT_START)
	{
		Preflight__StartPosted(WParam != 0);
		return 0;
	}
	else if (Message == WM_CAMSTUDIO_STOP_CAPTURE)
	{
		if (gRecording)
		{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
			AppendStopTrace(L"message.stop_capture");
#endif
			StopRecording();
		}
		return 0;
	}
	else if (Message == WM_CAMSTUDIO_ALREADY_RUNNING)
	{
		ShowNotification(L"CamStudio is already running!", NULL, NIIF_INFO);
		return 0;
	}
	else if (Message == WM_TASKBARCREATED)
	{
		// in case taskbar was re-created (explorer.exe crashed) add our icon back
		AddTrayIcon(Window);
		return 0;
	}
	else if (Message == WM_ERASEBKGND)
	{
		return 1;
	}
	else if (Message == WM_PAINT)
	{
		PAINTSTRUCT Paint;
		HDC PaintContext = BeginPaint(Window, &Paint);

		HDC Context;
		HPAINTBUFFER BufferedPaint = BeginBufferedPaint(PaintContext, &Paint.rcPaint, BPBF_COMPATIBLEBITMAP, NULL, &Context);
		if (BufferedPaint)
		{
			if (gRectContext)
			{
				{
					int X = Paint.rcPaint.left;
					int Y = Paint.rcPaint.top;
					int W = Paint.rcPaint.right - Paint.rcPaint.left;
					int H = Paint.rcPaint.bottom - Paint.rcPaint.top;

					// draw darkened screenshot
					BitBlt(Context, X, Y, W, H, gRectDarkContext, X, Y, SRCCOPY);
				}

				if (gRectSelected)
				{
					// draw selected rectangle
					int X0 = min(gRectSelection[0].x, gRectSelection[1].x);
					int Y0 = min(gRectSelection[0].y, gRectSelection[1].y);
					int X1 = max(gRectSelection[0].x, gRectSelection[1].x);
					int Y1 = max(gRectSelection[0].y, gRectSelection[1].y);
					BitBlt(Context, X0, Y0, X1 - X0, Y1 - Y0, gRectContext, X0, Y0, SRCCOPY);

					RECT Rect = { X0 - 1, Y0 - 1, X1 + 1, Y1 + 1 };
					FrameRect(Context, &Rect, GetStockObject(WHITE_BRUSH));

					WCHAR Text[128];
					int TextLength = StrFormat(Text, L"%d x %d", X1 - X0, Y1 - Y0);

					SelectObject(Context, gFontBold);
					SetTextAlign(Context, TA_TOP | TA_RIGHT);
					SetTextColor(Context, RGB(255, 255, 255));
					SetBkMode(Context, TRANSPARENT);
					ExtTextOutW(Context, X1, Y1, 0, NULL, Text, TextLength, NULL);

					SelectObject(Context, gFontBold);
					SetTextAlign(Context, TA_BOTTOM | TA_LEFT);
					SetTextColor(Context, RGB(255, 255, 255));

					const WCHAR TextResize[] = L"Resize:  ";

					SIZE Size;
					GetTextExtentPoint32W(Context, TextResize, _countof(TextResize) - 1, &Size);
					ExtTextOutW(Context, X0, Y0, 0, NULL, TextResize, _countof(TextResize) - 1, NULL);

					int X = X0;
					SelectObject(Context, gFont);

					POINT CursorPos;
					GetCursorPos(&CursorPos);
					ScreenToClient(Window, &CursorPos);

					gRectSetSize[0] = gRectSetSize[1] = 0;

					int Sizes[][2] = { { 800, 600 }, { 1280, 720 }, { 1920, 1080 }, { 2560, 1440 } };
					for (int i=0; i<_countof(Sizes); i++)
					{
						X += Size.cx;

						TextLength = StrFormat(Text, L"%dx%d  ", Sizes[i][0], Sizes[i][1]);
						GetTextExtentPoint32W(Context, Text, TextLength, &Size);

						RECT Rect = { X, Y0 - Size.cy, X + Size.cx, Y0 };
						BOOL Hovering = PtInRect(&Rect, CursorPos);
						SetTextColor(Context, Hovering ? RGB(255, 255, 255) : RGB(192, 192, 192));
						ExtTextOutW(Context, X, Y0, 0, NULL, Text, TextLength, NULL);

						if (Hovering)
						{
							gRectSetSize[0] = Sizes[i][0];
							gRectSetSize[1] = Sizes[i][1];
							SetCursor(gCursorClick);
						}
					}
				}
				else
				{
					// draw initial message when no rectangle is selected
					SelectObject(Context, gFont);
					SelectObject(Context, GetStockObject(DC_PEN));
					SelectObject(Context, GetStockObject(DC_BRUSH));

					const WCHAR Line1[] = L"Select region with the mouse and press ENTER to start capture.";
					const WCHAR Line2[] = L"Press ESC to cancel.";

					const WCHAR* Lines[] = { Line1, Line2 };
					const int LineLengths[] = { _countof(Line1) - 1, _countof(Line2) - 1 };
					int Widths[_countof(Lines)];
					int Height;

					int TotalWidth = 0;
					int TotalHeight = 0;
					for (int i = 0; i < _countof(Lines); i++)
					{
						SIZE Size;
						GetTextExtentPoint32W(Context, Lines[i], LineLengths[i], &Size);
						Widths[i] = Size.cx;
						Height = Size.cy;
						TotalWidth = max(TotalWidth, Size.cx);
						TotalHeight += Size.cy;
					}
					TotalWidth += 2 * Height;
					TotalHeight += Height;

					int MsgX = (gRectWidth - TotalWidth) / 2;
					int MsgY = (gRectHeight - TotalHeight) / 2;

					SetDCPenColor(Context, RGB(255, 255, 255));
					SetDCBrushColor(Context, RGB(0, 0, 128));
					Rectangle(Context, MsgX, MsgY, MsgX + TotalWidth, MsgY + TotalHeight);

					SetTextAlign(Context, TA_TOP | TA_CENTER);
					SetTextColor(Context, RGB(255, 255, 0));
					SetBkMode(Context, TRANSPARENT);
					int Y = MsgY + Height / 2;
					int X = gRectWidth / 2;
					for (int i = 0; i < _countof(Lines); i++)
					{
						ExtTextOutW(Context, X, Y, 0, NULL, Lines[i], LineLengths[i], NULL);
						Y += Height;
					}
				}
			}
			else
			{
				if (gStartDelayOverlayVisible && gStartDelayRemaining > 0)
				{
					RECT Rect;
					GetClientRect(Window, &Rect);
					FillRect(Context, &Rect, GetStockObject(BLACK_BRUSH));

					SetBkMode(Context, TRANSPARENT);

					int Side = min(Rect.right - Rect.left, Rect.bottom - Rect.top);
					int NumberSize = max(72, Side / 3);
					int HeaderSize = max(28, NumberSize / 7);
					int HintSize = max(22, NumberSize / 9);
					HFONT NumberFont = CreateFontW(-NumberSize, 0, 0, 0, FW_BOLD,
						FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
						CLEARTYPE_QUALITY, DEFAULT_PITCH, CAMSTUDIO_UI_FONT);
					HFONT HeaderFont = CreateFontW(-HeaderSize, 0, 0, 0, FW_BOLD,
						FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
						CLEARTYPE_QUALITY, DEFAULT_PITCH, CAMSTUDIO_UI_FONT);
					HFONT HintFont = CreateFontW(-HintSize, 0, 0, 0, FW_SEMIBOLD,
						FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
						CLEARTYPE_QUALITY, DEFAULT_PITCH, CAMSTUDIO_UI_FONT);
					Assert(NumberFont);
					Assert(HeaderFont);
					Assert(HintFont);

					WCHAR Countdown[16];
					StrFormat(Countdown, L"%u", gStartDelayRemaining);
					int CenterY = Rect.top + (Rect.bottom - Rect.top) / 2;
					int HeaderGap = max(18, HeaderSize / 2);
					int HintGap = max(18, HintSize / 2);

					RECT HeaderRect = Rect;
					HeaderRect.bottom = CenterY - NumberSize / 2 - HeaderGap;
					HGDIOBJ OldFont = SelectObject(Context, HeaderFont);
					SetTextColor(Context, RGB(255, 235, 96));
					DrawTextW(Context, L"Recording starts in", -1, &HeaderRect, DT_CENTER | DT_BOTTOM | DT_SINGLELINE);
					SelectObject(Context, OldFont);

					RECT NumberRect = Rect;
					OldFont = SelectObject(Context, NumberFont);
					SetTextColor(Context, RGB(255, 255, 255));
					DrawTextW(Context, Countdown, -1, &NumberRect, DT_CENTER | DT_VCENTER | DT_SINGLELINE);
					SelectObject(Context, OldFont);

					RECT HintRect = Rect;
					HintRect.top = CenterY + NumberSize / 2 + HintGap;
					OldFont = SelectObject(Context, HintFont);
					SetTextColor(Context, RGB(224, 224, 224));
					DrawTextW(Context, L"Press capture hotkey again to cancel", -1, &HintRect, DT_CENTER | DT_TOP | DT_SINGLELINE);
					SelectObject(Context, OldFont);

					DeleteObject(NumberFont);
					DeleteObject(HeaderFont);
					DeleteObject(HintFont);
				}
				else
				{
					RECT Rect;
					GetClientRect(Window, &Rect);

					HBRUSH BorderBrush = CreateSolidBrush(RGB(255, 255, 0));
					Assert(BorderBrush);
					FillRect(Context, &Rect, BorderBrush);
					DeleteObject(BorderBrush);

					Rect.left += CAMSTUDIO_RECT_BORDER;
					Rect.top += CAMSTUDIO_RECT_BORDER;
					Rect.right -= CAMSTUDIO_RECT_BORDER;
					Rect.bottom -= CAMSTUDIO_RECT_BORDER;

					HBRUSH ColorKeyBrush = CreateSolidBrush(RGB(255, 0, 255));
					Assert(ColorKeyBrush);
					FillRect(Context, &Rect, ColorKeyBrush);
					DeleteObject(ColorKeyBrush);

					FrameRect(Context, &Rect, GetStockObject(BLACK_BRUSH));
				}
			}

			EndBufferedPaint(BufferedPaint, TRUE);
		}

		EndPaint(Window, &Paint);
		return 0;
	}

	return DefWindowProcW(Window, Message, WParam, LParam);
}

static bool OnCaptureFrame(ScreenCapture* Capture, ScreenCaptureFrame* Frame)
{
	if (Frame == NULL)
	{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		AppendStopTrace(L"frame.null");
#endif
		PostMessageW(gWindow, WM_CAMSTUDIO_STOP_CAPTURE, 0, 0);
		return true;
	}

	if (!gRecording)
	{
		return true;
	}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	UINT64 DiagFrameEnter = NowQpc();
#endif

	UINT64 FrameTime;
	BOOL DoEncode = TRUE;
	BOOL GateSkip = FALSE;
	BOOL TrackAdaptive = FALSE;
	DWORD LimitFramerate;

	EnterCriticalSection(&gVideoEncodeLock);
	if (!gRecording || gRecordingPaused)
	{
		LeaveCriticalSection(&gVideoEncodeLock);
		return true;
	}

	FrameTime = AdjustRecordingTime(Frame->Time);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	if (gDiagFrameCallbackLastTime != 0 && FrameTime > gDiagFrameCallbackLastTime)
	{
		UINT64 Gap = FrameTime - gDiagFrameCallbackLastTime;
		if (Gap > gDiagFrameCallbackMaxGap)
		{
			gDiagFrameCallbackMaxGap = Gap;
		}
	}
	gDiagFrameCallbackLastTime = FrameTime;
	gDiagFrameCallbackCount++;
#endif

	ApplyAudioPressureGovernor();

	LimitFramerate = gRecordingLimitFramerate;
	if (gConfig.EnableAdaptiveGovernor && gRecordingAdaptiveFramerate > 0)
	{
		LimitFramerate = gRecordingAdaptiveFramerate;
	}
	if (LimitFramerate != 0)
	{
		if (LimitFramerate != gRecordingEncodeFramerate)
		{
			// gRecordingNextEncode is kept in frame times of the current rate.
			// When the governor changes the rate, move the schedule into the new
			// units at this frame. Without this, the gate below compares a value
			// built at the old rate against the new rate and rejects every frame
			// until wall-clock time catches up - a freeze of roughly
			// elapsed * (old rate / new rate - 1) seconds.
			gRecordingNextEncode = FrameTime * LimitFramerate;
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
			{
				WCHAR Text[96];
				if (gRecordingEncodeFramerate != 0)
				{
					StrFormat(Text, L"encoder.rate_change %u->%u", gRecordingEncodeFramerate, LimitFramerate);
				}
				else
				{
					StrFormat(Text, L"encoder.rate_start %u", LimitFramerate);
				}
				AppendStopTrace(Text);
			}
#endif
			gRecordingEncodeFramerate = LimitFramerate;
			// Judge the new rate on its own window, not on numbers collected
			// while the old rate was in force.
			ResetAdaptiveWindow();
		}

		if (FrameTime * LimitFramerate < gRecordingNextEncode)
		{
			DoEncode = FALSE;
			GateSkip = TRUE;
		}
		else
		{
			gRecordingNextEncode += gTickFreq.QuadPart;
		}
	}

	if (HasActiveAudioCapture() && GetAudioBufferPressurePercent() >= 75)
	{
		DoEncode = FALSE;
	}

	// ignore frames if it comes from the past
	if (FrameTime <= gRecordingLastFrame)
	{
		DoEncode = FALSE;
	}
	gRecordingLastFrame = FrameTime;
	TrackAdaptive = gConfig.EnableAdaptiveGovernor && gRecordingAdaptiveFramerate > 0;
	LeaveCriticalSection(&gVideoEncodeLock);

	BOOL Dropped = FALSE;
	BOOL WriteFailed = FALSE;
	if (DoEncode)
	{
		BeginVideoEncoderWork(&gVideoFrameEncodeBusyCount);
		// GPU copy/resize/convert only. The writer call is queued for the
		// encoder thread, so this can never block on MF.
		if (!Encoder_NewFrame(&gEncoder, Frame->Texture, Frame->Rect, FrameTime, gTickFreq.QuadPart))
		{
			// TODO: maybe highlight tray icon when droppped frames are increasing too much?
			gRecordingDroppedFrames++;
			Dropped = TRUE;
		}
		else if (gRecordingMediaStartTime == 0)
		{
			// The first picture is in the encoder. A timed recording counts its
			// length from here, not from the button press, so capture startup
			// does not eat part of a short recording.
			gRecordingMediaStartTime = FrameTime;
		}
		WriteFailed = InterlockedCompareExchange(&gEncoder.WriteFailed, 0, 0) != 0;
		if (WriteFailed)
		{
			// Record it before releasing the busy count: stop reads this flag
			// only after the count reaches zero.
			InterlockedExchange(&gRecordingWriteFailed, 1);
		}
		EndVideoEncoderWork(&gVideoFrameEncodeBusyCount);
	}
	if (WriteFailed)
	{
		HandleEncoderWriteFailure();
	}

	if (TrackAdaptive)
	{
		EnterCriticalSection(&gVideoEncodeLock);
		if (gConfig.EnableAdaptiveGovernor && gRecordingAdaptiveFramerate > 0)
		{
			if (gRecordingAdaptiveWindowStart == 0)
			{
				gRecordingAdaptiveWindowStart = FrameTime;
			}
			gRecordingAdaptiveWindowCallbacks++;
			if (DoEncode)
			{
				gRecordingAdaptiveWindowEncodes++;
			}
			if (GateSkip)
			{
				gRecordingAdaptiveWindowGateSkips++;
			}
			if (Dropped)
			{
				gRecordingAdaptiveWindowEncoderDrops++;
			}

			UINT64 Elapsed = FrameTime - gRecordingAdaptiveWindowStart;
			if (Elapsed >= (UINT64)ADAPTIVE_WINDOW_SECONDS * gTickFreq.QuadPart)
			{
				if (gRecordingAdaptiveWindowCallbacks > 0)
				{
					DWORD Callbacks = gRecordingAdaptiveWindowCallbacks;
					DWORD Encodes = gRecordingAdaptiveWindowEncodes;
					DWORD GateSkips = gRecordingAdaptiveWindowGateSkips;
					DWORD EncoderDrops = gRecordingAdaptiveWindowEncoderDrops;
					DWORD Rate = gRecordingAdaptiveFramerate;

					// A skip caused by the chosen rate being below the desktop
					// refresh is expected: that is what a frame limit does. Only
					// skips beyond the chosen rate's share mean the recording is
					// really falling behind, so only those count as drops here.
					DWORD ExpectedEncodes = (DWORD)((UINT64)Rate * Elapsed / (UINT64)gTickFreq.QuadPart);
					if (ExpectedEncodes > Callbacks)
					{
						ExpectedEncodes = Callbacks;
					}
					DWORD ExpectedSkips = Callbacks - ExpectedEncodes;
					DWORD UnexpectedSkips = GateSkips > ExpectedSkips ? GateSkips - ExpectedSkips : 0;
					DWORD Drops = EncoderDrops + UnexpectedSkips;
					float DropRatio = (float)Drops / (float)Callbacks;
					// While audio is backed up, recovery would only fight the
					// audio clamp; let the buffer clear first.
					BOOL AudioPressure = HasActiveAudioCapture() && GetAudioBufferPressurePercent() >= 50;
					LPCWSTR Action = L"hold";

					if (DropRatio > ADAPTIVE_DROP_LOWER_THRESHOLD && Rate > gRecordingAdaptiveMinFramerate)
					{
						DWORD Step = max(1, Rate / 10);
						DWORD Next = Rate > Step ? Rate - Step : gRecordingAdaptiveMinFramerate;
						gRecordingAdaptiveFramerate = max(gRecordingAdaptiveMinFramerate, Next);
						Action = L"down";
					}
					else if (DropRatio < ADAPTIVE_CLEAN_RAISE_THRESHOLD &&
						Rate < gRecordingAdaptiveMaxFramerate && !AudioPressure)
					{
						// Close part of the gap each clean window, so recovering
						// from the floor takes seconds instead of minutes.
						DWORD Gap = gRecordingAdaptiveMaxFramerate - Rate;
						DWORD Step = max(1, Gap / ADAPTIVE_RECOVER_DIVISOR);
						gRecordingAdaptiveFramerate = min(gRecordingAdaptiveMaxFramerate, Rate + Step);
						Action = L"up";
					}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
					{
						WCHAR Text[256];
						StrFormat(Text,
							L"encoder.governor rate=%u callbacks=%u encoded=%u gate=%u unexpected=%u drops=%u ratio=%u%% audio=%u action=%ls",
							Rate, Callbacks, Encodes, GateSkips, UnexpectedSkips, Drops,
							(unsigned)(DropRatio * 100.0f + 0.5f), AudioPressure ? 1u : 0u, Action);
						AppendStopTrace(Text);
					}
#endif

					// The gate rescales the frame schedule on the next callback;
					// this makes that callback start the new window as well.
					ResetAdaptiveWindow();
				}
				else
				{
					gRecordingAdaptiveWindowStart = FrameTime;
				}
			}
		}
		LeaveCriticalSection(&gVideoEncodeLock);
	}

	if ((gConfig.EnableLimitLength && gConfig.LimitLength > 0) ||
		(gConfig.EnableLimitSize && gConfig.LimitSize > 0))
	{
		BOOL Stop = FALSE;

		if (gConfig.EnableLimitLength && gConfig.LimitLength > 0)
		{
			// Count from the first picture once there is one; before that, from
			// the wall-clock start so a capture that never delivers still stops.
			UINT64 LimitStart = gRecordingMediaStartTime != 0 ? gRecordingMediaStartTime : gRecordingStartTime;
			if (LimitStart != 0 && FrameTime >= LimitStart &&
				FrameTime - LimitStart >= (UINT64)(gConfig.LimitLength * gTickFreq.QuadPart))
			{
				Stop = TRUE;
			}
		}
		if (gConfig.EnableLimitSize && gConfig.LimitSize > 0 && !Stop)
		{
			UINT64 FileSize;
			DWORD Bitrate, LengthMsec;
			// Snapshot written by the encoder thread; never a writer call here.
			Encoder_GetStatsSnapshot(&gEncoder, &Bitrate, &LengthMsec, &FileSize);

			// reserve 0.5% for mp4 format overhead (probably an overestimate)
			if (1000 * FileSize >= (995ULL * gConfig.LimitSize) << 20)
			{
				Stop = TRUE;
			}
		}

		if (Stop)
		{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
			AppendStopTrace(L"frame.limit_stop");
#endif
			PostMessageW(gWindow, WM_CAMSTUDIO_STOP_CAPTURE, 0, 0);
			return true;
		}
	}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	{
		UINT64 DiagFrameWork = NowQpc() - DiagFrameEnter;
		gDiagFrameWorkTotal += DiagFrameWork;
		gDiagFrameWorkCount++;
		if (gDiagFrameLastEnter != 0 && DiagFrameEnter > gDiagFrameLastEnter)
		{
			gDiagFrameIntervalTotal += DiagFrameEnter - gDiagFrameLastEnter;
		}
		gDiagFrameLastEnter = DiagFrameEnter;
	}
#endif
	return true;
}

static BOOL ParseCliUnsigned(LPCWSTR Text, DWORD MaxValue, DWORD* Value)
{
	if (Text == NULL || Text[0] == 0)
	{
		return FALSE;
	}

	WCHAR* End = NULL;
	unsigned long Parsed = wcstoul(Text, &End, 10);
	if (*End != 0 || Parsed > MaxValue)
	{
		return FALSE;
	}

	*Value = (DWORD)Parsed;
	return TRUE;
}

static BOOL ParseCommandLineOptions(void)
{
	int ArgCount = 0;
	LPWSTR* Args = CommandLineToArgvW(GetCommandLineW(), &ArgCount);
	if (!Args)
	{
		return TRUE;
	}

	BOOL HaveCliArgs = FALSE;
	BOOL HaveMode = FALSE;
	DWORD CliMode = HOT_RECORD_MONITOR;
	WCHAR CliOutputPath[MAX_PATH] = { 0 };

	for (int Index = 1; Index < ArgCount; Index++)
	{
		LPCWSTR Arg = Args[Index];
		if (StrCmpIW(Arg, L"--mode") == 0)
		{
			HaveCliArgs = TRUE;
			if (++Index >= ArgCount)
			{
				LocalFree(Args);
				gExitCode = 1;
				return FALSE;
			}

			LPCWSTR Value = Args[Index];
			if (StrCmpIW(Value, L"monitor") == 0)
			{
				CliMode = HOT_RECORD_MONITOR;
			}
			else if (StrCmpIW(Value, L"window") == 0)
			{
				CliMode = HOT_RECORD_WINDOW;
			}
			else if (StrCmpIW(Value, L"region") == 0)
			{
				CliMode = HOT_RECORD_REGION;
			}
			else
			{
				LocalFree(Args);
				gExitCode = 1;
				return FALSE;
			}
			HaveMode = TRUE;
		}
		else if (StrCmpIW(Arg, L"--duration") == 0)
		{
			HaveCliArgs = TRUE;
			if (++Index >= ArgCount || !ParseCliUnsigned(Args[Index], 86400, &gCliDurationSec))
			{
				LocalFree(Args);
				gExitCode = 1;
				return FALSE;
			}
		}
		else if (StrCmpIW(Arg, L"--output") == 0)
		{
			HaveCliArgs = TRUE;
			if (++Index >= ArgCount || Args[Index][0] == 0 || lstrlenW(Args[Index]) >= _countof(CliOutputPath))
			{
				LocalFree(Args);
				gExitCode = 1;
				return FALSE;
			}
			StrCpyNW(CliOutputPath, Args[Index], _countof(CliOutputPath));
		}
		else if (StrCmpIW(Arg, L"--audio") == 0)
		{
			HaveCliArgs = TRUE;
			if (++Index >= ArgCount)
			{
				LocalFree(Args);
				gExitCode = 1;
				return FALSE;
			}

			LPCWSTR Value = Args[Index];
			gCliSystemAudioOverride = TRUE;
			if (StrCmpIW(Value, L"on") == 0 || StrCmpIW(Value, L"1") == 0)
			{
				gCliSystemAudioEnabled = TRUE;
			}
			else if (StrCmpIW(Value, L"off") == 0 || StrCmpIW(Value, L"0") == 0)
			{
				gCliSystemAudioEnabled = FALSE;
			}
			else
			{
				LocalFree(Args);
				gExitCode = 1;
				return FALSE;
			}
		}
		else if (StrCmpIW(Arg, L"--system-audio") == 0)
		{
			HaveCliArgs = TRUE;
			if (++Index >= ArgCount)
			{
				LocalFree(Args);
				gExitCode = 1;
				return FALSE;
			}

			LPCWSTR Value = Args[Index];
			gCliSystemAudioOverride = TRUE;
			if (StrCmpIW(Value, L"on") == 0 || StrCmpIW(Value, L"1") == 0)
			{
				gCliSystemAudioEnabled = TRUE;
			}
			else if (StrCmpIW(Value, L"off") == 0 || StrCmpIW(Value, L"0") == 0)
			{
				gCliSystemAudioEnabled = FALSE;
			}
			else
			{
				LocalFree(Args);
				gExitCode = 1;
				return FALSE;
			}
		}
		else if (StrCmpIW(Arg, L"--mic") == 0)
		{
			HaveCliArgs = TRUE;
			if (++Index >= ArgCount)
			{
				LocalFree(Args);
				gExitCode = 1;
				return FALSE;
			}

			LPCWSTR Value = Args[Index];
			gCliMicOverride = TRUE;
			if (StrCmpIW(Value, L"on") == 0 || StrCmpIW(Value, L"1") == 0)
			{
				gCliMicEnabled = TRUE;
			}
			else if (StrCmpIW(Value, L"off") == 0 || StrCmpIW(Value, L"0") == 0)
			{
				gCliMicEnabled = FALSE;
			}
			else
			{
				LocalFree(Args);
				gExitCode = 1;
				return FALSE;
			}
		}
		else if (StrCmpIW(Arg, L"--minimize") == 0)
		{
			HaveCliArgs = TRUE;
			gCliMinimize = TRUE;
		}
		else
		{
			LocalFree(Args);
			gExitCode = 1;
			return FALSE;
		}
	}

	LocalFree(Args);

	if (!HaveCliArgs)
	{
		return TRUE;
	}
	if (!HaveMode)
	{
		gExitCode = 1;
		return FALSE;
	}

	gCliOneShot = TRUE;
	gCliCaptureMode = CliMode;
	if (CliOutputPath[0])
	{
		StrCpyNW(gCliOutputPath, CliOutputPath, _countof(gCliOutputPath));
	}

	return TRUE;
}

// --- crash-safe output recovery ---------------------------------------------
//
// 3.2.4 writes H.264 recordings as fragmented MP4. A fragmented file is
// playable up to its last complete fragment even when finalize never ran, so a
// crash, a Task Manager kill or a logoff no longer costs the whole recording.
// The only step missing is the rename from *.tmp.mp4 to *.mp4; do that at
// startup and tell the user which files were recovered.

#define RECOVERY_LOG_NAME L"RECOVERED-RECORDINGS.txt"
#define RECOVERY_MAX_REPORT 12

// Structural check only: ftyp followed by at least one moof in the first
// 64 KB. No decoding, no dependency on the file being finalized.
static BOOL IsFragmentedMp4File(LPCWSTR Path)
{
	HANDLE File = CreateFileW(Path, GENERIC_READ,
		FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		return FALSE;
	}

	LARGE_INTEGER Size;
	if (!GetFileSizeEx(File, &Size) || Size.QuadPart < 1024)
	{
		CloseHandle(File);
		return FALSE;
	}

	BYTE Buffer[65536];
	DWORD Read = 0;
	BOOL Ok = ReadFile(File, Buffer, sizeof(Buffer), &Read, NULL);
	CloseHandle(File);
	if (!Ok || Read < 16)
	{
		return FALSE;
	}

	BOOL HaveFtyp = FALSE;
	UINT64 Offset = 0;
	while (Offset + 8 <= Read)
	{
		UINT64 BoxSize = ((UINT64)Buffer[Offset] << 24) | ((UINT64)Buffer[Offset + 1] << 16) |
			((UINT64)Buffer[Offset + 2] << 8) | (UINT64)Buffer[Offset + 3];
		const BYTE* Type = Buffer + Offset + 4;
		UINT64 Header = 8;
		if (BoxSize == 1)
		{
			if (Offset + 16 > Read)
			{
				break;
			}
			BoxSize = 0;
			for (int Index = 0; Index < 8; Index++)
			{
				BoxSize = (BoxSize << 8) | Buffer[Offset + 8 + Index];
			}
			Header = 16;
		}
		else if (BoxSize == 0)
		{
			BoxSize = (UINT64)Read - Offset;
		}
		if (BoxSize < Header)
		{
			break;
		}
		if (memcmp(Type, "ftyp", 4) == 0)
		{
			HaveFtyp = TRUE;
		}
		else if (memcmp(Type, "moof", 4) == 0)
		{
			return HaveFtyp;
		}
		Offset += BoxSize;
	}
	return FALSE;
}

static void AppendRecoveryLog(LPCWSTR Folder, LPCWSTR Text)
{
	WCHAR Path[MAX_PATH];
	if (lstrlenW(Folder) + lstrlenW(RECOVERY_LOG_NAME) + 2 >= _countof(Path))
	{
		return;
	}
	StrCpyW(Path, Folder);
	PathAppendW(Path, RECOVERY_LOG_NAME);

	HANDLE File = CreateFileW(Path, FILE_APPEND_DATA,
		FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS,
		FILE_ATTRIBUTE_NORMAL, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		return;
	}

	LARGE_INTEGER Size = { 0 };
	GetFileSizeEx(File, &Size);

	DWORD Written = 0;
	if (Size.QuadPart == 0)
	{
		static const char Header[] =
			"CamStudio recovered recordings\r\n"
			"This file lists recordings that were still unfinished when CamStudio last closed.\r\n"
			"They have been renamed so they can be played; nothing was deleted.\r\n\r\n";
		WriteFile(File, Header, (DWORD)(sizeof(Header) - 1), &Written, NULL);
	}

	SYSTEMTIME Time;
	GetLocalTime(&Time);
	WCHAR Line[1024];
	StrFormat(Line, L"%04u-%02u-%02u %02u:%02u:%02u  %ls\r\n",
		Time.wYear, Time.wMonth, Time.wDay, Time.wHour, Time.wMinute, Time.wSecond, Text);

	char Utf8[2048];
	int Utf8Len = WideCharToMultiByte(CP_UTF8, 0, Line, -1, Utf8, sizeof(Utf8), NULL, NULL);
	if (Utf8Len > 1)
	{
		WriteFile(File, Utf8, (DWORD)(Utf8Len - 1), &Written, NULL);
	}
	CloseHandle(File);
}

static BOOL IsRecordingFileActive(LPCWSTR Path)
{
	// A live recording is held open by the encoder (possibly in another
	// CamStudio instance). Never rename it. Exclusive access is the strongest
	// test; the recent-write check also covers writers that allow sharing.
	HANDLE File = CreateFileW(Path, GENERIC_READ | GENERIC_WRITE, 0, NULL,
		OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		return TRUE;
	}
	CloseHandle(File);

	WIN32_FILE_ATTRIBUTE_DATA Attributes;
	if (GetFileAttributesExW(Path, GetFileExInfoStandard, &Attributes))
	{
		FILETIME Now;
		GetSystemTimeAsFileTime(&Now);
		ULARGE_INTEGER NowValue = { .LowPart = Now.dwLowDateTime, .HighPart = Now.dwHighDateTime };
		ULARGE_INTEGER WriteValue = { .LowPart = Attributes.ftLastWriteTime.dwLowDateTime, .HighPart = Attributes.ftLastWriteTime.dwHighDateTime };
		if (NowValue.QuadPart > WriteValue.QuadPart &&
			NowValue.QuadPart - WriteValue.QuadPart < 10ULL * 10000000ULL)
		{
			return TRUE;
		}
	}
	return FALSE;
}

static void RecoverStaleRecordings(void)
{
	WCHAR Folder[MAX_PATH];
	StrCpyNW(Folder, gConfig.OutputFolder, _countof(Folder));
	if (Folder[0] == 0 || !PathIsDirectoryW(Folder))
	{
		return;
	}

	WCHAR Pattern[MAX_PATH];
	if (lstrlenW(Folder) + 12 >= _countof(Pattern))
	{
		return;
	}
	StrCpyW(Pattern, Folder);
	PathAppendW(Pattern, L"*.tmp.mp4");

	WIN32_FIND_DATAW Data;
	HANDLE Find = FindFirstFileW(Pattern, &Data);
	if (Find == INVALID_HANDLE_VALUE)
	{
		return;
	}

	WCHAR Recovered[RECOVERY_MAX_REPORT][MAX_PATH];
	int RecoveredListed = 0;
	int RecoveredTotal = 0;
	int Failed = 0;
	int Active = 0;

	// Only report an unrecoverable file when it is newer than the log. Without
	// this, every launch appended the same "left untouched" summary and the
	// log grew forever while the file stayed there.
	WCHAR UnrecoverableList[RECOVERY_MAX_REPORT][MAX_PATH];
	int UnrecoverableNew = 0;
	FILETIME LogWriteTime = { 0 };
	WCHAR LogPath[MAX_PATH];
	if (lstrlenW(Folder) + lstrlenW(RECOVERY_LOG_NAME) + 2 < _countof(LogPath))
	{
		StrCpyW(LogPath, Folder);
		PathAppendW(LogPath, RECOVERY_LOG_NAME);
		WIN32_FILE_ATTRIBUTE_DATA LogAttributes;
		if (GetFileAttributesExW(LogPath, GetFileExInfoStandard, &LogAttributes))
		{
			LogWriteTime = LogAttributes.ftLastWriteTime;
		}
	}

	do
	{
		if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
		{
			continue;
		}

		WCHAR Source[MAX_PATH];
		if (lstrlenW(Folder) + lstrlenW(Data.cFileName) + 2 >= _countof(Source))
		{
			Failed++;
			continue;
		}
		StrCpyW(Source, Folder);
		PathAppendW(Source, Data.cFileName);

		if (IsRecordingFileActive(Source))
		{
			// Another instance is recording this file right now (or it was
			// written seconds ago). Renaming it would corrupt a live recording.
			Active++;
			continue;
		}

		if ((Data.nFileSizeHigh == 0 && Data.nFileSizeLow < 1024) || !IsFragmentedMp4File(Source))
		{
			if (CompareFileTime(&Data.ftLastWriteTime, &LogWriteTime) > 0)
			{
				if (UnrecoverableNew < RECOVERY_MAX_REPORT)
				{
					StrCpyNW(UnrecoverableList[UnrecoverableNew], Data.cFileName, MAX_PATH);
				}
				UnrecoverableNew++;
			}
			continue;
		}

		// Drop the ".tmp.mp4" suffix and find a free ".mp4" name.
		WCHAR Base[MAX_PATH];
		StrCpyNW(Base, Source, _countof(Base));
		int Length = lstrlenW(Base);
		if (Length < 8)
		{
			continue;
		}
		Base[Length - 8] = 0;

		WCHAR Target[MAX_PATH];
		Target[0] = 0;
		for (int Index = 0; Index < 100; Index++)
		{
			if (Index == 0)
			{
				StrFormat(Target, L"%ls.mp4", Base);
			}
			else
			{
				StrFormat(Target, L"%ls-recovered-%d.mp4", Base, Index);
			}
			if (!PathFileExistsW(Target))
			{
				break;
			}
			Target[0] = 0;
		}

		if (Target[0] == 0 || !MoveFileExW(Source, Target, MOVEFILE_COPY_ALLOWED))
		{
			Failed++;
			continue;
		}

		// A recovered recording still gets a manifest. Session values are
		// unknown, so only path, size, hash and result are filled in.
		if (!Recording__WriteRecoveredManifest(Target))
		{
			WCHAR ManifestNote[MAX_PATH + 64];
			StrFormat(ManifestNote, L"manifest not written  %ls", Target);
			AppendRecoveryLog(Folder, ManifestNote);
		}

		RecoveredTotal++;
		if (RecoveredListed < RECOVERY_MAX_REPORT)
		{
			StrCpyNW(Recovered[RecoveredListed], Target, MAX_PATH);
			RecoveredListed++;
		}
	} while (FindNextFileW(Find, &Data));
	FindClose(Find);

	if (RecoveredTotal == 0 && UnrecoverableNew == 0 && Failed == 0 && Active == 0)
	{
		return;
	}

	WCHAR Line[1024];
	for (int Index = 0; Index < RecoveredListed; Index++)
	{
		StrFormat(Line, L"recovered  %ls", Recovered[Index]);
		AppendRecoveryLog(Folder, Line);
	}
	if (RecoveredTotal > RecoveredListed)
	{
		StrFormat(Line, L"recovered  (%d more files)", RecoveredTotal - RecoveredListed);
		AppendRecoveryLog(Folder, Line);
	}
	if (UnrecoverableNew != 0)
	{
		int UnrecoverableListed = min(UnrecoverableNew, RECOVERY_MAX_REPORT);
		for (int Index = 0; Index < UnrecoverableListed; Index++)
		{
			StrFormat(Line, L"unrecoverable  %ls  (not crash-safe; left untouched)", UnrecoverableList[Index]);
			AppendRecoveryLog(Folder, Line);
		}
		if (UnrecoverableNew > UnrecoverableListed)
		{
			StrFormat(Line, L"unrecoverable  (%d more files)", UnrecoverableNew - UnrecoverableListed);
			AppendRecoveryLog(Folder, Line);
		}
	}
	if (Failed != 0)
	{
		StrFormat(Line, L"%d file(s) could not be renamed and were left untouched.", Failed);
		AppendRecoveryLog(Folder, Line);
	}
	if (Active != 0)
	{
		StrFormat(Line, L"%d unfinished file(s) are still in use and were left alone.", Active);
		AppendRecoveryLog(Folder, Line);
	}

	// The log is always written. The dialog is for interactive launches only:
	// a CLI one-shot must never wait for a click.
	if (gCliOneShot || RecoveredTotal == 0)
	{
		return;
	}

	WCHAR Text[4096];
	StrFormat(Text, L"CamStudio recovered %d unfinished recording(s). They were renamed so they can be played:\n\n", RecoveredTotal);
	for (int Index = 0; Index < RecoveredListed; Index++)
	{
		if (lstrlenW(Text) + lstrlenW(Recovered[Index]) + 8 >= _countof(Text))
		{
			break;
		}
		lstrcatW(Text, L"  ");
		lstrcatW(Text, Recovered[Index]);
		lstrcatW(Text, L"\n");
	}
	if (RecoveredTotal > RecoveredListed && lstrlenW(Text) + 80 < _countof(Text))
	{
		WCHAR More[128];
		StrFormat(More, L"  ...and %d more\n", RecoveredTotal - RecoveredListed);
		lstrcatW(Text, More);
	}
	if (lstrlenW(Text) + 160 < _countof(Text))
	{
		WCHAR Tail[256];
		StrFormat(Tail, L"\nFolder: %ls\n\n", Folder);
		lstrcatW(Text, Tail);
		StrCpyW(Text + lstrlenW(Text), L"The same list is in RECOVERED-RECORDINGS.txt in that folder.");
	}
	MessageBoxW(NULL, Text, L"Recovered Recordings", MB_ICONINFORMATION | MB_SETFOREGROUND);
}

#include "camstudio_cloud.h"

#ifndef NDEBUG
int WinMain(HINSTANCE instance, HINSTANCE previous, LPSTR cmdline, int cmdshow)
#else
void WinMainCRTStartup()
#endif
{
	gExitCode = 0;
	if (!ParseCommandLineOptions())
	{
		ExitProcess(gExitCode ? gExitCode : 1);
	}

	WNDCLASSEXW WindowClass =
	{
		.cbSize = sizeof(WindowClass),
		.lpfnWndProc = WindowProc,
		.hInstance = GetModuleHandleW(NULL),
		.lpszClassName = gCliOneShot ? L"camstudio_cli_window_class" : L"camstudio_window_class",
	};

	if (!gCliOneShot)
	{
		HWND Existing = FindWindowW(WindowClass.lpszClassName, NULL);
		if (Existing)
		{
			PostMessageW(Existing, WM_CAMSTUDIO_ALREADY_RUNNING, 0, 0);
			ExitProcess(0);
		}
	}

	if (!ScreenCapture_IsSupported())
	{
		CamStudio_ShowMessage(L"Windows 10 Version 1903, May 2019 Update (19H1) or newer is required!", CAMSTUDIO_TITLE, MB_ICONEXCLAMATION);
		ExitProcess(gCliOneShot ? CLI_EXIT_BAD_ARGUMENTS : 0);
	}

	GetModuleFileNameW(NULL, gConfigPath, _countof(gConfigPath));
	PathRenameExtensionW(gConfigPath, L".ini");

	HR(CoInitializeEx(0, COINIT_APARTMENTTHREADED));

	Config_Defaults(&gConfig);
	if (PathFileExistsW(gConfigPath))
	{
		Config_Load(&gConfig, gConfigPath);
	}
	else
	{
		WCHAR LegacyConfigPath[MAX_PATH];
		if (TryGetLegacyConfigPath(gConfigPath, LegacyConfigPath, _countof(LegacyConfigPath)) && PathFileExistsW(LegacyConfigPath))
		{
			Config_Load(&gConfig, LegacyConfigPath);
			Config_Save(&gConfig, gConfigPath);
		}
		else
		{
			Config_Load(&gConfig, gConfigPath);
		}
	}
	if (gCliOneShot)
	{
		// Give a one-shot a console to print user-facing errors to when the
		// caller started it from a prompt. Harmless when there is no console.
		AttachConsole(ATTACH_PARENT_PROCESS);		gConfig.StartDelaySec = 0;
		gConfig.OpenFolder = FALSE;
		if (gCliSystemAudioOverride)
		{
			gConfig.CaptureAudio = gCliSystemAudioEnabled;
		}
		if (gCliMicOverride)
		{
			gConfig.CaptureMicrophone = gCliMicEnabled;
		}
		if (gCliDurationSec > 0)
		{
			gConfig.EnableLimitLength = TRUE;
			gConfig.LimitLength = gCliDurationSec;
		}
	}
	RecoverStaleRecordings();
	ScreenCapture_Create(&gCapture, &OnCaptureFrame, true);
	Encoder_Init(&gEncoder);

	ZeroMemory(&gMicAudio, sizeof(gMicAudio));
	ZeroMemory(&gFallbackAudio, sizeof(gFallbackAudio));

	QueryPerformanceFrequency(&gTickFreq);
	InitializeCriticalSection(&gAudioEncodeLock);
	InitializeCriticalSection(&gVideoEncodeLock);
	gAudioEncodeThreadStop = FALSE;
	InterlockedExchange(&gAudioEncodeRequested, 0);
	gVideoUpdateThreadStop = FALSE;
	InterlockedExchange(&gVideoUpdateRequested, 0);
	gAudioEncodeEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
	gAudioEncodeThread = CreateThread(NULL, 0, &AudioEncodeThreadProc, NULL, 0, NULL);
	gVideoUpdateEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
	gVideoUpdateThread = CreateThread(NULL, 0, &VideoUpdateThreadProc, NULL, 0, NULL);
	if (!gAudioEncodeEvent || !gAudioEncodeThread || !gVideoUpdateEvent || !gVideoUpdateThread)
	{
		if (gAudioEncodeThread)
		{
			CloseHandle(gAudioEncodeThread);
			gAudioEncodeThread = NULL;
		}
		if (gAudioEncodeEvent)
		{
			CloseHandle(gAudioEncodeEvent);
			gAudioEncodeEvent = NULL;
		}
		if (gVideoUpdateThread)
		{
			CloseHandle(gVideoUpdateThread);
			gVideoUpdateThread = NULL;
		}
		if (gVideoUpdateEvent)
		{
			CloseHandle(gVideoUpdateEvent);
			gVideoUpdateEvent = NULL;
		}
		DeleteCriticalSection(&gAudioEncodeLock);
		DeleteCriticalSection(&gVideoEncodeLock);
		CamStudio_ShowMessage(L"Cannot initialize background worker threads!", CAMSTUDIO_TITLE, MB_ICONERROR);
		ExitProcess(1);
	}

	gCursorArrow = LoadCursor(NULL, IDC_ARROW);
	gCursorClick = LoadCursor(NULL, IDC_HAND);
	gCursorResize[CAMSTUDIO_RESIZE_NONE] = LoadCursor(NULL, IDC_CROSS);
	gCursorResize[CAMSTUDIO_RESIZE_M]    = LoadCursor(NULL, IDC_SIZEALL);
	gCursorResize[CAMSTUDIO_RESIZE_T]    = gCursorResize[CAMSTUDIO_RESIZE_B]  = LoadCursor(NULL, IDC_SIZENS);
	gCursorResize[CAMSTUDIO_RESIZE_L]    = gCursorResize[CAMSTUDIO_RESIZE_R]  = LoadCursor(NULL, IDC_SIZEWE);
	gCursorResize[CAMSTUDIO_RESIZE_TL]   = gCursorResize[CAMSTUDIO_RESIZE_BR] = LoadCursor(NULL, IDC_SIZENWSE);
	gCursorResize[CAMSTUDIO_RESIZE_TR]   = gCursorResize[CAMSTUDIO_RESIZE_BL] = LoadCursor(NULL, IDC_SIZENESW);

	gFont = CreateFontW(-CAMSTUDIO_UI_FONT_SIZE, 0, 0, 0, FW_NORMAL,
		FALSE, FALSE, FALSE, DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		CLEARTYPE_QUALITY, DEFAULT_PITCH, CAMSTUDIO_UI_FONT);
	Assert(gFont);

	gFontBold = CreateFontW(-CAMSTUDIO_UI_FONT_SIZE, 0, 0, 0, FW_BOLD,
		FALSE, FALSE, FALSE,DEFAULT_CHARSET, OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS,
		CLEARTYPE_QUALITY, DEFAULT_PITCH, CAMSTUDIO_UI_FONT);
	Assert(gFontBold);

	gIcon1 = LoadIconW(WindowClass.hInstance, MAKEINTRESOURCEW(1));
	gIcon2 = LoadIconW(WindowClass.hInstance, MAKEINTRESOURCEW(2));
	gIconPaused = LoadIconW(WindowClass.hInstance, MAKEINTRESOURCEW(3));
	if (!gIconPaused)
	{
		gIconPaused = CreatePausedTrayIcon(gIcon2);
	}
	Assert(gIcon1 && gIcon2);

	WM_TASKBARCREATED = RegisterWindowMessageW(L"TaskbarCreated");
	Assert(WM_TASKBARCREATED);

	ATOM Atom = RegisterClassExW(&WindowClass);
	Assert(Atom);

	gWindow = CreateWindowExW(
		0, WindowClass.lpszClassName, CAMSTUDIO_TITLE, WS_POPUP,
		CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT, CW_USEDEFAULT,
		NULL, NULL, WindowClass.hInstance, NULL);
	if (!gWindow)
	{
		ExitProcess(0);
	}
	if (!gCliOneShot)
	{
		Cloud__Init();
	}
	if (!gCliOneShot && !EnableHotKeys())
	{
		ShowHotkeyConflictMessage();
	}

	if (gCliOneShot)
	{
		if (gCliMinimize)
		{
			ShowWindow(gWindow, SW_MINIMIZE);
		}

		ExecuteCaptureHotkey(gCliCaptureMode);
		if (!gRecording && gRectContext == NULL)
		{
			gExitCode = CLI_EXIT_CANNOT_START;
			PostMessageW(gWindow, WM_CLOSE, 0, 0);
		}
	}

	for (;;)
	{
		MSG Message;
		BOOL Result = GetMessageW(&Message, NULL, 0, 0);
		if (Result == 0)
		{
			ExitProcess(gExitCode);
		}
		Assert(Result > 0);

		// Enter starts the pre-flight recording from the target/device combos.
		// A dropped-down combo keeps Enter for selecting its item.
		if (gPreflightWindow != NULL && IsWindow(gPreflightWindow) &&
			Message.message == WM_KEYDOWN && Message.wParam == VK_RETURN &&
			(Message.hwnd == gPreflightWindow || IsChild(gPreflightWindow, Message.hwnd)))
		{
			HWND Focus = GetFocus();
			WCHAR FocusClass[64] = { 0 };
			BOOL LetDialogHandle = FALSE;
			if (Focus != NULL && GetClassNameW(Focus, FocusClass, _countof(FocusClass)) > 0 &&
				lstrcmpiW(FocusClass, L"ComboBox") == 0)
			{
				LetDialogHandle = SendMessageW(Focus, CB_GETDROPPEDSTATE, 0, 0) != 0;
			}
			if (!LetDialogHandle && Focus != gPreflightWindow)
			{
				SendMessageW(gPreflightWindow, WM_COMMAND, MAKEWPARAM(ID_PREFLIGHT_START, 0), 0);
				continue;
			}
		}
		if (gPreflightWindow != NULL && IsDialogMessageW(gPreflightWindow, &Message))
		{
			continue;
		}
		if (gSummaryWindow != NULL && IsDialogMessageW(gSummaryWindow, &Message))
		{
			continue;
		}

		TranslateMessage(&Message);
		DispatchMessageW(&Message);
	}
}




