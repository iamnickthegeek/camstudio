#pragma once

#include "camstudio.h"

//
// interface
//

#define CONFIG_VIDEO_H264 0
#define CONFIG_VIDEO_H265 1
#define CONFIG_VIDEO_AV1  2

#define CONFIG_VIDEO_BASE    0
#define CONFIG_VIDEO_MAIN    1
#define CONFIG_VIDEO_HIGH    2
#define CONFIG_VIDEO_MAIN_10 3

#define CONFIG_AUDIO_AAC  0
#define CONFIG_AUDIO_FLAC 1

#define CONFIG_PRESET_PERFORMANCE 0
#define CONFIG_PRESET_BALANCED    1
#define CONFIG_PRESET_QUALITY     2


#define ABOUT_DIALOG_WIDTH 300
#define ABOUT_DIALOG_HEIGHT 200

typedef struct
{
	// capture
	BOOL MouseCursor;
	BOOL OnlyClientArea;
	BOOL ShowRecordingBorder;
	BOOL KeepRoundedWindowCorners;
	BOOL HardwareEncoder;
	BOOL HardwarePreferIntegrated;
	// output
	WCHAR OutputFolder[MAX_PATH];
	BOOL OpenFolder;
	BOOL FragmentedOutput;
	BOOL EnableLimitLength;
	BOOL EnableLimitSize;
	BOOL EnableDiskGuard;
	DWORD LimitLength;
	DWORD LimitSize;
	DWORD MinFreeSpaceMB;
	// diagnostics
	BOOL WriteDiagnostics;
	// video
	BOOL GammaCorrectResize;
	BOOL ImprovedColorConversion;
	DWORD VideoCodec;
	DWORD VideoProfile;
	DWORD VideoMaxWidth;
	DWORD VideoMaxHeight;
	DWORD VideoMaxFramerate;
	DWORD VideoBitrate;
	BOOL EnableAdaptiveGovernor;
	DWORD MinAdaptiveFps;
	DWORD MinAdaptiveBitrateKbps;
	DWORD StartDelaySec;
	BOOL ShowStartCountdownOverlay;
	BOOL ShowPreflight;
	BOOL ShowRecordingHUD;
	DWORD LastPreset;
	// audio
	BOOL CaptureAudio;
	BOOL ApplicationLocalAudio;
	BOOL ApplicationLocalAudioFallback;
	DWORD AudioCodec;
	DWORD AudioChannels;
	DWORD AudioSamplerate;
	DWORD AudioBitrate;
	BOOL CaptureMicrophone;
	WCHAR MicrophoneDeviceId[256];
	DWORD MicrophoneVolume;
	// shortcuts
	DWORD ShortcutMonitor;
	DWORD ShortcutWindow;
	DWORD ShortcutRegion;
	DWORD ShortcutPause;
}
Config;

#define HOT_KEY(Key, Mod) ((Key) | ((Mod) << 24))
#define HOT_GET_KEY(KeyMod) ((KeyMod) & 0xffffff)
#define HOT_GET_MOD(KeyMod) (((KeyMod) >> 24) & 0xff)

static void Config_Defaults(Config* C);
static void Config_Load(Config* C, LPCWSTR FileName);
static void Config__Clamp(Config* C);
static void Config_Save(Config* C, LPCWSTR FileName);
static BOOL Config_ShowDialog(Config* C);
static void Config_ShowDonateDialog(HWND Parent);

//
// implementation
//

#include "camstudio_screen_capture.h"
#include "camstudio_audio_capture.h"

#include <shlobj.h>
#include <shlwapi.h>
#include <shellapi.h>
#include <winhttp.h>
#include <knownfolders.h>
#include <windowsx.h>

#define INI_SECTION L"camstudio"
#define INI_SECTION_LEGACY L"wcap"

// control id's
#define ID_OK                      IDOK     // 1
#define ID_CANCEL                  IDCANCEL // 2
#define ID_DEFAULTS                3
#define ID_ABOUT                   1050 
#define ID_DONATE                  1051
#define IDD_ABOUT_DIALOG 101 
#define ID_DONATE_LIST             1052
#define ID_DONATE_COPY             1053
#define ID_ABOUT_ORIGINAL_LINK         1054
#define ID_ABOUT_NICK_LINK         1055
#define ID_CHECK_UPDATES_LINK      1056
#define ID_UPDATE_VIEW             1057
#define ID_UPDATE_CLOSE            1058
#define ID_UPDATE_VERSION          1059
#define ID_UPDATE_DESCRIPTION      1060

#define WM_CONFIG_UPDATE_DONE      (WM_APP + 41)

#define ID_MOUSE_CURSOR            20
#define ID_ONLY_CLIENT_AREA        30
#define ID_SHOW_RECORDING_BORDER   40
#define ID_ROUNDED_CORNERS         50
#define ID_GPU_ENCODER             60
#define ID_START_DELAY_SEC         70
#define ID_START_DELAY_OVERLAY     80
#define ID_SHOW_PREFLIGHT           90
#define ID_SHOW_RECORDING_HUD       91

#define ID_OUTPUT_FOLDER           100
#define ID_OPEN_FOLDER             110
#define ID_FRAGMENTED_MP4          120
#define ID_LIMIT_LENGTH            130
#define ID_LIMIT_SIZE              140
#define ID_WRITE_DIAGNOSTICS       160
#define ID_DELETE_DIAGNOSTICS      161

#define ID_VIDEO_GAMMA_RESIZE      200
#define ID_VIDEO_PRESET            205
#define ID_VIDEO_IMPROVED_CONVERT  210
#define ID_VIDEO_CODEC             220
#define ID_VIDEO_PROFILE           230
#define ID_VIDEO_MAX_WIDTH         240
#define ID_VIDEO_MAX_HEIGHT        250
#define ID_VIDEO_MAX_FRAMERATE     260
#define ID_VIDEO_BITRATE           270

#define ID_AUDIO_CAPTURE           300
#define ID_AUDIO_APPLICATION_LOCAL 310
#define ID_AUDIO_APPLICATION_LOCAL_FALLBACK 311
#define ID_AUDIO_CODEC             320
#define ID_AUDIO_CHANNELS          330
#define ID_AUDIO_SAMPLERATE        340
#define ID_AUDIO_BITRATE           350
#define ID_AUDIO_CAPTURE_MICROPHONE 360
#define ID_AUDIO_MICROPHONE_DEVICE  370
#define ID_AUDIO_MICROPHONE_VOLUME  380

#define ID_SHORTCUT_MONITOR        400
#define ID_SHORTCUT_WINDOW         410
#define ID_SHORTCUT_REGION         420
#define ID_SHORTCUT_PAUSE          430

// control types
#define ITEM_CHECKBOX (1<<0)
#define ITEM_NUMBER   (1<<1)
#define ITEM_COMBOBOX (1<<2)
#define ITEM_FOLDER   (1<<3)
#define ITEM_BUTTON   (1<<4)
#define ITEM_HOTKEY   (1<<5)

// win32 control styles
#define CONTROL_BUTTON    0x0080
#define CONTROL_EDIT      0x0081
#define CONTROL_STATIC    0x0082
#define CONTROL_LISTBOX   0x0083
#define CONTROL_SCROLLBAR 0x0084
#define CONTROL_COMBOBOX  0x0085

// group box width/height
#define COL00W 120
#define COL01W 154
#define COL10W 144
#define COL11W 130
#define ROW0H 112
#define ROW1H 166
#define ROW2H 70
#define ROW3H 46

#define PADDING 4             // padding for dialog and group boxes
#define BUTTON_WIDTH 50       // normal button width
#define BUTTON_SMALL_WIDTH 14 // small button width
#define ITEM_HEIGHT 14        // control item height

// MFT encoder supported AAC bitrates & samplerates
static const DWORD gAudioBitrates[] = { 96, 128, 160, 192, 0 };
static const DWORD gAudioSamplerates[] = { 44100, 48000, 0 };

static const LPCWSTR gVideoCodecs[] = { L"H264", L"H265", L"AV1", NULL };
static const LPCWSTR gVideoProfiles[] = { L"Base", L"Main", L"High", L"Main10", NULL };
static const LPCWSTR gAudioCodecs[] = { L"AAC", L"FLAC", NULL };
static void* Config__Align(BYTE* Data, SIZE_T Size);
static BYTE* Config__DoDialogItem(BYTE* Data, LPCSTR Text, WORD Id, WORD Control,
	DWORD Style, int x, int y, int w, int h);
static const int gValidVideoProfiles[][4] =
{
	{ CONFIG_VIDEO_BASE, CONFIG_VIDEO_MAIN, CONFIG_VIDEO_HIGH, -1 },
	{ CONFIG_VIDEO_MAIN, CONFIG_VIDEO_MAIN_10, -1 },
	{ CONFIG_VIDEO_MAIN, CONFIG_VIDEO_MAIN_10, -1 },
};

static void Config__ApplyVideoPresetToValues(DWORD Preset, DWORD* MaxWidth, DWORD* MaxHeight, DWORD* MaxFramerate, DWORD* Bitrate)
{
	switch (Preset)
	{
	case CONFIG_PRESET_PERFORMANCE:
		*MaxWidth = 1280;
		*MaxHeight = 720;
		*MaxFramerate = 30;
		*Bitrate = 4000;
		break;
	case CONFIG_PRESET_QUALITY:
		*MaxWidth = 2560;
		*MaxHeight = 1440;
		*MaxFramerate = 60;
		*Bitrate = 12000;
		break;
	case CONFIG_PRESET_BALANCED:
	default:
		*MaxWidth = 1920;
		*MaxHeight = 1080;
		*MaxFramerate = 60;
		*Bitrate = 8000;
		break;
	}
}

static void Config__ApplyVideoPresetToDialog(HWND Window, DWORD Preset)
{
	DWORD MaxWidth, MaxHeight, MaxFramerate, Bitrate;
	Config__ApplyVideoPresetToValues(Preset, &MaxWidth, &MaxHeight, &MaxFramerate, &Bitrate);
	SetDlgItemInt(Window, ID_VIDEO_MAX_WIDTH, MaxWidth, FALSE);
	SetDlgItemInt(Window, ID_VIDEO_MAX_HEIGHT, MaxHeight, FALSE);
	SetDlgItemInt(Window, ID_VIDEO_MAX_FRAMERATE, MaxFramerate, FALSE);
	SetDlgItemInt(Window, ID_VIDEO_BITRATE, Bitrate, FALSE);
}

typedef struct
{
	LPCWSTR Symbol;
	LPCWSTR Address;
}
Config__DonateEntry;

static const Config__DonateEntry gDonateEntries[] =
{
	{ L"BTC",          L"bc1q3kz676gmdzgvvjx37074w76tumuppk2zs8vzg8" },
	{ L"ETH",          L"0x9Bd273d0e848e3E82010a844a89A49bda2c4f5D4" },
	{ L"LTC",          L"LMbnh8P9uAZLgCSAaLs3oZd6XDnRPmCaaW" },
	{ L"SOL",          L"5tj7ykago5uMTVo74LnRxrFDp8yL1Nnr2KC9fKe8kmtC" },
	{ L"USDT (ERC20)", L"0x9Bd273d0e848e3E82010a844a89A49bda2c4f5D4" },
};

static BOOL Config__CopyTextToClipboard(HWND Window, LPCWSTR Text)
{
	if (!OpenClipboard(Window))
	{
		return FALSE;
	}

	BOOL Result = FALSE;
	if (EmptyClipboard())
	{
		SIZE_T Size = (wcslen(Text) + 1) * sizeof(WCHAR);
		HGLOBAL Handle = GlobalAlloc(GMEM_MOVEABLE, Size);
		if (Handle)
		{
			void* Ptr = GlobalLock(Handle);
			if (Ptr)
			{
				CopyMemory(Ptr, Text, Size);
				GlobalUnlock(Handle);
				if (SetClipboardData(CF_UNICODETEXT, Handle))
				{
					Result = TRUE;
				}
			}
			if (!Result)
			{
				GlobalFree(Handle);
			}
		}
	}

	CloseClipboard();
	return Result;
}

static INT_PTR CALLBACK DonateDialogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	(void)LParam;

	switch (Message)
	{
	case WM_INITDIALOG:
	{
		HWND List = GetDlgItem(Window, ID_DONATE_LIST);
		for (size_t Index = 0; Index < ARRAYSIZE(gDonateEntries); Index++)
		{
			WCHAR Entry[512];
			StrFormat(Entry, L"%ls: %ls", gDonateEntries[Index].Symbol, gDonateEntries[Index].Address);
			ListBox_AddString(List, Entry);
		}
		ListBox_SetCurSel(List, 0);
		return TRUE;
	}

	case WM_COMMAND:
	{
		WORD Id = LOWORD(WParam);
		if (Id == IDOK || Id == IDCANCEL)
		{
			EndDialog(Window, TRUE);
			return TRUE;
		}
		if (Id == ID_DONATE_COPY || (Id == ID_DONATE_LIST && HIWORD(WParam) == LBN_DBLCLK))
		{
			HWND List = GetDlgItem(Window, ID_DONATE_LIST);
			int Selection = ListBox_GetCurSel(List);
			if (Selection >= 0 && (size_t)Selection < ARRAYSIZE(gDonateEntries))
			{
				if (!Config__CopyTextToClipboard(Window, gDonateEntries[Selection].Address))
				{
					MessageBoxW(Window, L"Failed to copy donation address to clipboard.", CAMSTUDIO_TITLE, MB_ICONERROR);
				}
			}
			return TRUE;
		}
		break;
	}

	case WM_CLOSE:
		EndDialog(Window, TRUE);
		return TRUE;
	}

	return FALSE;
}
static INT_PTR CALLBACK AboutDialogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	static HFONT LinkFont;

	switch (Message)
	{
	case WM_INITDIALOG:
		if (!LinkFont)
		{
			HFONT BaseFont = (HFONT)SendMessageW(Window, WM_GETFONT, 0, 0);
			if (!BaseFont)
			{
				BaseFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
			}
			LOGFONTW FontInfo = { 0 };
			if (BaseFont && GetObjectW(BaseFont, sizeof(FontInfo), &FontInfo))
			{
				FontInfo.lfUnderline = TRUE;
				FontInfo.lfWeight = FW_NORMAL;
				LinkFont = CreateFontIndirectW(&FontInfo);
			}
			if (!LinkFont)
			{
				LinkFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
			}
		}
		SendDlgItemMessageW(Window, ID_ABOUT_ORIGINAL_LINK, WM_SETFONT, (WPARAM)LinkFont, TRUE);
		SendDlgItemMessageW(Window, ID_ABOUT_NICK_LINK, WM_SETFONT, (WPARAM)LinkFont, TRUE);
		return TRUE;

	case WM_COMMAND:
		if ((LOWORD(WParam) == ID_ABOUT_ORIGINAL_LINK || LOWORD(WParam) == ID_ABOUT_NICK_LINK) && HIWORD(WParam) == STN_CLICKED)
		{
			LPCWSTR Url = LOWORD(WParam) == ID_ABOUT_ORIGINAL_LINK
				? L"https://github.com/mmozeiko/wcap"
				: L"https://nickthegeek.com";
			ShellExecuteW(Window, L"open", Url, NULL, NULL, SW_SHOWNORMAL);
			return TRUE;
		}
		if (LOWORD(WParam) == IDOK || LOWORD(WParam) == IDCANCEL)
		{
			EndDialog(Window, TRUE);
			return TRUE;
		}
		break;

	case WM_CTLCOLORSTATIC:
	{
		HWND Control = (HWND)LParam;
		int ControlId = GetDlgCtrlID(Control);
		if (ControlId == ID_ABOUT_ORIGINAL_LINK || ControlId == ID_ABOUT_NICK_LINK)
		{
			HDC Context = (HDC)WParam;
			SetTextColor(Context, RGB(0, 102, 204));
			SetBkMode(Context, TRANSPARENT);
			return (INT_PTR)GetSysColorBrush(COLOR_BTNFACE);
		}
		break;
	}

	case WM_SETCURSOR:
	{
		HWND Control = (HWND)WParam;
		int ControlId = GetDlgCtrlID(Control);
		if (ControlId == ID_ABOUT_ORIGINAL_LINK || ControlId == ID_ABOUT_NICK_LINK)
		{
			SetCursor(LoadCursorW(NULL, IDC_HAND));
			return TRUE;
		}
		break;
	}

	case WM_CLOSE:
		EndDialog(Window, TRUE);
		return TRUE;

	case WM_DESTROY:
		if (LinkFont && LinkFont != (HFONT)GetStockObject(DEFAULT_GUI_FONT))
		{
			DeleteObject(LinkFont);
		}
		LinkFont = NULL;
		return TRUE;
	}
	return FALSE;
}

typedef struct
{
	BOOL RequestSucceeded;
	BOOL UpdateAvailable;
	WCHAR LatestVersion[64];
	WCHAR Description[512];
	WCHAR Url[512];
	WCHAR Error[256];
}
Config__UpdateCheckResult;

typedef struct
{
	WCHAR Version[64];
	WCHAR Description[512];
	WCHAR Url[512];
}
Config__UpdateDialogData;

static BOOL Config__IsWhitespace(WCHAR Char)
{
	return Char == L' ' || Char == L'\t' || Char == L'\r' || Char == L'\n';
}

static void Config__TrimText(WCHAR* Text)
{
	WCHAR* Start = Text;
	while (*Start && Config__IsWhitespace(*Start))
	{
		Start++;
	}
	if (Start != Text)
	{
		MoveMemory(Text, Start, (wcslen(Start) + 1) * sizeof(WCHAR));
	}

	SIZE_T Length = wcslen(Text);
	while (Length > 0 && Config__IsWhitespace(Text[Length - 1]))
	{
		Text[Length - 1] = 0;
		Length--;
	}
}

static BOOL Config__ReadKeyValue(LPCWSTR Line, LPCWSTR Key, WCHAR* Value, SIZE_T ValueCount)
{
	SIZE_T KeyLength = wcslen(Key);
	if (StrCmpNIW(Line, Key, (int)KeyLength) != 0)
	{
		return FALSE;
	}

	WCHAR Separator = Line[KeyLength];
	if (Separator != L'=' && Separator != L':')
	{
		return FALSE;
	}

	StrCpyNW(Value, Line + KeyLength + 1, (int)ValueCount);
	Config__TrimText(Value);
	return TRUE;
}

static void Config__ParseVersionParts(LPCWSTR Version, DWORD Parts[4])
{
	Parts[0] = 0;
	Parts[1] = 0;
	Parts[2] = 0;
	Parts[3] = 0;

	if (!Version)
	{
		return;
	}

	int Index = 0;
	const WCHAR* Ptr = Version;
	while (*Ptr && Index < 4)
	{
		while (*Ptr && (*Ptr < L'0' || *Ptr > L'9'))
		{
			Ptr++;
		}
		if (!*Ptr)
		{
			break;
		}

		ULONGLONG Value = 0;
		while (*Ptr >= L'0' && *Ptr <= L'9')
		{
			Value = Value * 10 + (ULONGLONG)(*Ptr - L'0');
			if (Value > 0xffffffffULL)
			{
				Value = 0xffffffffULL;
			}
			Ptr++;
		}
		Parts[Index++] = (DWORD)Value;
	}
}

static int Config__CompareVersions(LPCWSTR Left, LPCWSTR Right)
{
	DWORD LeftParts[4];
	DWORD RightParts[4];
	Config__ParseVersionParts(Left, LeftParts);
	Config__ParseVersionParts(Right, RightParts);

	for (int Index = 0; Index < 4; Index++)
	{
		if (LeftParts[Index] < RightParts[Index]) return -1;
		if (LeftParts[Index] > RightParts[Index]) return 1;
	}
	return 0;
}

static BOOL Config__FetchUpdateMetadata(WCHAR* Text, SIZE_T TextCount, WCHAR* ErrorText, SIZE_T ErrorCount)
{
	Text[0] = 0;
	ErrorText[0] = 0;

	HINTERNET Session = NULL;
	HINTERNET Connection = NULL;
	HINTERNET Request = NULL;
	BOOL Result = FALSE;

	WCHAR Host[256] = { 0 };
	WCHAR UrlPath[1024] = { 0 };
	WCHAR ExtraInfo[256] = { 0 };

	URL_COMPONENTSW Components = { 0 };
	Components.dwStructSize = sizeof(Components);
	Components.lpszHostName = Host;
	Components.dwHostNameLength = _countof(Host);
	Components.lpszUrlPath = UrlPath;
	Components.dwUrlPathLength = _countof(UrlPath);
	Components.lpszExtraInfo = ExtraInfo;
	Components.dwExtraInfoLength = _countof(ExtraInfo);

	if (!WinHttpCrackUrl(CAMSTUDIO_UPDATE_METADATA_URL, 0, 0, &Components))
	{
		StrCpyNW(ErrorText, L"Failed to parse update URL.", (int)ErrorCount);
		goto cleanup;
	}
	if (Components.nScheme != INTERNET_SCHEME_HTTPS)
	{
		StrCpyNW(ErrorText, L"Update URL must use HTTPS.", (int)ErrorCount);
		goto cleanup;
	}

	WCHAR Resource[1280] = { 0 };
	if (Components.dwUrlPathLength > 0)
	{
		SIZE_T PathLength = min((SIZE_T)Components.dwUrlPathLength, _countof(Resource) - 1);
		CopyMemory(Resource, Components.lpszUrlPath, PathLength * sizeof(WCHAR));
		Resource[PathLength] = 0;
	}
	else
	{
		StrCpyW(Resource, L"/");
	}
	if (Components.dwExtraInfoLength > 0)
	{
		SIZE_T ResourceLength = wcslen(Resource);
		SIZE_T ExtraLength = min((SIZE_T)Components.dwExtraInfoLength, _countof(Resource) - ResourceLength - 1);
		CopyMemory(Resource + ResourceLength, Components.lpszExtraInfo, ExtraLength * sizeof(WCHAR));
		Resource[ResourceLength + ExtraLength] = 0;
	}

	Session = WinHttpOpen(L"CamStudio/" CAMSTUDIO_VERSION_W,
		WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
		WINHTTP_NO_PROXY_NAME,
		WINHTTP_NO_PROXY_BYPASS,
		0);
	if (!Session)
	{
		StrCpyNW(ErrorText, L"Failed to initialize update check session.", (int)ErrorCount);
		goto cleanup;
	}

	const int TimeoutMsec = 5000;
	WinHttpSetTimeouts(Session, TimeoutMsec, TimeoutMsec, TimeoutMsec, TimeoutMsec);

	Connection = WinHttpConnect(Session, Host, Components.nPort, 0);
	if (!Connection)
	{
		StrCpyNW(ErrorText, L"Failed to connect to update server.", (int)ErrorCount);
		goto cleanup;
	}

	Request = WinHttpOpenRequest(Connection,
		L"GET",
		Resource,
		NULL,
		WINHTTP_NO_REFERER,
		WINHTTP_DEFAULT_ACCEPT_TYPES,
		WINHTTP_FLAG_SECURE);
	if (!Request)
	{
		StrCpyNW(ErrorText, L"Failed to open update request.", (int)ErrorCount);
		goto cleanup;
	}

	if (!WinHttpSendRequest(Request, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
		!WinHttpReceiveResponse(Request, NULL))
	{
		StrCpyNW(ErrorText, L"Failed to fetch update information.", (int)ErrorCount);
		goto cleanup;
	}

	DWORD StatusCode = 0;
	DWORD StatusSize = sizeof(StatusCode);
	if (!WinHttpQueryHeaders(Request,
		WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
		WINHTTP_HEADER_NAME_BY_INDEX,
		&StatusCode,
		&StatusSize,
		WINHTTP_NO_HEADER_INDEX))
	{
		StrCpyNW(ErrorText, L"Failed to read update server response.", (int)ErrorCount);
		goto cleanup;
	}
	if (StatusCode != 200)
	{
		_snwprintf(ErrorText, ErrorCount, L"Update server returned HTTP %u.", StatusCode);
		goto cleanup;
	}

	BYTE ResponseBytes[8193];
	DWORD TotalBytes = 0;
	for (;;)
	{
		DWORD AvailableBytes = 0;
		if (!WinHttpQueryDataAvailable(Request, &AvailableBytes))
		{
			StrCpyNW(ErrorText, L"Failed while reading update response.", (int)ErrorCount);
			goto cleanup;
		}
		if (AvailableBytes == 0)
		{
			break;
		}
		if (TotalBytes + AvailableBytes >= sizeof(ResponseBytes))
		{
			StrCpyNW(ErrorText, L"Update response is too large.", (int)ErrorCount);
			goto cleanup;
		}

		DWORD ReadBytes = 0;
		if (!WinHttpReadData(Request, ResponseBytes + TotalBytes, AvailableBytes, &ReadBytes))
		{
			StrCpyNW(ErrorText, L"Failed while downloading update response.", (int)ErrorCount);
			goto cleanup;
		}
		TotalBytes += ReadBytes;
	}
	ResponseBytes[TotalBytes] = 0;

	if (TotalBytes == 0)
	{
		StrCpyNW(ErrorText, L"Update response was empty.", (int)ErrorCount);
		goto cleanup;
	}

	UINT CodePage = CP_UTF8;
	DWORD ConvertFlags = MB_ERR_INVALID_CHARS;
	int WideChars = MultiByteToWideChar(CodePage, ConvertFlags, (LPCCH)ResponseBytes, (int)TotalBytes, NULL, 0);
	if (WideChars <= 0)
	{
		CodePage = CP_ACP;
		ConvertFlags = 0;
		WideChars = MultiByteToWideChar(CodePage, ConvertFlags, (LPCCH)ResponseBytes, (int)TotalBytes, NULL, 0);
	}
	if (WideChars <= 0 || (SIZE_T)WideChars >= TextCount)
	{
		StrCpyNW(ErrorText, L"Update response encoding is invalid.", (int)ErrorCount);
		goto cleanup;
	}
	if (MultiByteToWideChar(CodePage, ConvertFlags, (LPCCH)ResponseBytes, (int)TotalBytes, Text, (int)TextCount) <= 0)
	{
		StrCpyNW(ErrorText, L"Failed to decode update response.", (int)ErrorCount);
		goto cleanup;
	}
	Text[WideChars] = 0;
	Result = TRUE;

cleanup:
	if (Request) WinHttpCloseHandle(Request);
	if (Connection) WinHttpCloseHandle(Connection);
	if (Session) WinHttpCloseHandle(Session);
	return Result;
}

static BOOL Config__ParseUpdateMetadata(LPCWSTR Metadata, Config__UpdateCheckResult* Result)
{
	WCHAR Buffer[4096];
	StrCpyNW(Buffer, Metadata, _countof(Buffer));

	WCHAR* Context = NULL;
	WCHAR* Line = wcstok_s(Buffer, L"\n", &Context);
	while (Line)
	{
		Config__TrimText(Line);
		if (Line[0] && Line[0] != L'#' && Line[0] != L';')
		{
			if (!Config__ReadKeyValue(Line, L"version", Result->LatestVersion, _countof(Result->LatestVersion)) &&
				!Config__ReadKeyValue(Line, L"description", Result->Description, _countof(Result->Description)) &&
				!Config__ReadKeyValue(Line, L"url", Result->Url, _countof(Result->Url)) &&
				!Config__ReadKeyValue(Line, L"link", Result->Url, _countof(Result->Url)))
			{
				if (Result->LatestVersion[0] == 0)
				{
					StrCpyNW(Result->LatestVersion, Line, _countof(Result->LatestVersion));
				}
				else if (Result->Description[0] == 0)
				{
					StrCpyNW(Result->Description, Line, _countof(Result->Description));
				}
				else if (Result->Url[0] == 0)
				{
					StrCpyNW(Result->Url, Line, _countof(Result->Url));
				}
			}
		}
		Line = wcstok_s(NULL, L"\n", &Context);
	}

	Config__TrimText(Result->LatestVersion);
	Config__TrimText(Result->Description);
	Config__TrimText(Result->Url);

	if (Result->LatestVersion[0] == 0)
	{
		StrCpyNW(Result->Error, L"Update metadata missing version.", _countof(Result->Error));
		return FALSE;
	}
	if (Result->Url[0] == 0)
	{
		StrCpyNW(Result->Error, L"Update metadata missing URL.", _countof(Result->Error));
		return FALSE;
	}
	if (StrCmpNIW(Result->Url, L"https://", 8) != 0)
	{
		StrCpyNW(Result->Error, L"Update URL must start with https://", _countof(Result->Error));
		return FALSE;
	}
	if (Result->Description[0] == 0)
	{
		StrCpyNW(Result->Description, L"A newer version is available.", _countof(Result->Description));
	}

	return TRUE;
}

static void Config__RunUpdateCheck(Config__UpdateCheckResult* Result)
{
	ZeroMemory(Result, sizeof(*Result));

	WCHAR Metadata[4096];
	if (!Config__FetchUpdateMetadata(Metadata, _countof(Metadata), Result->Error, _countof(Result->Error)))
	{
		return;
	}

	if (!Config__ParseUpdateMetadata(Metadata, Result))
	{
		if (Result->Error[0] == 0)
		{
			StrCpyNW(Result->Error, L"Update metadata format is invalid.", _countof(Result->Error));
		}
		return;
	}

	Result->RequestSucceeded = TRUE;
	Result->UpdateAvailable = Config__CompareVersions(Result->LatestVersion, CAMSTUDIO_VERSION_W) > 0;
}

static INT_PTR CALLBACK Config__UpdateDialogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	Config__UpdateDialogData* Data = (Config__UpdateDialogData*)GetWindowLongPtrW(Window, GWLP_USERDATA);

	switch (Message)
	{
	case WM_INITDIALOG:
		Data = (Config__UpdateDialogData*)LParam;
		SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)Data);
		SetDlgItemTextW(Window, ID_UPDATE_VERSION, Data->Version);
		SetDlgItemTextW(Window, ID_UPDATE_DESCRIPTION, Data->Description);
		return TRUE;

	case WM_COMMAND:
		if (LOWORD(WParam) == ID_UPDATE_VIEW)
		{
			ShellExecuteW(Window, L"open", Data->Url, NULL, NULL, SW_SHOWNORMAL);
			EndDialog(Window, TRUE);
			return TRUE;
		}
		if (LOWORD(WParam) == ID_UPDATE_CLOSE || LOWORD(WParam) == IDCANCEL || LOWORD(WParam) == IDOK)
		{
			EndDialog(Window, TRUE);
			return TRUE;
		}
		break;

	case WM_CLOSE:
		EndDialog(Window, TRUE);
		return TRUE;
	}

	return FALSE;
}

static void Config__ShowUpdateAvailableDialog(HWND Parent, const Config__UpdateCheckResult* Result)
{
	Config__UpdateDialogData Data = { 0 };
	StrCpyNW(Data.Version, Result->LatestVersion, _countof(Data.Version));
	StrCpyNW(Data.Description, Result->Description, _countof(Data.Description));
	StrCpyNW(Data.Url, Result->Url, _countof(Data.Url));

	BYTE __declspec(align(4)) DialogData[4096];
	ZeroMemory(DialogData, sizeof(DialogData));
	BYTE* End = DialogData + sizeof(DialogData);
	BYTE* Ptr = DialogData;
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
		const WCHAR Title[] = L"CamStudio Update Available";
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
	Ptr = Config__DoDialogItem(Ptr, "A newer version of CamStudio is available.", -1, CONTROL_STATIC, 0, 8, 8, 254, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Latest Version:", -1, CONTROL_STATIC, 0, 8, 24, 74, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "", ID_UPDATE_VERSION, CONTROL_STATIC, 0, 86, 24, 176, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "", ID_UPDATE_DESCRIPTION, CONTROL_STATIC, SS_LEFT, 8, 42, 254, 44);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "View Update", ID_UPDATE_VIEW, CONTROL_BUTTON, WS_TABSTOP | BS_DEFPUSHBUTTON, 94, 92, 76, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Close", ID_UPDATE_CLOSE, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 178, 92, 64, 14);
	ItemCount++;

	*Dialog = (DLGTEMPLATE)
	{
		.style = DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU,
		.cdit = ItemCount,
		.cx = 272,
		.cy = 114,
	};

	Assert(Ptr <= End);
	DialogBoxIndirectParamW(GetModuleHandleW(NULL), (LPCDLGTEMPLATEW)DialogData, Parent, Config__UpdateDialogProc, (LPARAM)&Data);
}
// currently open dialog window
static HWND gDialogWindow;
static HANDLE gUpdateCheckThread;
static volatile LONG gUpdateCheckInProgress;
static HFONT gSettingsLinkFont;

// current control to set shortcut
struct
{
	WNDPROC WindowProc;
	Config* Config;
	int Control;
}
static gConfigShortcut;

static DWORD WINAPI Config__UpdateCheckThreadProc(LPVOID Parameter)
{
	HWND Window = (HWND)Parameter;
	Config__UpdateCheckResult* Result = (Config__UpdateCheckResult*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(Config__UpdateCheckResult));
	if (Result)
	{
		Config__RunUpdateCheck(Result);
	}

	if (!PostMessageW(Window, WM_CONFIG_UPDATE_DONE, 0, (LPARAM)Result))
	{
		if (Result)
		{
			HeapFree(GetProcessHeap(), 0, Result);
		}
		InterlockedExchange(&gUpdateCheckInProgress, 0);
	}

	return 0;
}

static BOOL Config__StartUpdateCheck(HWND Window)
{
	if (InterlockedCompareExchange(&gUpdateCheckInProgress, 1, 0) != 0)
	{
		return FALSE;
	}

	SetDlgItemTextW(Window, ID_CHECK_UPDATES_LINK, L"Checking for updates...");
	EnableWindow(GetDlgItem(Window, ID_CHECK_UPDATES_LINK), FALSE);

	HANDLE Thread = CreateThread(NULL, 0, Config__UpdateCheckThreadProc, Window, 0, NULL);
	if (!Thread)
	{
		InterlockedExchange(&gUpdateCheckInProgress, 0);
		SetDlgItemTextW(Window, ID_CHECK_UPDATES_LINK, L"Check For Updates");
		EnableWindow(GetDlgItem(Window, ID_CHECK_UPDATES_LINK), TRUE);
		MessageBoxW(Window, L"Failed to start update check.", CAMSTUDIO_TITLE, MB_ICONERROR);
		return FALSE;
	}

	if (gUpdateCheckThread)
	{
		CloseHandle(gUpdateCheckThread);
	}
	gUpdateCheckThread = Thread;
	return TRUE;
}

static void Config__UpdateVideoProfiles(HWND Window, DWORD Codec)
{
	HWND Control = GetDlgItem(Window, ID_VIDEO_PROFILE);
	ComboBox_ResetContent(Control);

	if (Codec == CONFIG_VIDEO_H264)
	{
		ComboBox_AddString(Control, L"Base");
		ComboBox_AddString(Control, L"Main");
		ComboBox_AddString(Control, L"High");

		ComboBox_SetItemData(Control, 0, CONFIG_VIDEO_BASE);
		ComboBox_SetItemData(Control, 1, CONFIG_VIDEO_MAIN);
		ComboBox_SetItemData(Control, 2, CONFIG_VIDEO_HIGH);
		ComboBox_SetCurSel(Control, 2);
	}
	else if (Codec == CONFIG_VIDEO_H265)
	{
		ComboBox_AddString(Control, L"Main (8-bit)");
		ComboBox_AddString(Control, L"Main10 (10-bit)");

		ComboBox_SetItemData(Control, 0, CONFIG_VIDEO_MAIN);
		ComboBox_SetItemData(Control, 1, CONFIG_VIDEO_MAIN_10);
		ComboBox_SetCurSel(Control, 1);
	}
	else if (Codec == CONFIG_VIDEO_AV1)
	{
		ComboBox_AddString(Control, L"Main (8-bit)");
		ComboBox_AddString(Control, L"Main (10-bit)");

		ComboBox_SetItemData(Control, 0, CONFIG_VIDEO_MAIN);
		ComboBox_SetItemData(Control, 1, CONFIG_VIDEO_MAIN_10);
		ComboBox_SetCurSel(Control, 1);
	}
}

static void Config__SelectVideoProfile(HWND Window, DWORD Codec, DWORD Profile)
{
	HWND Control = GetDlgItem(Window, ID_VIDEO_PROFILE);
	DWORD Count = (DWORD)ComboBox_GetCount(Control);
	for (DWORD i = 0; i < Count; i++)
	{
		DWORD Item = (DWORD)ComboBox_GetItemData(Control, i);
		if (Item == Profile)
		{
			ComboBox_SetCurSel(Control, i);
			return;
		}
	}
	ComboBox_SetCurSel(Control, Count - 1);
}

// CB_GETCURSEL returns -1 when nothing is selected (empty list or a selection
// reset). Never use that value as an index; keep a sensible fallback instead.
static LRESULT Config__GetComboIndex(HWND Window, int Control, LRESULT Fallback)
{
	LRESULT Index = SendDlgItemMessageW(Window, Control, CB_GETCURSEL, 0, 0);
	return Index < 0 ? Fallback : Index;
}

static DWORD Config__GetSelectedVideoProfile(HWND Window)
{
	HWND Control = GetDlgItem(Window, ID_VIDEO_PROFILE);
	int Selected = ComboBox_GetCurSel(Control);
	if (Selected < 0)
	{
		// An empty or unselected combo must not index item data with -1.
		Selected = 0;
	}
	return (DWORD)ComboBox_GetItemData(Control, Selected);
}

static void Config__UpdateAudioBitrate(HWND Window, DWORD Codec, DWORD AudioBitrate)
{
	HWND Control = GetDlgItem(Window, ID_AUDIO_BITRATE);
	ComboBox_ResetContent(Control);

	if (Codec == CONFIG_AUDIO_AAC)
	{
		for (const DWORD* Bitrate = gAudioBitrates; *Bitrate; Bitrate++)
		{
			WCHAR Text[64];
			StrFormat(Text, L"%u", *Bitrate);
			ComboBox_AddString(Control, Text);
		}

		WCHAR Text[64];
		StrFormat(Text, L"%u", AudioBitrate);
		ComboBox_SelectString(Control, -1, Text);

	}
	else if (Codec == CONFIG_AUDIO_FLAC)
	{
		ComboBox_AddString(Control, L"auto");
		ComboBox_SetCurSel(Control, 0);
	}
}

static void Config__FormatKey(DWORD KeyMod, WCHAR* Text)
{
	if (KeyMod == 0)
	{
		StrCpyW(Text, L"[none]");
		return;
	}

	DWORD Mod = HOT_GET_MOD(KeyMod);

	Text[0] = 0;
	if (Mod & MOD_CONTROL) StrCatW(Text, L"Ctrl + ");
	if (Mod & MOD_WIN)     StrCatW(Text, L"Win + ");
	if (Mod & MOD_ALT)     StrCatW(Text, L"Alt + ");
	if (Mod & MOD_SHIFT)   StrCatW(Text, L"Shift + ");

	struct
	{
		DWORD Key;
		LPWSTR Text;
	}
	static const Overrides[] =
	{
		{ VK_PAUSE,    L"Pause"    },
		{ VK_SNAPSHOT, L"PrtScr"   },
		{ VK_PRIOR,    L"PageUp"   },
		{ VK_NEXT,     L"PageDown" },
		{ VK_END,      L"End"      },
		{ VK_HOME,     L"Home"     },
		{ VK_LEFT,     L"Left"     },
		{ VK_UP,       L"Up"       },
		{ VK_RIGHT,    L"Right"    },
		{ VK_DOWN,     L"Down"     },
		{ VK_INSERT,   L"Insert"   },
		{ VK_DELETE,   L"Delete"   },
	};

	for (size_t i = 0; i < ARRAYSIZE(Overrides); i++)
	{
		if (Overrides[i].Key == HOT_GET_KEY(KeyMod))
		{
			StrCatW(Text, Overrides[i].Text);
			return;
		}
	}

	WCHAR KeyText[32];
	UINT ScanCode = MapVirtualKeyW(HOT_GET_KEY(KeyMod), MAPVK_VK_TO_VSC);
	if (GetKeyNameTextW(ScanCode << 16, KeyText, _countof(KeyText)) == 0)
	{
		StrFormat(KeyText, L"[0x%02x]", HOT_GET_KEY(KeyMod));
	}

	StrCatW(Text, KeyText);
}

static void Config__FreeMicrophoneCombo(HWND Window)
{
	HWND Control = GetDlgItem(Window, ID_AUDIO_MICROPHONE_DEVICE);
	if (!Control)
	{
		return;
	}

	LRESULT Count = ComboBox_GetCount(Control);
	for (LRESULT Index = 0; Index < Count; Index++)
	{
		LPWSTR DeviceId = (LPWSTR)ComboBox_GetItemData(Control, (int)Index);
		if (DeviceId && DeviceId != (LPWSTR)CB_ERR)
		{
			CoTaskMemFree(DeviceId);
		}
	}
}

static void Config__PopulateMicrophoneCombo(HWND Window)
{
	HWND Control = GetDlgItem(Window, ID_AUDIO_MICROPHONE_DEVICE);
	if (!Control)
	{
		return;
	}

	ComboBox_ResetContent(Control);
	ComboBox_AddString(Control, L"[default]");
	ComboBox_SetItemData(Control, 0, 0);

	LPWSTR Names[32] = { 0 };
	LPWSTR Ids[32] = { 0 };
	DWORD Count = AudioCapture_EnumerateMicrophones(Names, Ids, _countof(Names));
	for (DWORD Index = 0; Index < Count; Index++)
	{
		LPCWSTR Name = Names[Index] ? Names[Index] : L"[unknown]";
		int Item = ComboBox_AddString(Control, Name);
		if (Item != CB_ERR && Item != CB_ERRSPACE)
		{
			ComboBox_SetItemData(Control, Item, (LPARAM)Ids[Index]);
		}
		else if (Ids[Index])
		{
			CoTaskMemFree(Ids[Index]);
		}

		if (Names[Index])
		{
			CoTaskMemFree(Names[Index]);
		}
	}
}

static void Config__UpdateApplicationLocalAudioControl(HWND Window)
{
	BOOL CanCaptureLocal = AudioCapture_CanCaptureApplicationLocal();
	BOOL CaptureAudio = IsDlgButtonChecked(Window, ID_AUDIO_CAPTURE) == BST_CHECKED;
	BOOL AppLocal = IsDlgButtonChecked(Window, ID_AUDIO_APPLICATION_LOCAL) == BST_CHECKED;
	EnableWindow(GetDlgItem(Window, ID_AUDIO_APPLICATION_LOCAL), CanCaptureLocal && CaptureAudio);
	EnableWindow(GetDlgItem(Window, ID_AUDIO_APPLICATION_LOCAL_FALLBACK), CanCaptureLocal && CaptureAudio && AppLocal);
}

static void Config__SetDialogValues(HWND Window, Config* C)
{
	Config__UpdateVideoProfiles(Window, C->VideoCodec);
	Config__UpdateAudioBitrate(Window, C->AudioCodec, C->AudioBitrate);

	// capture
	CheckDlgButton(Window, ID_MOUSE_CURSOR, C->MouseCursor);
	CheckDlgButton(Window, ID_ONLY_CLIENT_AREA, C->OnlyClientArea);
	CheckDlgButton(Window, ID_SHOW_RECORDING_BORDER, C->ShowRecordingBorder);
	CheckDlgButton(Window, ID_ROUNDED_CORNERS, C->KeepRoundedWindowCorners);
	CheckDlgButton(Window, ID_GPU_ENCODER, C->HardwareEncoder);
	SendDlgItemMessageW(Window, ID_GPU_ENCODER + 1, CB_SETCURSEL, C->HardwarePreferIntegrated ? 0 : 1, 0);
	SetDlgItemInt(Window, ID_START_DELAY_SEC, min(5, C->StartDelaySec), FALSE);
	CheckDlgButton(Window, ID_START_DELAY_OVERLAY, C->ShowStartCountdownOverlay);
	CheckDlgButton(Window, ID_SHOW_PREFLIGHT, C->ShowPreflight);
	CheckDlgButton(Window, ID_SHOW_RECORDING_HUD, C->ShowRecordingHUD);

	// output
	SetDlgItemTextW(Window, ID_OUTPUT_FOLDER, C->OutputFolder);
	CheckDlgButton(Window, ID_OPEN_FOLDER, C->OpenFolder);
	CheckDlgButton(Window, ID_FRAGMENTED_MP4, C->FragmentedOutput);
	CheckDlgButton(Window, ID_LIMIT_LENGTH, C->EnableLimitLength);
	CheckDlgButton(Window, ID_LIMIT_SIZE, C->EnableLimitSize);
	SetDlgItemInt(Window, ID_LIMIT_LENGTH + 1, C->LimitLength, FALSE);
	SetDlgItemInt(Window, ID_LIMIT_SIZE + 1, C->LimitSize, FALSE);
	CheckDlgButton(Window, ID_WRITE_DIAGNOSTICS, C->WriteDiagnostics);

	// video
	CheckDlgButton(Window, ID_VIDEO_GAMMA_RESIZE, C->GammaCorrectResize);
	CheckDlgButton(Window, ID_VIDEO_IMPROVED_CONVERT, C->ImprovedColorConversion);
	SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_SETCURSEL, C->VideoCodec, 0);
	Config__SelectVideoProfile(Window, C->VideoCodec, C->VideoProfile);
	SetDlgItemInt(Window, ID_VIDEO_MAX_WIDTH, C->VideoMaxWidth, FALSE);
	SetDlgItemInt(Window, ID_VIDEO_MAX_HEIGHT, C->VideoMaxHeight, FALSE);
	SetDlgItemInt(Window, ID_VIDEO_MAX_FRAMERATE, C->VideoMaxFramerate, FALSE);
	SetDlgItemInt(Window, ID_VIDEO_BITRATE, C->VideoBitrate, FALSE);
	SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_SETCURSEL, min(C->LastPreset, CONFIG_PRESET_QUALITY), 0);

	// audio
	CheckDlgButton(Window, ID_AUDIO_CAPTURE, C->CaptureAudio);
	CheckDlgButton(Window, ID_AUDIO_APPLICATION_LOCAL, C->ApplicationLocalAudio);
	CheckDlgButton(Window, ID_AUDIO_APPLICATION_LOCAL_FALLBACK, C->ApplicationLocalAudioFallback);
	SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_SETCURSEL, C->AudioCodec, 0);
	SendDlgItemMessageW(Window, ID_AUDIO_CHANNELS, CB_SETCURSEL, C->AudioChannels - 1, 0);
	WCHAR Text[64];
	StrFormat(Text, L"%u", C->AudioSamplerate);
	SendDlgItemMessageW(Window, ID_AUDIO_SAMPLERATE, CB_SELECTSTRING, -1, (LPARAM)Text);

	if (C->AudioCodec == CONFIG_AUDIO_AAC)
	{
		StrFormat(Text, L"%u", C->AudioBitrate);
		SendDlgItemMessageW(Window, ID_AUDIO_BITRATE, CB_SELECTSTRING, -1, (LPARAM)Text);
	}
	else if (C->AudioCodec == CONFIG_AUDIO_FLAC)
	{
		SendDlgItemMessageW(Window, ID_AUDIO_BITRATE, CB_SETCURSEL, 0, 0);
	}

	// microphone
	CheckDlgButton(Window, ID_AUDIO_CAPTURE_MICROPHONE, C->CaptureMicrophone);
	SetDlgItemInt(Window, ID_AUDIO_MICROPHONE_VOLUME, min(200, C->MicrophoneVolume), FALSE);

	HWND MicControl = GetDlgItem(Window, ID_AUDIO_MICROPHONE_DEVICE);
	if (C->MicrophoneDeviceId[0] == L'\0')
	{
		ComboBox_SetCurSel(MicControl, 0);
	}
	else
	{
		LRESULT Count = ComboBox_GetCount(MicControl);
		BOOL Selected = FALSE;
		for (LRESULT Index = 1; Index < Count; Index++)
		{
			LPWSTR DeviceId = (LPWSTR)ComboBox_GetItemData(MicControl, (int)Index);
			if (DeviceId && DeviceId != (LPWSTR)CB_ERR && StrCmpW(DeviceId, C->MicrophoneDeviceId) == 0)
			{
				ComboBox_SetCurSel(MicControl, (int)Index);
				Selected = TRUE;
				break;
			}
		}
		if (!Selected)
		{
			ComboBox_SetCurSel(MicControl, 0);
		}
	}

	// shortcuts
	Config__FormatKey(C->ShortcutMonitor, Text);
	SetDlgItemTextW(Window, ID_SHORTCUT_MONITOR, Text);
	SetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_MONITOR), GWLP_USERDATA, C->ShortcutMonitor);
	Config__FormatKey(C->ShortcutWindow, Text);
	SetDlgItemTextW(Window, ID_SHORTCUT_WINDOW, Text);
	SetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_WINDOW), GWLP_USERDATA, C->ShortcutWindow);
	Config__FormatKey(C->ShortcutRegion, Text);
	SetDlgItemTextW(Window, ID_SHORTCUT_REGION, Text);
	SetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_REGION), GWLP_USERDATA, C->ShortcutRegion);
	Config__FormatKey(C->ShortcutPause, Text);
	SetDlgItemTextW(Window, ID_SHORTCUT_PAUSE, Text);
	SetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_PAUSE), GWLP_USERDATA, C->ShortcutPause);

	EnableWindow(GetDlgItem(Window, ID_GPU_ENCODER + 1), C->HardwareEncoder);
	EnableWindow(GetDlgItem(Window, ID_LIMIT_LENGTH + 1), C->EnableLimitLength);
	EnableWindow(GetDlgItem(Window, ID_LIMIT_SIZE + 1), C->EnableLimitSize);

	EnableWindow(GetDlgItem(Window, ID_MOUSE_CURSOR), ScreenCapture_CanHideMouseCursor());
	EnableWindow(GetDlgItem(Window, ID_SHOW_RECORDING_BORDER), ScreenCapture_CanHideRecordingBorder());
	EnableWindow(GetDlgItem(Window, ID_ROUNDED_CORNERS), ScreenCapture_CanDisableRoundedCorners());
	Config__UpdateApplicationLocalAudioControl(Window);

	SetDlgItemTextW(Window, ID_CHECK_UPDATES_LINK, L"Check For Updates");
	EnableWindow(GetDlgItem(Window, ID_CHECK_UPDATES_LINK), InterlockedCompareExchange(&gUpdateCheckInProgress, 0, 0) == 0);
}

void DisableHotKeys(void);
BOOL EnableHotKeys(void);

static LRESULT CALLBACK Config__ShortcutProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	if (Message == WM_GETDLGCODE)
	{
		return DLGC_WANTALLKEYS;
	}

	if (Message == WM_KEYDOWN || Message == WM_SYSKEYDOWN)
	{
		return TRUE;
	}

	if (Message == WM_KEYUP || Message == WM_SYSKEYUP)
	{
		if (WParam != VK_LCONTROL && WParam != VK_RCONTROL && WParam != VK_CONTROL &&
			WParam != VK_LSHIFT && WParam != VK_RSHIFT && WParam != VK_SHIFT &&
			WParam != VK_LMENU && WParam != VK_RMENU && WParam != VK_MENU &&
			WParam != VK_LWIN && WParam != VK_RWIN)
		{
			DWORD Shortcut;
			if (WParam == VK_ESCAPE)
			{
				Shortcut = GetWindowLongW(Window, GWLP_USERDATA);
			}
			else if (WParam == VK_BACK)
			{
				Shortcut = 0;
			}
			else
			{
				DWORD VirtualKey = (DWORD)WParam;
				DWORD Mods = 0
					| ((GetKeyState(VK_CONTROL) >> 15) ? MOD_CONTROL : 0)
					| ((GetKeyState(VK_LWIN) >> 15) ? MOD_WIN : 0)
					| ((GetKeyState(VK_RWIN) >> 15) ? MOD_WIN : 0)
					| ((GetKeyState(VK_MENU) >> 15) ? MOD_ALT : 0)
					| ((GetKeyState(VK_SHIFT) >> 15) ? MOD_SHIFT : 0);

				Shortcut = HOT_KEY(VirtualKey, Mods);
			}

			WCHAR Text[64];
			Config__FormatKey(Shortcut, Text);
			SetDlgItemTextW(gDialogWindow, gConfigShortcut.Control, Text);
			SetWindowLongW(Window, GWLP_USERDATA, Shortcut);

			SetWindowLongPtrW(Window, GWLP_WNDPROC, (LONG_PTR)gConfigShortcut.WindowProc);
			gConfigShortcut.Control = 0;
			EnableHotKeys();
			return FALSE;
		}
	}

	return gConfigShortcut.WindowProc(Window, Message, WParam, LParam);
}

// Fills Paths with the run trace and its rotation backup; returns how many of
// the two exist.
static UINT Config__DiagnosticRunTracePaths(WCHAR Paths[2][MAX_PATH])
{
	WCHAR Directory[MAX_PATH];
	DWORD Length = GetModuleFileNameW(NULL, Directory, _countof(Directory));
	Paths[0][0] = 0;
	Paths[1][0] = 0;
	if (Length == 0 || Length >= _countof(Directory) || !PathRemoveFileSpecW(Directory))
	{
		return 0;
	}

	WCHAR Base[MAX_PATH];
	StrCpyNW(Base, Directory, _countof(Base));
	if (!PathAppendW(Base, L"camstudio-runtrace.txt") ||
		lstrlenW(Base) + 4 >= _countof(Paths[0]))
	{
		return 0;
	}
	StrCpyNW(Paths[0], Base, _countof(Paths[0]));
	StrCpyNW(Paths[1], Base, _countof(Paths[1]));
	StrCatW(Paths[1], L".old");

	return (PathFileExistsW(Paths[0]) ? 1u : 0u) + (PathFileExistsW(Paths[1]) ? 1u : 0u);
}

// Counts (and optionally deletes) the per-recording diagnostic sidecars the app
// creates in the output folder. Only names this app produces are touched.
static UINT Config__DiagnosticSidecars(LPCWSTR Folder, BOOL Delete)
{
	if (Folder == NULL || Folder[0] == 0)
	{
		return 0;
	}

	static const LPCWSTR Patterns[] = { L"*.mp4.diag.txt", L"*.mp4.stoptrace.txt" };
	UINT Count = 0;
	for (int PatternIndex = 0; PatternIndex < 2; PatternIndex++)
	{
		WCHAR Search[MAX_PATH];
		StrCpyNW(Search, Folder, _countof(Search));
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
			if (Data.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
			{
				continue;
			}
			Count++;
			if (Delete)
			{
				WCHAR File[MAX_PATH];
				StrCpyNW(File, Folder, _countof(File));
				if (PathAppendW(File, Data.cFileName))
				{
					DeleteFileW(File);
				}
			}
		} while (FindNextFileW(Find, &Data));
		FindClose(Find);
	}
	return Count;
}

static void Config__DeleteDiagnosticLogs(HWND Window, Config* C)
{
	WCHAR Paths[2][MAX_PATH];
	UINT RunTraceCount = Config__DiagnosticRunTracePaths(Paths);
	UINT SidecarCount = Config__DiagnosticSidecars(C->OutputFolder, FALSE);
	UINT Total = RunTraceCount + SidecarCount;
	WCHAR Text[1024];

	if (Total == 0)
	{
		MessageBoxW(Window, L"No diagnostic logs were found.", L"Delete Diagnostic Logs", MB_ICONINFORMATION);
		return;
	}

	StrFormat(Text,
		L"Delete %u diagnostic log file(s)?\n\n"
		L"This removes camstudio-runtrace.txt next to CamStudio and the .diag.txt / .stoptrace.txt files in:\n\n"
		L"%ls\n\nThis cannot be undone.",
		Total, C->OutputFolder);
	if (MessageBoxW(Window, Text, L"Delete Diagnostic Logs",
		MB_YESNO | MB_ICONWARNING | MB_DEFBUTTON2) != IDYES)
	{
		return;
	}

	UINT Deleted = 0;
	for (int Index = 0; Index < 2; Index++)
	{
		if (PathFileExistsW(Paths[Index]) && DeleteFileW(Paths[Index]))
		{
			Deleted++;
		}
	}
	Deleted += Config__DiagnosticSidecars(C->OutputFolder, TRUE);

	StrFormat(Text, L"Deleted %u diagnostic log file(s).", Deleted);
	MessageBoxW(Window, Text, L"Delete Diagnostic Logs", MB_ICONINFORMATION);
}

static LRESULT CALLBACK Config__DialogProc(HWND Window, UINT Message, WPARAM WParam, LPARAM LParam)
{
	if (Message == WM_INITDIALOG)
	{
		Config* C = (Config*)LParam;
		SetWindowLongPtrW(Window, GWLP_USERDATA, (LONG_PTR)C);

		SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_ADDSTRING, 0, (LPARAM)L"H264 / AVC");
		SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_ADDSTRING, 0, (LPARAM)L"H265 / HEVC");
		SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_ADDSTRING, 0, (LPARAM)L"AV1");
		SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_ADDSTRING, 0, (LPARAM)L"Performance");
		SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_ADDSTRING, 0, (LPARAM)L"Balanced");
		SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_ADDSTRING, 0, (LPARAM)L"Quality");

		SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_ADDSTRING, 0, (LPARAM)L"AAC");
		SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_ADDSTRING, 0, (LPARAM)L"FLAC");

		SendDlgItemMessageW(Window, ID_AUDIO_CHANNELS, CB_ADDSTRING, 0, (LPARAM)L"1");
		SendDlgItemMessageW(Window, ID_AUDIO_CHANNELS, CB_ADDSTRING, 0, (LPARAM)L"2");

		SendDlgItemMessageW(Window, ID_AUDIO_SAMPLERATE, CB_ADDSTRING, 0, (LPARAM)L"44100");
		SendDlgItemMessageW(Window, ID_AUDIO_SAMPLERATE, CB_ADDSTRING, 0, (LPARAM)L"48000");
		Config__PopulateMicrophoneCombo(Window);

		SendDlgItemMessageW(Window, ID_GPU_ENCODER + 1, CB_ADDSTRING, 0, (LPARAM)L"Prefer iGPU");
		SendDlgItemMessageW(Window, ID_GPU_ENCODER + 1, CB_ADDSTRING, 0, (LPARAM)L"Prefer dGPU");

		Config__SetDialogValues(Window, C);
		if (!gSettingsLinkFont)
		{
			HFONT BaseFont = (HFONT)SendMessageW(Window, WM_GETFONT, 0, 0);
			if (!BaseFont)
			{
				BaseFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
			}

			LOGFONTW FontInfo = { 0 };
			if (BaseFont && GetObjectW(BaseFont, sizeof(FontInfo), &FontInfo))
			{
				FontInfo.lfUnderline = TRUE;
				FontInfo.lfWeight = FW_NORMAL;
				gSettingsLinkFont = CreateFontIndirectW(&FontInfo);
			}
			if (!gSettingsLinkFont)
			{
				gSettingsLinkFont = (HFONT)GetStockObject(DEFAULT_GUI_FONT);
			}
		}
		SendDlgItemMessageW(Window, ID_CHECK_UPDATES_LINK, WM_SETFONT, (WPARAM)gSettingsLinkFont, TRUE);

		SetForegroundWindow(Window);
		gDialogWindow = Window;
		gConfigShortcut.Control = 0;
		return TRUE;
	}
	else if (Message == WM_CONFIG_UPDATE_DONE)
	{
		Config__UpdateCheckResult* Result = (Config__UpdateCheckResult*)LParam;
		InterlockedExchange(&gUpdateCheckInProgress, 0);
		SetDlgItemTextW(Window, ID_CHECK_UPDATES_LINK, L"Check For Updates");
		EnableWindow(GetDlgItem(Window, ID_CHECK_UPDATES_LINK), TRUE);
		if (gUpdateCheckThread)
		{
			CloseHandle(gUpdateCheckThread);
			gUpdateCheckThread = NULL;
		}

		if (!Result)
		{
			MessageBoxW(Window, L"Update check failed.", CAMSTUDIO_TITLE, MB_ICONERROR);
			return TRUE;
		}

		if (!Result->RequestSucceeded)
		{
			LPCWSTR ErrorText = Result->Error[0] ? Result->Error : L"Update check failed.";
			MessageBoxW(Window, ErrorText, CAMSTUDIO_TITLE, MB_ICONWARNING);
		}
		else if (Result->UpdateAvailable)
		{
			Config__ShowUpdateAvailableDialog(Window, Result);
		}
		else
		{
			WCHAR Text[320];
			StrFormat(Text, L"CamStudio %ls is up to date.\nLatest available version: %ls", CAMSTUDIO_VERSION_W, Result->LatestVersion);
			MessageBoxW(Window, Text, CAMSTUDIO_TITLE, MB_ICONINFORMATION);
		}

		HeapFree(GetProcessHeap(), 0, Result);
		return TRUE;
	}
	else if (Message == WM_DESTROY)
	{
		Config__FreeMicrophoneCombo(Window);
		InterlockedExchange(&gUpdateCheckInProgress, 0);
		if (gUpdateCheckThread)
		{
			CloseHandle(gUpdateCheckThread);
			gUpdateCheckThread = NULL;
		}
		if (gSettingsLinkFont && gSettingsLinkFont != (HFONT)GetStockObject(DEFAULT_GUI_FONT))
		{
			DeleteObject(gSettingsLinkFont);
		}
		gSettingsLinkFont = NULL;
		gDialogWindow = NULL;
	}
	else if (Message == WM_COMMAND)
	{
		Config* C = (Config*)GetWindowLongPtrW(Window, GWLP_USERDATA);
		int Control = LOWORD(WParam);
		if (Control == ID_OK)
		{
			// capture
			C->MouseCursor = IsDlgButtonChecked(Window, ID_MOUSE_CURSOR);
			C->OnlyClientArea = IsDlgButtonChecked(Window, ID_ONLY_CLIENT_AREA);
			C->ShowRecordingBorder = IsDlgButtonChecked(Window, ID_SHOW_RECORDING_BORDER);
			C->KeepRoundedWindowCorners = IsDlgButtonChecked(Window, ID_ROUNDED_CORNERS);
			C->HardwareEncoder = IsDlgButtonChecked(Window, ID_GPU_ENCODER);
			C->HardwarePreferIntegrated = Config__GetComboIndex(Window, ID_GPU_ENCODER + 1,
				C->HardwarePreferIntegrated ? 0 : 1) == 0;
			C->StartDelaySec = min(5, GetDlgItemInt(Window, ID_START_DELAY_SEC, NULL, FALSE));
			C->ShowStartCountdownOverlay = IsDlgButtonChecked(Window, ID_START_DELAY_OVERLAY);
			C->ShowPreflight = IsDlgButtonChecked(Window, ID_SHOW_PREFLIGHT);
			C->ShowRecordingHUD = IsDlgButtonChecked(Window, ID_SHOW_RECORDING_HUD);

			// output
			GetDlgItemTextW(Window, ID_OUTPUT_FOLDER, C->OutputFolder, _countof(C->OutputFolder));
			C->OpenFolder = IsDlgButtonChecked(Window, ID_OPEN_FOLDER);
			C->FragmentedOutput = IsDlgButtonChecked(Window, ID_FRAGMENTED_MP4);
			C->EnableLimitLength = IsDlgButtonChecked(Window, ID_LIMIT_LENGTH);
			C->EnableLimitSize = IsDlgButtonChecked(Window, ID_LIMIT_SIZE);
			C->LimitLength = GetDlgItemInt(Window, ID_LIMIT_LENGTH + 1, NULL, FALSE);
			C->LimitSize = GetDlgItemInt(Window, ID_LIMIT_SIZE + 1, NULL, FALSE);
			C->WriteDiagnostics = IsDlgButtonChecked(Window, ID_WRITE_DIAGNOSTICS);
			// video
			C->GammaCorrectResize = IsDlgButtonChecked(Window, ID_VIDEO_GAMMA_RESIZE);
			C->ImprovedColorConversion = IsDlgButtonChecked(Window, ID_VIDEO_IMPROVED_CONVERT);
			C->VideoCodec = (DWORD)Config__GetComboIndex(Window, ID_VIDEO_CODEC, C->VideoCodec);
			C->VideoProfile = Config__GetSelectedVideoProfile(Window);
			C->VideoMaxWidth = GetDlgItemInt(Window, ID_VIDEO_MAX_WIDTH, NULL, FALSE);
			C->VideoMaxHeight = GetDlgItemInt(Window, ID_VIDEO_MAX_HEIGHT, NULL, FALSE);
			C->VideoMaxFramerate = GetDlgItemInt(Window, ID_VIDEO_MAX_FRAMERATE, NULL, FALSE);
			C->VideoBitrate = GetDlgItemInt(Window, ID_VIDEO_BITRATE, NULL, FALSE);
			C->LastPreset = (DWORD)Config__GetComboIndex(Window, ID_VIDEO_PRESET, C->LastPreset);
			if (C->LastPreset > CONFIG_PRESET_QUALITY)
			{
				C->LastPreset = CONFIG_PRESET_BALANCED;
			}
			// audio
			C->CaptureAudio = IsDlgButtonChecked(Window, ID_AUDIO_CAPTURE);
			C->ApplicationLocalAudio = IsDlgButtonChecked(Window, ID_AUDIO_APPLICATION_LOCAL);
			C->ApplicationLocalAudioFallback = IsDlgButtonChecked(Window, ID_AUDIO_APPLICATION_LOCAL_FALLBACK);
			C->AudioCodec = (DWORD)Config__GetComboIndex(Window, ID_AUDIO_CODEC, C->AudioCodec);
			C->AudioChannels = (DWORD)Config__GetComboIndex(Window, ID_AUDIO_CHANNELS,
				(LRESULT)C->AudioChannels - 1) + 1;
			LRESULT SamplerateIndex = Config__GetComboIndex(Window, ID_AUDIO_SAMPLERATE, -1);
			if (SamplerateIndex >= 0)
			{
				C->AudioSamplerate = gAudioSamplerates[SamplerateIndex];
			}
			if (C->AudioCodec == CONFIG_AUDIO_AAC)
			{
				LRESULT BitrateIndex = Config__GetComboIndex(Window, ID_AUDIO_BITRATE, -1);
				if (BitrateIndex >= 0)
				{
					C->AudioBitrate = gAudioBitrates[BitrateIndex];
				}
			}
			// microphone
			C->CaptureMicrophone = IsDlgButtonChecked(Window, ID_AUDIO_CAPTURE_MICROPHONE);
			C->MicrophoneVolume = min(200, GetDlgItemInt(Window, ID_AUDIO_MICROPHONE_VOLUME, NULL, FALSE));
			{
				HWND MicControl = GetDlgItem(Window, ID_AUDIO_MICROPHONE_DEVICE);
				LRESULT MicIndex = ComboBox_GetCurSel(MicControl);
				if (MicIndex > 0)
				{
					LPWSTR DeviceId = (LPWSTR)ComboBox_GetItemData(MicControl, (int)MicIndex);
					if (DeviceId && DeviceId != (LPWSTR)CB_ERR)
					{
						StrCpyNW(C->MicrophoneDeviceId, DeviceId, _countof(C->MicrophoneDeviceId));
					}
					else
					{
						C->MicrophoneDeviceId[0] = L'\0';
					}
				}
				else
				{
					C->MicrophoneDeviceId[0] = L'\0';
				}
			}
			// shortcuts
			C->ShortcutMonitor = GetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_MONITOR), GWLP_USERDATA);
			C->ShortcutWindow = GetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_WINDOW), GWLP_USERDATA);
			C->ShortcutRegion = GetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_REGION), GWLP_USERDATA);
			C->ShortcutPause = GetWindowLongW(GetDlgItem(Window, ID_SHORTCUT_PAUSE), GWLP_USERDATA);

			Config__Clamp(C);
			EndDialog(Window, TRUE);
			return TRUE;
		}
		else if (Control == ID_DELETE_DIAGNOSTICS)
		{
			Config__DeleteDiagnosticLogs(Window, C);
			return TRUE;
		}
		else if (Control == ID_CANCEL)
		{
			EndDialog(Window, FALSE);
			return TRUE;
		}
		else if (Control == ID_DEFAULTS)
		{
			Config DefaultConfig;
			Config_Defaults(&DefaultConfig);
			Config__SetDialogValues(Window, &DefaultConfig);
			if (gConfigShortcut.Control)
			{
				SetWindowLongPtrW(GetDlgItem(Window, gConfigShortcut.Control), GWLP_WNDPROC, (LONG_PTR)gConfigShortcut.WindowProc);
				gConfigShortcut.Control = 0;
				EnableHotKeys();
			}
			return TRUE;
		}
		else if (Control == ID_ABOUT)
		{
			DLGTEMPLATE* AboutDlg = HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 4096);
			if (!AboutDlg) return FALSE;

			AboutDlg->style = WS_POPUP | WS_BORDER | WS_SYSMENU | DS_MODALFRAME | DS_CENTER | DS_SHELLFONT | WS_CAPTION;
			AboutDlg->cx = 300;
			AboutDlg->cy = 264;
			AboutDlg->cdit = 10;

			BYTE* ptr = (BYTE*)(AboutDlg + 1);

			*(WORD*)ptr = 0; ptr += sizeof(WORD);
			*(WORD*)ptr = 0; ptr += sizeof(WORD);
			wcscpy((WCHAR*)ptr, L"About CamStudio");
			ptr += (wcslen(L"About CamStudio") + 1) * sizeof(WCHAR);

			*(WORD*)ptr = 9; ptr += sizeof(WORD);
			wcscpy((WCHAR*)ptr, L"Segoe UI");
			ptr += (wcslen(L"Segoe UI") + 1) * sizeof(WCHAR);

			ptr = Config__DoDialogItem(ptr, "CamStudio", -1, 0x0082/*STATIC*/,
				SS_CENTER | SS_NOPREFIX, 8, 10, 284, 14);
			ptr = Config__DoDialogItem(ptr, "Version: " CAMSTUDIO_VERSION, -1, 0x0082/*STATIC*/,
				SS_CENTER, 8, 24, 284, 12);
			ptr = Config__DoDialogItem(ptr, "Based on:", -1, 0x0082/*STATIC*/,
				SS_CENTER, 8, 40, 284, 12);
			ptr = Config__DoDialogItem(ptr, "https://github.com/mmozeiko/wcap", ID_ABOUT_ORIGINAL_LINK, 0x0082/*STATIC*/,
				SS_CENTER | SS_NOTIFY, 8, 52, 284, 12);
			ptr = Config__DoDialogItem(ptr, "by M\304\201rti\305\206\305\241 Mo\305\276eiko, Vincent H\303\251bert, Phillip Trudeau",
				-1, 0x0082/*STATIC*/, SS_CENTER, 8, 64, 284, 12);
			ptr = Config__DoDialogItem(ptr,
				"CamStudio is free software under the GNU General Public License, version 2 or later, with ABSOLUTELY NO WARRANTY. See LICENSE and NOTICE.\n\n"
				"The CamStudio name originates with Rendersoft Software, publisher of versions 1 and 2.0. Version 2.0 was released as open source; version 2.1 was not. Versions 2.5 to 2.7 were released as open source from camstudio.org.\n\n"
				"Not affiliated with Rendersoft Software, TechSmith Corporation (Camtasia) or Adobe Inc. (Captivate). Camtasia is a trademark of TechSmith Corporation.",
				-1, 0x0082/*STATIC*/, SS_LEFT, 8, 82, 284, 104);
			ptr = Config__DoDialogItem(ptr, "Some additional features added by", -1, 0x0082/*STATIC*/,
				SS_CENTER, 8, 192, 284, 12);
			ptr = Config__DoDialogItem(ptr, "Nick Smith", -1, 0x0082/*STATIC*/,
				SS_CENTER, 8, 204, 284, 12);
			ptr = Config__DoDialogItem(ptr, "https://nickthegeek.com", ID_ABOUT_NICK_LINK, 0x0082/*STATIC*/,
				SS_CENTER | SS_NOTIFY, 8, 216, 284, 12);
			ptr = Config__DoDialogItem(ptr, "Close", IDOK, 0x0080/*BUTTON*/,
				BS_PUSHBUTTON | WS_TABSTOP | BS_DEFPUSHBUTTON, 110, 234, 80, 16);

			// the template is built by hand into a fixed buffer - never hand the shell
			// a truncated one if the text above ever grows past it
			if (ptr > (BYTE*)AboutDlg + 4096)
			{
				HeapFree(GetProcessHeap(), 0, AboutDlg);
				MessageBoxW(Window, L"About dialog template is too large.", L"Error", MB_OK | MB_ICONERROR);
				return TRUE;
			}

			INT_PTR result = DialogBoxIndirectParam(
				GetModuleHandle(NULL),
				AboutDlg,
				Window,
				AboutDialogProc,
				0);

			HeapFree(GetProcessHeap(), 0, AboutDlg);

			if (result == -1) {
				MessageBoxW(Window, L"Failed to create About dialog", L"Error", MB_OK | MB_ICONERROR);
			}
			return TRUE;
		}
		else if (Control == ID_DONATE)
		{
			Config_ShowDonateDialog(Window);
			return TRUE;
		}
		else if (Control == ID_CHECK_UPDATES_LINK && HIWORD(WParam) == STN_CLICKED)
		{
			Config__StartUpdateCheck(Window);
			return TRUE;
		}
		else if (Control == ID_VIDEO_CODEC && HIWORD(WParam) == CBN_SELCHANGE)
		{
			LRESULT Index = SendDlgItemMessageW(Window, ID_VIDEO_CODEC, CB_GETCURSEL, 0, 0);
			Config__UpdateVideoProfiles(Window, (DWORD)Index);
			return TRUE;
		}
		else if (Control == ID_VIDEO_PRESET && HIWORD(WParam) == CBN_SELCHANGE)
		{
			LRESULT Index = SendDlgItemMessageW(Window, ID_VIDEO_PRESET, CB_GETCURSEL, 0, 0);
			if (Index >= 0)
			{
				Config__ApplyVideoPresetToDialog(Window, (DWORD)Index);
			}
			return TRUE;
		}
		else if (Control == ID_AUDIO_CODEC && HIWORD(WParam) == CBN_SELCHANGE)
		{
			LRESULT Index = SendDlgItemMessageW(Window, ID_AUDIO_CODEC, CB_GETCURSEL, 0, 0);
			Config__UpdateAudioBitrate(Window, (DWORD)Index, C->AudioBitrate);
			return TRUE;
		}
		else if (Control == ID_AUDIO_CAPTURE && HIWORD(WParam) == BN_CLICKED)
		{
			Config__UpdateApplicationLocalAudioControl(Window);
			return TRUE;
		}
		else if (Control == ID_AUDIO_APPLICATION_LOCAL && HIWORD(WParam) == BN_CLICKED)
		{
			Config__UpdateApplicationLocalAudioControl(Window);
			return TRUE;
		}
		else if (Control == ID_GPU_ENCODER && HIWORD(WParam) == BN_CLICKED)
		{
			EnableWindow(GetDlgItem(Window, ID_GPU_ENCODER + 1), (BOOL)SendDlgItemMessageW(Window, ID_GPU_ENCODER, BM_GETCHECK, 0, 0));
			return TRUE;
		}
		else if (Control == ID_LIMIT_LENGTH && HIWORD(WParam) == BN_CLICKED)
		{
			EnableWindow(GetDlgItem(Window, ID_LIMIT_LENGTH + 1), (BOOL)SendDlgItemMessageW(Window, ID_LIMIT_LENGTH, BM_GETCHECK, 0, 0));
			return TRUE;
		}
		else if (Control == ID_LIMIT_SIZE && HIWORD(WParam) == BN_CLICKED)
		{
			EnableWindow(GetDlgItem(Window, ID_LIMIT_SIZE + 1), (BOOL)SendDlgItemMessageW(Window, ID_LIMIT_SIZE, BM_GETCHECK, 0, 0));
			return TRUE;
		}
		else if (Control == ID_OUTPUT_FOLDER + 1)
		{
			// this expects caller has called CoInitializeEx with single or apartment-threaded model
			IFileDialog* Dialog;
			HR(CoCreateInstance(&CLSID_FileOpenDialog, NULL, CLSCTX_INPROC, &IID_IFileDialog, &Dialog));

			WCHAR Text[MAX_PATH];
			GetDlgItemTextW(Window, ID_OUTPUT_FOLDER, Text, _countof(Text));

			IShellItem* Folder;
			if (SUCCEEDED(SHCreateItemFromParsingName(Text, NULL, &IID_IShellItem, &Folder)))
			{
				HR(IFileDialog_SetFolder(Dialog, Folder));
				IShellItem_Release(Folder);
			}

			HR(IFileDialog_SetOptions(Dialog, FOS_NOCHANGEDIR | FOS_PICKFOLDERS | FOS_PATHMUSTEXIST));
			if (SUCCEEDED(IFileDialog_Show(Dialog, Window)) && SUCCEEDED(IFileDialog_GetResult(Dialog, &Folder)))
			{
				LPWSTR Path;
				if (SUCCEEDED(IShellItem_GetDisplayName(Folder, SIGDN_FILESYSPATH, &Path)))
				{
					SetDlgItemTextW(Window, ID_OUTPUT_FOLDER, Path);
					CoTaskMemFree(Path);
				}
				IShellItem_Release(Folder);
			}
			IFileDialog_Release(Dialog);

			return TRUE;
		}
		else if ((Control == ID_SHORTCUT_MONITOR ||
			Control == ID_SHORTCUT_WINDOW ||
			Control == ID_SHORTCUT_REGION ||
			Control == ID_SHORTCUT_PAUSE) && HIWORD(WParam) == BN_CLICKED)
		{
			if (gConfigShortcut.Control == 0)
			{
				SetDlgItemTextW(Window, Control, L"Press new shortcut, [ESC] to cancel, [BACKSPACE] to disable");

				gConfigShortcut.Control = Control;
				gConfigShortcut.Config = C;

				HWND ControlWindow = GetDlgItem(Window, Control);
				gConfigShortcut.WindowProc = (WNDPROC)GetWindowLongPtrW(ControlWindow, GWLP_WNDPROC);
				SetWindowLongPtrW(ControlWindow, GWLP_WNDPROC, (LONG_PTR)&Config__ShortcutProc);
				DisableHotKeys();
			}
		}
	}
	else if (Message == WM_CTLCOLORSTATIC)
	{
		HWND Control = (HWND)LParam;
		if (GetDlgCtrlID(Control) == ID_CHECK_UPDATES_LINK)
		{
			HDC Context = (HDC)WParam;
			SetTextColor(Context, RGB(0, 102, 204));
			SetBkMode(Context, TRANSPARENT);
			return (LRESULT)GetSysColorBrush(COLOR_BTNFACE);
		}
	}
	else if (Message == WM_SETCURSOR)
	{
		HWND Control = (HWND)WParam;
		if (GetDlgCtrlID(Control) == ID_CHECK_UPDATES_LINK)
		{
			SetCursor(LoadCursorW(NULL, IDC_HAND));
			return TRUE;
		}
	}
	return FALSE;
}

typedef struct {
	int Left;
	int Top;
	int Width;
	int Height;
} Config__DialogRect;

typedef struct {
	const char* Text;
	const WORD Id;
	const WORD Item;
	const DWORD Width;
} Config__DialogItem;

typedef struct {
	const char* Caption;
	const Config__DialogRect Rect;
	const Config__DialogItem* Items;
} Config__DialogGroup;

typedef struct {
	const char* Title;
	const char* Font;
	const WORD FontSize;
	const Config__DialogGroup* Groups;
} Config__DialogLayout;

static void* Config__Align(BYTE* Data, SIZE_T Size)
{
	SIZE_T Pointer = (SIZE_T)Data;
	return Data + ((Pointer + Size - 1) & ~(Size - 1)) - Pointer;
}

static BYTE* Config__DoDialogItem(BYTE* Data, LPCSTR Text, WORD Id, WORD Control,
	DWORD Style, int x, int y, int w, int h)
{
	Data = Config__Align(Data, sizeof(DWORD));

	*(DLGITEMTEMPLATE*)Data = (DLGITEMTEMPLATE)
	{
			.style = Style | WS_CHILD | WS_VISIBLE,
			.x = x,
			.y = y + (Control == CONTROL_STATIC ? 2 : 0),
			.cx = w,
			.cy = h - (Control == CONTROL_EDIT ? 2 : 0) - (Control == CONTROL_STATIC ? 2 : 0),
			.id = Id,
	};
	Data += sizeof(DLGITEMTEMPLATE);

	// window class
	Data = Config__Align(Data, sizeof(WORD));
	*(WORD*)Data = 0xffff;
	Data += sizeof(WORD);
	*(WORD*)Data = Control;
	Data += sizeof(WORD);

	// item text
	Data = Config__Align(Data, sizeof(WCHAR));
	int ItemChars = MultiByteToWideChar(CP_UTF8, 0, Text, -1, NULL, 0);
	if (ItemChars <= 0)
	{
		((WCHAR*)Data)[0] = 0;
		ItemChars = 1;
	}
	else
	{
		MultiByteToWideChar(CP_UTF8, 0, Text, -1, (WCHAR*)Data, ItemChars);
	}
	Data += ItemChars * sizeof(WCHAR);

	// create extras
	Data = Config__Align(Data, sizeof(WORD));
	*(WORD*)Data = 0;
	Data += sizeof(WORD);

	return Data;
}
static void Config__DoDialogLayout(const Config__DialogLayout* Layout, BYTE* Data, SIZE_T DataSize)
{
	BYTE* End = Data + DataSize;

	// header
	DLGTEMPLATE* Dialog = (void*)Data;
	Data += sizeof(DLGTEMPLATE);

	// menu
	Data = Config__Align(Data, sizeof(WCHAR));
	*(WCHAR*)Data = 0;
	Data += sizeof(WCHAR);

	// window class
	Data = Config__Align(Data, sizeof(WCHAR));
	*(WCHAR*)Data = 0;
	Data += sizeof(WCHAR);

	// title
	Data = Config__Align(Data, sizeof(WCHAR));
	DWORD TitleChars = MultiByteToWideChar(CP_UTF8, 0, Layout->Title, -1, (WCHAR*)Data, 128);
	Data += TitleChars * sizeof(WCHAR);

	// font size
	Data = Config__Align(Data, sizeof(WORD));
	*(WORD*)Data = Layout->FontSize;
	Data += sizeof(WORD);

	// font name
	Data = Config__Align(Data, sizeof(WCHAR));
	DWORD FontChars = MultiByteToWideChar(CP_UTF8, 0, Layout->Font, -1, (WCHAR*)Data, 128);
	Data += FontChars * sizeof(WCHAR);

	int ItemCount = 5;

	int DialogWidth = PADDING + COL10W + PADDING + COL11W + PADDING;
	int TotalButtonsWidth = 5 * BUTTON_WIDTH + 4 * PADDING;
	int ButtonRowX = (DialogWidth - TotalButtonsWidth) / 2;
	int ButtonX = ButtonRowX;
	int FooterGap = 20;
	int ButtonY = PADDING + ROW0H + ROW1H + ROW2H + ROW3H + PADDING + FooterGap;

	DLGITEMTEMPLATE* OkData = Config__Align(Data, sizeof(DWORD));
	Data = Config__DoDialogItem(Data, "OK", ID_OK, CONTROL_BUTTON, WS_TABSTOP | BS_DEFPUSHBUTTON, ButtonX, ButtonY, BUTTON_WIDTH, ITEM_HEIGHT);
	ButtonX += BUTTON_WIDTH + PADDING;

	DLGITEMTEMPLATE* CancelData = Config__Align(Data, sizeof(DWORD));
	Data = Config__DoDialogItem(Data, "Cancel", ID_CANCEL, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, ButtonX, ButtonY, BUTTON_WIDTH, ITEM_HEIGHT);
	ButtonX += BUTTON_WIDTH + PADDING;

	DLGITEMTEMPLATE* DefaultsData = Config__Align(Data, sizeof(DWORD));
	Data = Config__DoDialogItem(Data, "Defaults", ID_DEFAULTS, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, ButtonX, ButtonY, BUTTON_WIDTH, ITEM_HEIGHT);
	ButtonX += BUTTON_WIDTH + PADDING;

	// Add new About button
	DLGITEMTEMPLATE* AboutData = Config__Align(Data, sizeof(DWORD));
	Data = Config__DoDialogItem(Data, "About", ID_ABOUT, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, ButtonX, ButtonY, BUTTON_WIDTH, ITEM_HEIGHT);
	ButtonX += BUTTON_WIDTH + PADDING;

	DLGITEMTEMPLATE* DonateData = Config__Align(Data, sizeof(DWORD));
	Data = Config__DoDialogItem(Data, "Donate", ID_DONATE, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, ButtonX, ButtonY, BUTTON_WIDTH, ITEM_HEIGHT);
	ButtonX += BUTTON_WIDTH + PADDING;



	for (const Config__DialogGroup* Group = Layout->Groups; Group->Caption; Group++)
	{
		int X = Group->Rect.Left + PADDING;
		int Y = Group->Rect.Top + PADDING;
		int W = Group->Rect.Width;
		int H = Group->Rect.Height;

		Data = Config__DoDialogItem(Data, Group->Caption, -1, CONTROL_BUTTON, BS_GROUPBOX, X, Y, W, H);
		ItemCount++;

		X += PADDING;
		Y += ITEM_HEIGHT - PADDING;
		W -= 2 * PADDING;

		for (const Config__DialogItem* Item = Group->Items; Item->Text; Item++)
		{
			int HasCheckbox = !!(Item->Item & ITEM_CHECKBOX);
			int HasNumber = !!(Item->Item & ITEM_NUMBER);
			int HasCombobox = !!(Item->Item & ITEM_COMBOBOX);
			int OnlyCheckbox = !(Item->Item & ~ITEM_CHECKBOX);
			int HasHotKey = !!(Item->Item & ITEM_HOTKEY);

			int ItemX = X;
			int ItemW = W;
			int ItemId = Item->Id;

			if (HasCheckbox)
			{
				if (!OnlyCheckbox)
				{
					// reduce width so checbox can fit other control on the right
					ItemW = Item->Width;
				}
				Data = Config__DoDialogItem(Data, Item->Text, ItemId, CONTROL_BUTTON, WS_TABSTOP | BS_AUTOCHECKBOX, ItemX, Y, ItemW, ITEM_HEIGHT);
				ItemCount++;
				ItemId++;
				if (!OnlyCheckbox)
				{
					ItemX += Item->Width + PADDING;
					ItemW = W - (Item->Width + PADDING);
				}
			}

			if ((HasCombobox && !HasCheckbox) || (HasNumber || HasHotKey) && !HasCheckbox)
			{
				// label, only for controls without checkbox, or combobox
				Data = Config__DoDialogItem(Data, Item->Text, -1, CONTROL_STATIC, 0, ItemX, Y, Item->Width, ITEM_HEIGHT);
				ItemCount++;
				ItemX += Item->Width + PADDING;
				ItemW -= Item->Width + PADDING;
			}

			if (HasNumber)
			{
				Data = Config__DoDialogItem(Data, "", ItemId, CONTROL_EDIT, WS_TABSTOP | WS_BORDER | ES_RIGHT | ES_NUMBER, ItemX, Y, ItemW, ITEM_HEIGHT);
				ItemCount++;
			}

			if (HasHotKey)
			{
				Data = Config__DoDialogItem(Data, "", ItemId, CONTROL_BUTTON, WS_TABSTOP, ItemX, Y, ItemW, ITEM_HEIGHT);
				ItemCount++;
			}

			if (HasCombobox)
			{
				Data = Config__DoDialogItem(Data, "", ItemId, CONTROL_COMBOBOX, WS_TABSTOP | CBS_DROPDOWNLIST | CBS_HASSTRINGS, ItemX, Y, ItemW, ITEM_HEIGHT);
				ItemCount++;
			}

			if (Item->Item & ITEM_BUTTON)
			{
				int ButtonW = Item->Width ? Item->Width : ItemW;
				Data = Config__DoDialogItem(Data, Item->Text, ItemId, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, ItemX, Y, ButtonW, ITEM_HEIGHT);
				ItemCount++;
			}

			if (Item->Item & ITEM_FOLDER)
			{
				Data = Config__DoDialogItem(Data, "", ItemId, CONTROL_EDIT, WS_TABSTOP | WS_BORDER, X, Y, W - BUTTON_SMALL_WIDTH - PADDING + 2, ITEM_HEIGHT);
				ItemCount++;
				ItemId++;

				Data = Config__DoDialogItem(Data, "...", ItemId, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, X + W - BUTTON_SMALL_WIDTH + 2, Y + 1, BUTTON_SMALL_WIDTH - 4, ITEM_HEIGHT - 3);
				ItemCount++;
			}

			Y += ITEM_HEIGHT;
		}
	}

	int LinkWidth = 126;
	int LinkX = ButtonRowX + TotalButtonsWidth - LinkWidth;
	int LinkY = ButtonY - ITEM_HEIGHT - PADDING - 2;
	Data = Config__DoDialogItem(Data, "Check For Updates", ID_CHECK_UPDATES_LINK, CONTROL_STATIC, SS_NOTIFY | SS_RIGHT, LinkX, LinkY, LinkWidth, ITEM_HEIGHT);
	ItemCount++;

	*Dialog = (DLGTEMPLATE)
	{
		.style = DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU,
		.cdit = ItemCount,
		.cx = PADDING + COL10W + PADDING + COL11W + PADDING,
		.cy = PADDING + ROW0H + PADDING + ROW1H + PADDING + ROW2H + PADDING + ROW3H + ITEM_HEIGHT + FooterGap,
	};

	Assert(Data <= End);
}

static void Config_ShowDonateDialog(HWND Parent)
{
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
		const WCHAR Title[] = L"Donate to CamStudio";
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
	Ptr = Config__DoDialogItem(Ptr,
		"Continued development needs AI help, so if CamStudio's useful to you, please donate what you can to help towards a Claude Max or ChatGPT Pro plan. Thank You!",
		-1, CONTROL_STATIC, 0, 8, 10, 228, 30);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Select a coin and click Copy to copy only the address.", -1, CONTROL_STATIC, 0, 8, 46, 228, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "", ID_DONATE_LIST, CONTROL_LISTBOX, WS_TABSTOP | WS_BORDER | LBS_NOTIFY | WS_VSCROLL, 8, 68, 228, 88);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Copy", ID_DONATE_COPY, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 120, 160, 56, 14);
	ItemCount++;
	Ptr = Config__DoDialogItem(Ptr, "Close", IDOK, CONTROL_BUTTON, WS_TABSTOP | BS_DEFPUSHBUTTON, 180, 160, 56, 14);
	ItemCount++;

	*Dialog = (DLGTEMPLATE)
	{
		.style = DS_SETFONT | DS_MODALFRAME | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU,
		.cdit = ItemCount,
		.cx = 244,
		.cy = 182,
	};

	Assert(Ptr <= End);
	DialogBoxIndirectParamW(GetModuleHandleW(NULL), (LPCDLGTEMPLATEW)Data, Parent, DonateDialogProc, 0);
}

void Config_Defaults(Config* C)
{
	*C = (Config)
	{
		// capture
		.MouseCursor = TRUE,
		.OnlyClientArea = TRUE,
		.ShowRecordingBorder = TRUE,
		.KeepRoundedWindowCorners = TRUE,
		.HardwareEncoder = TRUE,
		.HardwarePreferIntegrated = FALSE,
		// output
		.OpenFolder = TRUE,
		.FragmentedOutput = TRUE,
		.EnableLimitLength = FALSE,
		.EnableLimitSize = FALSE,
		.EnableDiskGuard = TRUE,
		.LimitLength = 60,
		.LimitSize = 25,
		.MinFreeSpaceMB = 512,
		// diagnostics
		.WriteDiagnostics = FALSE,
		// video
		.GammaCorrectResize = FALSE,
		.ImprovedColorConversion = FALSE,
		.VideoCodec = CONFIG_VIDEO_H264,
		.VideoProfile = CONFIG_VIDEO_HIGH,
		.VideoMaxWidth = 1920,
		.VideoMaxHeight = 1080,
		.VideoMaxFramerate = 60,
		.VideoBitrate = 8000,
		.EnableAdaptiveGovernor = TRUE,
		.MinAdaptiveFps = 24,
		.MinAdaptiveBitrateKbps = 2000,
		.StartDelaySec = 0,
		.ShowStartCountdownOverlay = TRUE,
		.ShowPreflight = FALSE,
		.ShowRecordingHUD = TRUE,
		.LastPreset = CONFIG_PRESET_BALANCED,
		// audio
		.CaptureAudio = TRUE,
		.ApplicationLocalAudio = TRUE,
		.ApplicationLocalAudioFallback = FALSE,
		.AudioCodec = CONFIG_AUDIO_AAC,
		.AudioChannels = 2,
		.AudioSamplerate = 48000,
		.AudioBitrate = 160,
		.CaptureMicrophone = FALSE,
		.MicrophoneDeviceId = L"",
		.MicrophoneVolume = 100,
		// shortcuts
		.ShortcutMonitor = HOT_KEY(VK_SNAPSHOT, MOD_CONTROL),
		.ShortcutWindow = HOT_KEY(VK_SNAPSHOT, MOD_CONTROL | MOD_WIN),
		.ShortcutRegion = HOT_KEY(VK_SNAPSHOT, MOD_CONTROL | MOD_SHIFT),
		.ShortcutPause = HOT_KEY('P', MOD_CONTROL | MOD_SHIFT),
	};

	LPWSTR VideoFolder;
	HR(SHGetKnownFolderPath(&FOLDERID_Videos, KF_FLAG_DEFAULT, NULL, &VideoFolder));
	StrCpyNW(C->OutputFolder, VideoFolder, _countof(C->OutputFolder));
	CoTaskMemFree(VideoFolder);
}

static int Config__ReadIntWithFallback(LPCWSTR FileName, LPCWSTR Key, int DefaultValue)
{
	int Data = GetPrivateProfileIntW(INI_SECTION, Key, DefaultValue, FileName);
	if (Data == DefaultValue)
	{
		Data = GetPrivateProfileIntW(INI_SECTION_LEGACY, Key, DefaultValue, FileName);
	}
	return Data;
}

static BOOL Config__ReadStringWithFallback(LPCWSTR FileName, LPCWSTR Key, LPWSTR Value, DWORD ValueCount)
{
	WCHAR MissingKeyMarker[] = L"__CAMSTUDIO_MISSING_KEY__";
	GetPrivateProfileStringW(INI_SECTION, Key, MissingKeyMarker, Value, ValueCount, FileName);
	if (StrCmpW(Value, MissingKeyMarker) == 0)
	{
		GetPrivateProfileStringW(INI_SECTION_LEGACY, Key, L"", Value, ValueCount, FileName);
	}
	return Value[0] != 0;
}

static void Config__GetBool(LPCWSTR FileName, LPCWSTR Key, BOOL* Value)
{
	int Data = Config__ReadIntWithFallback(FileName, Key, -1);
	if (Data >= 0)
	{
		*Value = Data != 0;
	}
}

static void Config__GetInt(LPCWSTR FileName, LPCWSTR Key, DWORD* Value, const DWORD* AllowedList)
{
	int Data = Config__ReadIntWithFallback(FileName, Key, -1);
	if (Data >= 0)
	{
		if (AllowedList)
		{
			for (const DWORD* Allowed = AllowedList; *Allowed; ++Allowed)
			{
				if (*Allowed == Data)
				{
					*Value = Data;
					break;
				}
			}
		}
		else
		{
			*Value = Data;
		}
	}
}
static void Config__GetStr(LPCWSTR FileName, LPCWSTR Key, DWORD* Value, const LPCWSTR* AllowedList)
{
	WCHAR Text[64];
	Config__ReadStringWithFallback(FileName, Key, Text, _countof(Text));
	if (Text[0])
	{
		for (const LPCWSTR* Allowed = AllowedList; *Allowed; ++Allowed)
		{
			if (StrCmpW(Text, *Allowed) == 0)
			{
				*Value = (DWORD)(Allowed - AllowedList);
				return;
			}
		}
	}
}

static void Config__Clamp(Config* C)
{
	// Values from a hand-edited INI or the number fields must never reach the
	// scaler, the governor or the audio configuration out of range (B15).
	// 0 means "automatic": use the display/compositor rate. Only a real value
	// is clamped; turning 0 into 1 fps would be a trap for a hand-edited INI.
	if (C->VideoMaxFramerate > 240) C->VideoMaxFramerate = 240;
	if (C->VideoMaxWidth > 16384) C->VideoMaxWidth = 16384;
	if (C->VideoMaxHeight > 16384) C->VideoMaxHeight = 16384;
	if (C->AudioChannels < 1) C->AudioChannels = 1;
	if (C->AudioChannels > 2) C->AudioChannels = 2;
	if (C->AudioSamplerate != 44100 && C->AudioSamplerate != 48000) C->AudioSamplerate = 48000;
	if (C->VideoCodec > CONFIG_VIDEO_AV1) C->VideoCodec = CONFIG_VIDEO_H264;
	// A limit of zero cannot limit anything; it used to stop on the first frame.
	if (C->LimitLength == 0) C->EnableLimitLength = FALSE;
	if (C->LimitSize == 0) C->EnableLimitSize = FALSE;
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	{
		// Record the values the rest of the app will actually use, so an
		// out-of-range INI leaves a trace of what was clamped.
		WCHAR FpsText[16];
		if (C->VideoMaxFramerate == 0)
		{
			StrCpyW(FpsText, L"auto");
		}
		else
		{
			StrFormat(FpsText, L"%u", C->VideoMaxFramerate);
		}
		WCHAR Text[160];
		StrFormat(Text, L"config.values fps=%ls size=%ux%u samplerate=%u channels=%u limits=%u/%u",
			FpsText, C->VideoMaxWidth, C->VideoMaxHeight,
			C->AudioSamplerate, C->AudioChannels,
			C->EnableLimitLength ? C->LimitLength : 0,
			C->EnableLimitSize ? C->LimitSize : 0);
		AppendStopTrace(Text);
	}
#endif
}

static void Config__ValidateVideoProfile(Config* C)
{
	const int* Profiles = gValidVideoProfiles[C->VideoCodec];
	DWORD LastProfile;
	for (int i = 0; Profiles[i] != -1; i++)
	{
		LastProfile = Profiles[i];
		if (C->VideoProfile == LastProfile)
		{
			return;
		}
	}
	C->VideoProfile = LastProfile;
}

void Config_Load(Config* C, LPCWSTR FileName)
{
	// capture
	Config__GetBool(FileName, L"MouseCursor", &C->MouseCursor);
	Config__GetBool(FileName, L"OnlyClientArea", &C->OnlyClientArea);
	Config__GetBool(FileName, L"ShowRecordingBorder", &C->ShowRecordingBorder);
	Config__GetBool(FileName, L"KeepRoundedWindowCorners", &C->KeepRoundedWindowCorners);
	Config__GetBool(FileName, L"HardwareEncoder", &C->HardwareEncoder);
	Config__GetBool(FileName, L"HardwarePreferIntegrated", &C->HardwarePreferIntegrated);
	// output
	WCHAR OutputFolder[MAX_PATH];
	Config__ReadStringWithFallback(FileName, L"OutputFolder", OutputFolder, _countof(OutputFolder));
	if (OutputFolder[0]) StrCpyW(C->OutputFolder, OutputFolder);
	Config__GetBool(FileName, L"OpenFolder", &C->OpenFolder);
	Config__GetBool(FileName, L"FragmentedOutput", &C->FragmentedOutput);
	{
		// 3.2.4 made crash-safe fragmented output the default. INIs written
		// before this marker existed have no record of a deliberate choice, so
		// migrate them once; after the first settings save the marker exists
		// and the user's choice is respected.
		BOOL FragmentedSet = FALSE;
		Config__GetBool(FileName, L"FragmentedOutputSet", &FragmentedSet);
		if (!FragmentedSet)
		{
			C->FragmentedOutput = TRUE;
		}
	}
	Config__GetBool(FileName, L"EnableLimitLength", &C->EnableLimitLength);
	Config__GetBool(FileName, L"EnableLimitSize", &C->EnableLimitSize);
	Config__GetBool(FileName, L"EnableDiskGuard", &C->EnableDiskGuard);
	Config__GetInt(FileName, L"LimitLength", &C->LimitLength, NULL);
	Config__GetInt(FileName, L"LimitSize", &C->LimitSize, NULL);
	Config__GetInt(FileName, L"MinFreeSpaceMB", &C->MinFreeSpaceMB, NULL);
	// diagnostics
	Config__GetBool(FileName, L"WriteDiagnostics", &C->WriteDiagnostics);
	// video
	Config__GetBool(FileName, L"GammaCorrectResize", &C->GammaCorrectResize);
	Config__GetBool(FileName, L"ImprovedColorConversion", &C->ImprovedColorConversion);
	Config__GetStr(FileName, L"VideoCodec", &C->VideoCodec, gVideoCodecs);
	Config__GetStr(FileName, L"VideoProfile", &C->VideoProfile, gVideoProfiles);
	Config__GetInt(FileName, L"VideoMaxWidth", &C->VideoMaxWidth, NULL);
	Config__GetInt(FileName, L"VideoMaxHeight", &C->VideoMaxHeight, NULL);
	Config__GetInt(FileName, L"VideoMaxFramerate", &C->VideoMaxFramerate, NULL);
	Config__GetInt(FileName, L"VideoBitrate", &C->VideoBitrate, NULL);
	Config__GetBool(FileName, L"EnableAdaptiveGovernor", &C->EnableAdaptiveGovernor);
	Config__GetInt(FileName, L"MinAdaptiveFps", &C->MinAdaptiveFps, NULL);
	Config__GetInt(FileName, L"MinAdaptiveBitrateKbps", &C->MinAdaptiveBitrateKbps, NULL);
	Config__GetInt(FileName, L"StartDelaySec", &C->StartDelaySec, NULL);
	Config__GetBool(FileName, L"ShowStartCountdownOverlay", &C->ShowStartCountdownOverlay);
	Config__GetBool(FileName, L"ShowPreflight", &C->ShowPreflight);
	Config__GetBool(FileName, L"ShowRecordingHUD", &C->ShowRecordingHUD);
	Config__GetInt(FileName, L"LastPreset", &C->LastPreset, (DWORD[]){ CONFIG_PRESET_PERFORMANCE, CONFIG_PRESET_BALANCED, CONFIG_PRESET_QUALITY, 0 });
	// audio
	Config__GetBool(FileName, L"CaptureAudio", &C->CaptureAudio);
	Config__GetBool(FileName, L"ApplicationLocalAudio", &C->ApplicationLocalAudio);
	Config__GetBool(FileName, L"ApplicationLocalAudioFallback", &C->ApplicationLocalAudioFallback);
	Config__GetStr(FileName, L"AudioCodec", &C->AudioCodec, gAudioCodecs);
	Config__GetInt(FileName, L"AudioChannels", &C->AudioChannels, (DWORD[]) { 1, 2, 0 });
	Config__GetInt(FileName, L"AudioSamplerate", &C->AudioSamplerate, gAudioSamplerates);
	Config__GetInt(FileName, L"AudioBitrate", &C->AudioBitrate, gAudioBitrates);
	// AudioMixMode is no longer read: a dual-track request from an older INI
	// is ignored and the recording is single-track (B13).
	Config__GetBool(FileName, L"CaptureMicrophone", &C->CaptureMicrophone);
	WCHAR MicDeviceId[256];
	Config__ReadStringWithFallback(FileName, L"MicrophoneDeviceId", MicDeviceId, _countof(MicDeviceId));
	if (MicDeviceId[0]) StrCpyW(C->MicrophoneDeviceId, MicDeviceId);
	Config__GetInt(FileName, L"MicrophoneVolume", &C->MicrophoneVolume, NULL);
	C->MicrophoneVolume = min(200, C->MicrophoneVolume);
	// shortcuts
	Config__GetInt(FileName, L"ShortcutMonitor", &C->ShortcutMonitor, NULL);
	Config__GetInt(FileName, L"ShortcutWindow", &C->ShortcutWindow, NULL);
	Config__GetInt(FileName, L"ShortcutRect", &C->ShortcutRegion, NULL);
	Config__GetInt(FileName, L"ShortcutPause", &C->ShortcutPause, NULL);

	if (C->MinAdaptiveFps == 0)
	{
		C->MinAdaptiveFps = 1;
	}
	if (C->MinAdaptiveBitrateKbps == 0)
	{
		C->MinAdaptiveBitrateKbps = 1;
	}
	C->StartDelaySec = min(5, C->StartDelaySec);
	C->LastPreset = min(C->LastPreset, CONFIG_PRESET_QUALITY);

	Config__Clamp(C);
	Config__ValidateVideoProfile(C);
}

static void Config__WriteInt(LPCWSTR FileName, LPCWSTR Key, DWORD Value)
{
	WCHAR Text[64];
	StrFormat(Text, L"%u", Value);
	WritePrivateProfileStringW(INI_SECTION, Key, Text, FileName);
}

void Config_Save(Config* C, LPCWSTR FileName)
{
	// capture
	WritePrivateProfileStringW(INI_SECTION, L"MouseCursor", C->MouseCursor ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"OnlyClientArea", C->OnlyClientArea ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ShowRecordingBorder", C->ShowRecordingBorder ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"KeepRoundedWindowCorners", C->KeepRoundedWindowCorners ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"HardwareEncoder", C->HardwareEncoder ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"HardwarePreferIntegrated", C->HardwarePreferIntegrated ? L"1" : L"0", FileName);
	// output
	WritePrivateProfileStringW(INI_SECTION, L"OutputFolder", C->OutputFolder, FileName);
	WritePrivateProfileStringW(INI_SECTION, L"OpenFolder", C->OpenFolder ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"FragmentedOutput", C->FragmentedOutput ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"FragmentedOutputSet", L"1", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"EnableLimitLength", C->EnableLimitLength ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"EnableLimitSize", C->EnableLimitSize ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"EnableDiskGuard", C->EnableDiskGuard ? L"1" : L"0", FileName);
	Config__WriteInt(FileName, L"LimitLength", C->LimitLength);
	Config__WriteInt(FileName, L"LimitSize", C->LimitSize);
	Config__WriteInt(FileName, L"MinFreeSpaceMB", C->MinFreeSpaceMB);
	// diagnostics
	WritePrivateProfileStringW(INI_SECTION, L"WriteDiagnostics", C->WriteDiagnostics ? L"1" : L"0", FileName);
	// video
	WritePrivateProfileStringW(INI_SECTION, L"GammaCorrectResize", C->GammaCorrectResize ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ImprovedColorConversion", C->ImprovedColorConversion ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"VideoCodec", gVideoCodecs[C->VideoCodec], FileName);
	WritePrivateProfileStringW(INI_SECTION, L"VideoProfile", gVideoProfiles[C->VideoProfile], FileName);
	Config__WriteInt(FileName, L"VideoMaxWidth", C->VideoMaxWidth);
	Config__WriteInt(FileName, L"VideoMaxHeight", C->VideoMaxHeight);
	Config__WriteInt(FileName, L"VideoMaxFramerate", C->VideoMaxFramerate);
	Config__WriteInt(FileName, L"VideoBitrate", C->VideoBitrate);
	WritePrivateProfileStringW(INI_SECTION, L"EnableAdaptiveGovernor", C->EnableAdaptiveGovernor ? L"1" : L"0", FileName);
	Config__WriteInt(FileName, L"MinAdaptiveFps", C->MinAdaptiveFps);
	Config__WriteInt(FileName, L"MinAdaptiveBitrateKbps", C->MinAdaptiveBitrateKbps);
	Config__WriteInt(FileName, L"StartDelaySec", C->StartDelaySec);
	WritePrivateProfileStringW(INI_SECTION, L"ShowStartCountdownOverlay", C->ShowStartCountdownOverlay ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ShowPreflight", C->ShowPreflight ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ShowRecordingHUD", C->ShowRecordingHUD ? L"1" : L"0", FileName);
	Config__WriteInt(FileName, L"LastPreset", C->LastPreset);
	// audio
	WritePrivateProfileStringW(INI_SECTION, L"CaptureAudio", C->CaptureAudio ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ApplicationLocalAudio", C->ApplicationLocalAudio ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"ApplicationLocalAudioFallback", C->ApplicationLocalAudioFallback ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"AudioCodec", gAudioCodecs[C->AudioCodec], FileName);
	Config__WriteInt(FileName, L"AudioChannels", C->AudioChannels);
	Config__WriteInt(FileName, L"AudioSamplerate", C->AudioSamplerate);
	Config__WriteInt(FileName, L"AudioBitrate", C->AudioBitrate);
	// Remove the obsolete dual-track key from an existing INI on the next save.
	WritePrivateProfileStringW(INI_SECTION, L"AudioMixMode", NULL, FileName);
	WritePrivateProfileStringW(INI_SECTION, L"CaptureMicrophone", C->CaptureMicrophone ? L"1" : L"0", FileName);
	WritePrivateProfileStringW(INI_SECTION, L"MicrophoneDeviceId", C->MicrophoneDeviceId, FileName);
	Config__WriteInt(FileName, L"MicrophoneVolume", C->MicrophoneVolume);
	// shortcuts
	Config__WriteInt(FileName, L"ShortcutMonitor", C->ShortcutMonitor);
	Config__WriteInt(FileName, L"ShortcutWindow", C->ShortcutWindow);
	Config__WriteInt(FileName, L"ShortcutRect", C->ShortcutRegion);
	Config__WriteInt(FileName, L"ShortcutPause", C->ShortcutPause);
}

BOOL Config_ShowDialog(Config* C)
{
	if (gDialogWindow)
	{
		SetForegroundWindow(gDialogWindow);
		return FALSE;
	}

	Config__DialogLayout Dialog = (Config__DialogLayout)
	{
		.Title = CAMSTUDIO_CONFIG_TITLE,
		.Font = "Segoe UI",
		.FontSize = 9,
		.Groups = (Config__DialogGroup[])
		{
			{
				.Caption = "Capture",
				.Rect = { 0, 0, COL00W, ROW0H },
				.Items = (Config__DialogItem[])
				{
					{ "&Mouse Cursor",                ID_MOUSE_CURSOR,          ITEM_CHECKBOX                     },
					{ "Only &Client Area",            ID_ONLY_CLIENT_AREA,      ITEM_CHECKBOX                     },
					{ "Show Recording &Border",       ID_SHOW_RECORDING_BORDER, ITEM_CHECKBOX                     },
					{ "Keep &Rounded Window Corners", ID_ROUNDED_CORNERS,       ITEM_CHECKBOX                     },
					{ "GPU &Encoder",                 ID_GPU_ENCODER,           ITEM_CHECKBOX | ITEM_COMBOBOX, 50 },
					{ "Start Delay (sec)",            ID_START_DELAY_SEC,       ITEM_NUMBER, 76                  },
					{ "Show Countdo&wn Overlay",      ID_START_DELAY_OVERLAY,   ITEM_CHECKBOX                     },
					{ NULL },
				},
			},
			{
				.Caption = "&Output",
				.Rect = { COL00W + PADDING, 0, COL01W, ROW0H },
				.Items = (Config__DialogItem[])
				{
					{ "",                            ID_OUTPUT_FOLDER,  ITEM_FOLDER                     },
					{ "O&pen When Finished",         ID_OPEN_FOLDER,    ITEM_CHECKBOX                   },
					{ "Fragmented MP&4 (H264 only)", ID_FRAGMENTED_MP4, ITEM_CHECKBOX                   },
					{ "Show Pre-&flight Before Recording", ID_SHOW_PREFLIGHT, ITEM_CHECKBOX            },
					{ "Show Recording &HUD",         ID_SHOW_RECORDING_HUD, ITEM_CHECKBOX              },
					{ "Limit &Length (seconds)",     ID_LIMIT_LENGTH,   ITEM_CHECKBOX | ITEM_NUMBER, 80 },
					{ "Limit &Size (MB)",            ID_LIMIT_SIZE,     ITEM_CHECKBOX | ITEM_NUMBER, 80 },
					{ NULL },
				},
			},
			{
				.Caption = "&Video",
				.Rect = { 0, ROW0H, COL10W, ROW1H },
				.Items = (Config__DialogItem[])
				{
					{ "Preset",                     ID_VIDEO_PRESET,           ITEM_COMBOBOX, 64 },
					{ "&Gamma Correct Resize",      ID_VIDEO_GAMMA_RESIZE ,    ITEM_CHECKBOX     },
					{ "&Improved Color Conversion", ID_VIDEO_IMPROVED_CONVERT, ITEM_CHECKBOX     },
					{ "Codec",                      ID_VIDEO_CODEC,            ITEM_COMBOBOX, 64 },
					{ "Profile",                    ID_VIDEO_PROFILE,          ITEM_COMBOBOX, 64 },
					{ "Max &Width",                 ID_VIDEO_MAX_WIDTH,        ITEM_NUMBER,   64 },
					{ "Max &Height",                ID_VIDEO_MAX_HEIGHT,       ITEM_NUMBER,   64 },
					{ "Max &Framerate",             ID_VIDEO_MAX_FRAMERATE,    ITEM_NUMBER,   64 },
					{ "Bitrate (kbit/s)",           ID_VIDEO_BITRATE,          ITEM_NUMBER,   64 },
					{ NULL },
				},
			},
			{
				.Caption = "&Audio",
				.Rect = { COL10W + PADDING, ROW0H, COL11W, ROW1H },
				.Items = (Config__DialogItem[])
				{
					{ "Capture Au&dio",           ID_AUDIO_CAPTURE,           ITEM_CHECKBOX     },
					{ "&Local Audio (no calls)",  ID_AUDIO_APPLICATION_LOCAL, ITEM_CHECKBOX     },
					{ "System audio fallback",   ID_AUDIO_APPLICATION_LOCAL_FALLBACK, ITEM_CHECKBOX },
					{ "Codec",                    ID_AUDIO_CODEC,             ITEM_COMBOBOX, 60 },
					{ "Channels",                 ID_AUDIO_CHANNELS,          ITEM_COMBOBOX, 60 },
					{ "Samplerate",               ID_AUDIO_SAMPLERATE,        ITEM_COMBOBOX, 60 },
					{ "Bitrate (kbit/s)",         ID_AUDIO_BITRATE,           ITEM_COMBOBOX, 60 },
					{ "Capture &Microphone",      ID_AUDIO_CAPTURE_MICROPHONE, ITEM_CHECKBOX    },
					{ "Mic Device",               ID_AUDIO_MICROPHONE_DEVICE, ITEM_COMBOBOX, 60 },
					{ "Mic Volume (%)",           ID_AUDIO_MICROPHONE_VOLUME, ITEM_NUMBER,   60 },
					{ NULL },
				},
			},
			{
				.Caption = "Shor&tcuts",
				.Rect = { 0, ROW0H + ROW1H, COL00W + PADDING + COL01W, ROW2H },
				.Items = (Config__DialogItem[])
				{
					{ "Capture Monitor", ID_SHORTCUT_MONITOR, ITEM_HOTKEY, 64 },
					{ "Capture Window",  ID_SHORTCUT_WINDOW,  ITEM_HOTKEY, 64 },
					{ "Capture Region",  ID_SHORTCUT_REGION,  ITEM_HOTKEY, 64 },
					{ "Pause / Resume",  ID_SHORTCUT_PAUSE,   ITEM_HOTKEY, 64 },
					{ NULL },
				},
			},
			{
				.Caption = "&Diagnostics",
				.Rect = { 0, ROW0H + ROW1H + ROW2H, COL00W + PADDING + COL01W, ROW3H },
				.Items = (Config__DialogItem[])
				{
					{ "Write &diagnostic logs (troubleshooting)", ID_WRITE_DIAGNOSTICS, ITEM_CHECKBOX },
					{ "Delete diagnostic logs", ID_DELETE_DIAGNOSTICS, ITEM_BUTTON, 110 },
					{ NULL },
				},
			},
			{ NULL },
		},
	};

	BYTE __declspec(align(4)) Data[6144];
	Config__DoDialogLayout(&Dialog, Data, sizeof(Data));

	return (BOOL)DialogBoxIndirectParamW(GetModuleHandleW(NULL), (LPCDLGTEMPLATEW)Data, NULL, Config__DialogProc, (LPARAM)C);
}




