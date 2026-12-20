#pragma once

// CamStudio Cloud upload support (M3 reliable desktop).
// Persistent job state + resume, close/exit prompts, tray upload/tooltip
// states, account/quota display and sign-out. This file is included once from
// camstudio.c after all shared helpers are defined. It uses WinHTTP, Windows
// Credential Manager and Winsock loopback only; no third-party libraries and
// no INI settings. No tokens are written to the local state files.

#include <wincred.h>
#include <winsock2.h>
#include <ws2tcpip.h>
#include <bcrypt.h>

#pragma comment(lib, "ws2_32")

#ifndef CAMSTUDIO_CLOUD_ORIGIN
#define CAMSTUDIO_CLOUD_ORIGIN L"https://camstudio-cloud-staging.holy-tree-3583.workers.dev"
#endif

#define CLOUD_PART_SIZE        (16u * 1024u * 1024u)
#define CLOUD_MAX_FILE_BYTES   (2ULL * 1024ULL * 1024ULL * 1024ULL)
#define CLOUD_MAX_DURATION_MS  3600000ULL
#define CLOUD_HTTP_MAX_BODY    (2u * 1024u * 1024u)
#define CLOUD_CRED_TARGET      L"CamStudioCloud/refresh"

#define CLOUD_UPLOAD_IDLE       0
#define CLOUD_UPLOAD_UPLOADING  1
#define CLOUD_UPLOAD_PROCESSING 2
#define CLOUD_UPLOAD_READY      3
#define CLOUD_UPLOAD_FAILED     4
#define CLOUD_UPLOAD_CANCELLED  5
#define CLOUD_UPLOAD_PAUSED     6
#define CLOUD_UPLOAD_FAILED_PROCESSING 7

// Resume/retry state file name and history cap.
#define CLOUD_HISTORY_MAX 20
#define CLOUD_MAX_PARTS   512

// Cloud dialog control ids (runtime dialog template, separate from summary/settings ids).
#define ID_CLOUD_STATUS         2400
#define ID_CLOUD_PROGRESS       2401
#define ID_CLOUD_SIGNIN         2402
#define ID_CLOUD_CODE           2403
#define ID_CLOUD_USECODE        2404
#define ID_CLOUD_TITLE          2405
#define ID_CLOUD_DESC           2406
#define ID_CLOUD_UNLISTED       2407
#define ID_CLOUD_PUBLIC         2408
#define ID_CLOUD_CONFIRM_PUBLIC 2409
#define ID_CLOUD_ALLOW_DOWNLOAD 2410
#define ID_CLOUD_UPLOAD         2411
#define ID_CLOUD_CANCEL         2412
#define ID_CLOUD_COPY_LINK      2413
#define ID_CLOUD_COPY_EMBED     2414
#define ID_CLOUD_OPEN           2415
#define ID_CLOUD_DELETE         2416
#define ID_CLOUD_SIGNOUT        2417
#define ID_CLOUD_RESUME         2425
#define ID_CLOUD_DISCARD        2426
#define ID_CLOUD_SIGNIN_HELP    2420
#define ID_CLOUD_CODE_LABEL     2421
#define ID_CLOUD_TITLE_LABEL    2422
#define ID_CLOUD_DESC_LABEL     2423
#define ID_CLOUD_CONSENT        2424
#define ID_CLOUD_TIMER          1

typedef struct
{
	DWORD status;
	char* body;
} CloudHttpResponse;

static CRITICAL_SECTION gCloudLock;
static BOOL gCloudLockReady;
static BOOL gCloudWsaReady;
// Serialises token refresh so two workers never present the same rotating
// refresh token at once (the server treats reuse as token theft and revokes).
static CRITICAL_SECTION gCloudAuthLock;
static BOOL gCloudAuthLockReady;

// Account state. The refresh token is persisted only in Windows Credential
// Manager; the access token and expiry stay in memory.
static BOOL gCloudHasSession;
static WCHAR gCloudAccountEmail[256];
static WCHAR gCloudRefreshToken[512];
static WCHAR gCloudAccessToken[512];
static ULONGLONG gCloudAccessExpiryTick;

// Sign-in worker state.
static volatile LONG gCloudSignInActive;
static volatile LONG gCloudSignInCancel;
static HANDLE gCloudSignInThread;
static WCHAR gCloudSignInStatus[256];
static WCHAR gCloudSignInError[256];
static WCHAR gCloudPendingManualCode[40];
static BOOL gCloudHasPendingManualCode;

// Upload worker and current job state.
static volatile LONG gCloudWorkerRunning;
static volatile LONG gCloudCancelRequested;
static volatile LONG gCloudPauseRequested;
static HANDLE gCloudWorkerThread;
static int gCloudUploadState;
static WCHAR gCloudVideoId[64];
static WCHAR gCloudJobId[64];
static WCHAR gCloudJobTitle[160];
static WCHAR gCloudJobDescription[2048];
static WCHAR gCloudJobPath[MAX_PATH];
static BOOL gCloudJobPublic;
static BOOL gCloudJobAllowDownload;
static UINT64 gCloudJobSizeBytes;
static UINT64 gCloudJobDurationMs;
static UINT64 gCloudJobLastWriteTime;
static UINT64 gCloudJobCreatedAt;
static DWORD gCloudJobWidth;
static DWORD gCloudJobHeight;
// Persisted logical phase: uploading, processing, failed, failed_processing.
static WCHAR gCloudJobPhase[24];
// When another device/earlier session holds the single active upload slot,
// this holds that upload's video id so the user can cancel it.
static WCHAR gCloudConflictVideoId[64];
static int gCloudTotalParts;
static int gCloudPartsDone;
static WCHAR gCloudUploadStatus[256];
static WCHAR gCloudUploadError[512];
static WCHAR gCloudShareUrl[512];
static WCHAR gCloudEmbedUrl[512];
static WCHAR gCloudEmbedCode[1024];

// Account quota line fetched from /api/desktop/me (no secrets).
static WCHAR gCloudQuotaLine[192];
static volatile LONG gCloudMeActive;
static HANDLE gCloudMeThread;
static ULONGLONG gCloudMeAttemptTick;
static volatile LONG gCloudMeDirty;
static volatile LONG gCloudSignOutActive;
static HANDLE gCloudSignOutThread;
static HANDLE gCloudCancelThread;

// Local cloud directory: %LOCALAPPDATA%\CamStudio\cloud\state.json and
// history.json. No tokens or email addresses are written to these files.
static WCHAR gCloudStateDir[MAX_PATH];
static WCHAR gCloudStatePath[MAX_PATH];
static WCHAR gCloudHistoryPath[MAX_PATH];
static BOOL gCloudStateDirReady;
static HWND gCloudDialog;

typedef struct
{
	WCHAR videoId[64];
	WCHAR title[160];
	WCHAR path[MAX_PATH];
	WCHAR shareUrl[512];
	WCHAR embedUrl[512];
	WCHAR embedCode[1024];
	UINT64 sizeBytes;
	UINT64 lastWriteTime;
	UINT64 durationMs;
	UINT64 finishedAt;
	DWORD width;
	DWORD height;
} CloudHistoryEntry;

static CloudHistoryEntry gCloudHistory[CLOUD_HISTORY_MAX];
static int gCloudHistoryCount;

// A normally saved recording that can be offered for upload (current session
// or an earlier upload from history.json if the file still exists).
typedef struct
{
	BOOL valid;
	WCHAR path[MAX_PATH];
	UINT64 sizeBytes;
	UINT64 lastWriteTime;
	UINT64 durationMs;
	DWORD width;
	DWORD height;
} CloudRecordingRef;

static CloudRecordingRef gCloudLatest;
static CloudRecordingRef gCloudDialogTarget;

typedef struct
{
	BOOL valid;
	WCHAR title[160];
	WCHAR description[2048];
	BOOL isPublic;
	BOOL allowDownload;
} CloudFormPrefill;

static CloudFormPrefill gCloudPrefill;

static BOOL Cloud__CancelRemoteUpload(LPCWSTR VideoId);

static void Cloud__SetWide(WCHAR* Dest, size_t Cap, LPCWSTR Src)
{
	if (Cap == 0) return;
	if (Src == NULL) { Dest[0] = 0; return; }
	StrCpyNW(Dest, Src, (int)Cap);
}

static BOOL Cloud__Sha256(const void* Data, DWORD Length, BYTE Out[32])
{
	BCRYPT_ALG_HANDLE Algorithm = NULL;
	BCRYPT_HASH_HANDLE Hash = NULL;
	BOOL Ok = FALSE;
	if (BCryptOpenAlgorithmProvider(&Algorithm, BCRYPT_SHA256_ALGORITHM, NULL, 0) < 0) return FALSE;
	if (BCryptCreateHash(Algorithm, &Hash, NULL, 0, NULL, 0, 0) < 0) goto done;
	if (BCryptHashData(Hash, (PUCHAR)Data, Length, 0) < 0) goto done;
	if (BCryptFinishHash(Hash, Out, 32, 0) < 0) goto done;
	Ok = TRUE;
done:
	if (Hash) BCryptDestroyHash(Hash);
	if (Algorithm) BCryptCloseAlgorithmProvider(Algorithm, 0);
	return Ok;
}

static BOOL Cloud__RandomBytes(BYTE* Buffer, DWORD Length)
{
	return BCryptGenRandom(NULL, Buffer, Length, BCRYPT_USE_SYSTEM_PREFERRED_RNG) >= 0;
}

static void Cloud__Base64Url(const BYTE* Data, DWORD Length, WCHAR* Out, size_t Cap)
{
	static const WCHAR Table[] = L"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789-_";
	size_t O = 0;
	for (DWORD I = 0; I + 0 < Length && O + 5 < Cap; I += 3)
	{
		DWORD Remaining = Length - I;
		DWORD V = ((DWORD)Data[I]) << 16;
		if (Remaining > 1) V |= ((DWORD)Data[I + 1]) << 8;
		if (Remaining > 2) V |= (DWORD)Data[I + 2];
		Out[O++] = Table[(V >> 18) & 0x3F];
		Out[O++] = Table[(V >> 12) & 0x3F];
		if (Remaining > 1) Out[O++] = Table[(V >> 6) & 0x3F];
		if (Remaining > 2) Out[O++] = Table[V & 0x3F];
	}
	if (Cap > 0) Out[O < Cap ? O : Cap - 1] = 0;
}

static void Cloud__Utf8ToWide(const char* Utf8, int Utf8Len, WCHAR* Out, size_t Cap)
{
	if (Cap == 0) return;
	Out[0] = 0;
	if (Utf8 == NULL) return;
	int Written = MultiByteToWideChar(CP_UTF8, 0, Utf8, Utf8Len, Out, (int)Cap - 1);
	if (Written < 0) Written = 0;
	Out[Written] = 0;
}

static BOOL Cloud__WideToUtf8Alloc(LPCWSTR Wide, char** OutUtf8, DWORD* OutLen)
{
	*OutUtf8 = NULL;
	*OutLen = 0;
	if (Wide == NULL) return FALSE;
	int Bytes = WideCharToMultiByte(CP_UTF8, 0, Wide, -1, NULL, 0, NULL, NULL);
	if (Bytes <= 0) return FALSE;
	char* Buffer = (char*)HeapAlloc(GetProcessHeap(), 0, (SIZE_T)Bytes);
	if (Buffer == NULL) return FALSE;
	WideCharToMultiByte(CP_UTF8, 0, Wide, -1, Buffer, Bytes, NULL, NULL);
	*OutUtf8 = Buffer;
	*OutLen = (DWORD)(Bytes - 1);
	return TRUE;
}

static void Cloud__UrlEncode(LPCWSTR Input, WCHAR* Out, size_t Cap)
{
	static const WCHAR Hex[] = L"0123456789ABCDEF";
	char Utf8[1024];
	int N = WideCharToMultiByte(CP_UTF8, 0, Input, -1, Utf8, sizeof(Utf8), NULL, NULL);
	if (N < 0) N = 0;
	size_t O = 0;
	for (int I = 0; I < N - 1 && O + 4 < Cap; I++)
	{
		unsigned char C = (unsigned char)Utf8[I];
		if ((C >= 'A' && C <= 'Z') || (C >= 'a' && C <= 'z') || (C >= '0' && C <= '9') || C == '-' || C == '_' || C == '.' || C == '~')
		{
			Out[O++] = (WCHAR)C;
		}
		else
		{
			Out[O++] = L'%';
			Out[O++] = Hex[(C >> 4) & 0xF];
			Out[O++] = Hex[C & 0xF];
		}
	}
	Out[O < Cap ? O : Cap - 1] = 0;
}

static void Cloud__HttpFree(CloudHttpResponse* Response)
{
	if (Response->body) HeapFree(GetProcessHeap(), 0, Response->body);
	Response->body = NULL;
	Response->status = 0;
}

static BOOL Cloud__HttpRequestEx(LPCWSTR Method, LPCWSTR Path, LPCWSTR Bearer, LPCWSTR ContentType,
	const void* Body, DWORD BodyLen, BOOL ShortTimeouts, CloudHttpResponse* Out)
{
	Out->status = 0;
	Out->body = NULL;

	HINTERNET Session = NULL, Connection = NULL, Request = NULL;
	BOOL Ok = FALSE;
	char* BodyBuffer = NULL;

	WCHAR Host[256] = { 0 };
	WCHAR BasePath[512] = { 0 };
	WCHAR Extra[256] = { 0 };
	URL_COMPONENTSW Components = { 0 };
	Components.dwStructSize = sizeof(Components);
	Components.lpszHostName = Host;
	Components.dwHostNameLength = _countof(Host);
	Components.lpszUrlPath = BasePath;
	Components.dwUrlPathLength = _countof(BasePath);
	Components.lpszExtraInfo = Extra;
	Components.dwExtraInfoLength = _countof(Extra);

	if (!WinHttpCrackUrl(CAMSTUDIO_CLOUD_ORIGIN, 0, 0, &Components))
	{
		return FALSE;
	}
	// Production must be HTTPS. Plain HTTP is allowed only to loopback so the
	// same build logic can be exercised against a local development Worker.
	BOOL Secure = Components.nScheme == INTERNET_SCHEME_HTTPS;
	BOOL LoopbackHttp = Components.nScheme == INTERNET_SCHEME_HTTP && StrCmpW(Host, L"127.0.0.1") == 0;
	if (!Secure && !LoopbackHttp) return FALSE;

	WCHAR Resource[1536] = { 0 };
	if (BasePath[0] != 0 && StrCmpW(BasePath, L"/") != 0)
	{
		_snwprintf_s(Resource, _countof(Resource), _TRUNCATE, L"%ls%ls", BasePath, Path);
	}
	else
	{
		StrCpyNW(Resource, Path, _countof(Resource));
	}

	Session = WinHttpOpen(L"CamStudio/" CAMSTUDIO_VERSION_W L" (cloud)",
		WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
	if (!Session) goto done;
	if (ShortTimeouts)
	{
		// Used only for best-effort cleanup while the user is exiting.
		WinHttpSetTimeouts(Session, 3000, 3000, 6000, 8000);
	}
	else
	{
		WinHttpSetTimeouts(Session, 30000, 30000, 60000, 120000);
	}
	Connection = WinHttpConnect(Session, Host, Components.nPort, 0);
	if (!Connection) goto done;
	Request = WinHttpOpenRequest(Connection, Method, Resource, NULL, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, Secure ? WINHTTP_FLAG_SECURE : 0);
	if (!Request) goto done;

	WCHAR Headers[2048] = { 0 };
	_snwprintf_s(Headers, _countof(Headers), _TRUNCATE, L"Accept: application/json\r\n");
	if (Bearer != NULL && Bearer[0] != 0)
	{
		size_t Used = wcslen(Headers);
		_snwprintf_s(Headers + Used, _countof(Headers) - Used, _TRUNCATE, L"Authorization: Bearer %ls\r\n", Bearer);
	}
	if (ContentType != NULL && ContentType[0] != 0)
	{
		size_t Used = wcslen(Headers);
		_snwprintf_s(Headers + Used, _countof(Headers) - Used, _TRUNCATE, L"Content-Type: %ls\r\n", ContentType);
	}

	BOOL Sent;
	if (Body != NULL && BodyLen > 0)
	{
		Sent = WinHttpSendRequest(Request, Headers, (DWORD)-1L, (LPVOID)Body, BodyLen, BodyLen, 0);
	}
	else
	{
		Sent = WinHttpSendRequest(Request, Headers, (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
	}
	if (!Sent || !WinHttpReceiveResponse(Request, NULL)) goto done;

	DWORD Status = 0;
	DWORD StatusSize = sizeof(Status);
	if (!WinHttpQueryHeaders(Request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
		WINHTTP_HEADER_NAME_BY_INDEX, &Status, &StatusSize, WINHTTP_NO_HEADER_INDEX))
	{
		goto done;
	}

	size_t Capacity = 8192;
	size_t Length = 0;
	BodyBuffer = (char*)HeapAlloc(GetProcessHeap(), 0, Capacity + 1);
	if (!BodyBuffer) goto done;
	for (;;)
	{
		DWORD Available = 0;
		if (!WinHttpQueryDataAvailable(Request, &Available)) goto done;
		if (Available == 0) break;
		if (Available > CLOUD_HTTP_MAX_BODY || Length + Available > CLOUD_HTTP_MAX_BODY) goto done;
		if (Length + Available + 1 > Capacity)
		{
			size_t NewCapacity = Capacity;
			while (NewCapacity < Length + Available + 1) NewCapacity *= 2;
			char* Larger = (char*)HeapReAlloc(GetProcessHeap(), 0, BodyBuffer, NewCapacity + 1);
			if (!Larger) goto done;
			BodyBuffer = Larger;
			Capacity = NewCapacity;
		}
		DWORD Read = 0;
		if (!WinHttpReadData(Request, BodyBuffer + Length, Available, &Read)) goto done;
		Length += Read;
	}
	BodyBuffer[Length] = 0;
	Out->status = Status;
	Out->body = BodyBuffer;
	BodyBuffer = NULL;
	Ok = TRUE;

done:
	if (BodyBuffer) HeapFree(GetProcessHeap(), 0, BodyBuffer);
	if (Request) WinHttpCloseHandle(Request);
	if (Connection) WinHttpCloseHandle(Connection);
	if (Session) WinHttpCloseHandle(Session);
	return Ok;
}

static BOOL Cloud__HttpRequest(LPCWSTR Method, LPCWSTR Path, LPCWSTR Bearer, LPCWSTR ContentType,
	const void* Body, DWORD BodyLen, CloudHttpResponse* Out)
{
	return Cloud__HttpRequestEx(Method, Path, Bearer, ContentType, Body, BodyLen, FALSE, Out);
}

// Minimal reader for the fixed JSON shapes this client sends and receives.
// It only handles string and integer values for known keys; nothing else is needed.
static const char* Cloud__JsonValue(const char* Json, const char* QuotedKey)
{
	if (Json == NULL) return NULL;
	const char* P = strstr(Json, QuotedKey);
	if (!P) return NULL;
	P += strlen(QuotedKey);
	while (*P == ' ' || *P == '\r' || *P == '\n' || *P == '\t') P++;
	if (*P != ':') return NULL;
	P++;
	while (*P == ' ' || *P == '\r' || *P == '\n' || *P == '\t') P++;
	return P;
}

static BOOL Cloud__JsonGetString(const char* Json, const char* QuotedKey, WCHAR* Out, size_t Cap)
{
	if (Cap == 0) return FALSE;
	Out[0] = 0;
	const char* P = Cloud__JsonValue(Json, QuotedKey);
	if (!P || *P != '"') return FALSE;
	P++;
	char Utf8[4096];
	size_t O = 0;
	while (*P && *P != '"' && O + 1 < sizeof(Utf8))
	{
		if (*P == '\\' && P[1])
		{
			P++;
			switch (*P)
			{
			case 'n': Utf8[O++] = '\n'; break;
			case 'r': Utf8[O++] = '\r'; break;
			case 't': Utf8[O++] = '\t'; break;
			case 'u': P += 4; Utf8[O++] = '?'; break;
			default: Utf8[O++] = *P; break;
			}
			if (*P) P++;
		}
		else
		{
			Utf8[O++] = *P++;
		}
	}
	Utf8[O] = 0;
	Cloud__Utf8ToWide(Utf8, -1, Out, Cap);
	return TRUE;
}

static BOOL Cloud__JsonGetInt64(const char* Json, const char* QuotedKey, long long* Out)
{
	const char* P = Cloud__JsonValue(Json, QuotedKey);
	if (!P) return FALSE;
	BOOL Negative = FALSE;
	if (*P == '-') { Negative = TRUE; P++; }
	if (*P < '0' || *P > '9') return FALSE;
	long long Value = 0;
	while (*P >= '0' && *P <= '9')
	{
		Value = Value * 10 + (*P - '0');
		P++;
	}
	*Out = Negative ? -Value : Value;
	return TRUE;
}

static void Cloud__HttpErrorMessage(const CloudHttpResponse* Response, WCHAR* Out, size_t Cap)
{
	Out[0] = 0;
	if (Response->body)
	{
		const char* Err = strstr(Response->body, "\"error\"");
		if (Err)
		{
			const char* CodePos = strstr(Err, "\"code\"");
			const char* MessagePos = strstr(Err, "\"message\"");
			WCHAR Message[256] = { 0 };
			if (MessagePos && Cloud__JsonGetString(Response->body, "\"message\"", Message, _countof(Message)) && Message[0])
			{
				_snwprintf_s(Out, Cap, _TRUNCATE, L"%ls", Message);
				if (CodePos)
				{
					WCHAR Code[64] = { 0 };
					if (Cloud__JsonGetString(Response->body, "\"code\"", Code, _countof(Code)) && Code[0])
					{
						size_t Used = wcslen(Out);
						_snwprintf_s(Out + Used, Cap - Used, _TRUNCATE, L" (%ls)", Code);
					}
				}
				return;
			}
		}
	}
	_snwprintf_s(Out, Cap, _TRUNCATE, L"The cloud service returned HTTP %u.", Response->status);
}

// ---------------------------------------------------------------------------
// Local state and history files (%LOCALAPPDATA%\CamStudio\cloud)
// ---------------------------------------------------------------------------

typedef struct
{
	char* data;
	size_t len;
	size_t cap;
	BOOL failed;
} CloudJsonBuf;

static void Cloud__JbInit(CloudJsonBuf* B)
{
	B->data = NULL;
	B->len = 0;
	B->cap = 0;
	B->failed = FALSE;
}

static void Cloud__JbFree(CloudJsonBuf* B)
{
	if (B->data) HeapFree(GetProcessHeap(), 0, B->data);
	B->data = NULL;
	B->len = 0;
	B->cap = 0;
}

static BOOL Cloud__JbReserve(CloudJsonBuf* B, size_t Extra)
{
	if (B->failed) return FALSE;
	if (B->len + Extra + 1 <= B->cap) return TRUE;
	size_t NewCap = B->cap ? B->cap : 1024;
	while (NewCap < B->len + Extra + 1) NewCap *= 2;
	char* Larger = B->data
		? (char*)HeapReAlloc(GetProcessHeap(), 0, B->data, NewCap)
		: (char*)HeapAlloc(GetProcessHeap(), 0, NewCap);
	if (!Larger) { B->failed = TRUE; return FALSE; }
	B->data = Larger;
	B->cap = NewCap;
	return TRUE;
}

static void Cloud__JbRaw(CloudJsonBuf* B, const char* Text)
{
	size_t N = strlen(Text);
	if (!Cloud__JbReserve(B, N)) return;
	CopyMemory(B->data + B->len, Text, N);
	B->len += N;
	B->data[B->len] = 0;
}

static void Cloud__JbUInt(CloudJsonBuf* B, unsigned long long Value)
{
	char Temp[32];
	_snprintf_s(Temp, sizeof(Temp), _TRUNCATE, "%llu", Value);
	Cloud__JbRaw(B, Temp);
}

// Writes a JSON string with quotes, escaping the wide string as UTF-8.
static void Cloud__JbWide(CloudJsonBuf* B, LPCWSTR Text)
{
	Cloud__JbRaw(B, "\"");
	if (Text && Text[0])
	{
		char* Utf8 = NULL;
		DWORD Utf8Len = 0;
		if (Cloud__WideToUtf8Alloc(Text, &Utf8, &Utf8Len))
		{
			for (DWORD I = 0; I < Utf8Len; I++)
			{
				unsigned char C = (unsigned char)Utf8[I];
				if (C == '"') Cloud__JbRaw(B, "\\\"");
				else if (C == '\\') Cloud__JbRaw(B, "\\\\");
				else if (C == '\n') Cloud__JbRaw(B, "\\n");
				else if (C == '\r') Cloud__JbRaw(B, "\\r");
				else if (C == '\t') Cloud__JbRaw(B, "\\t");
				else if (C < 0x20)
				{
					char Esc[8];
					_snprintf_s(Esc, sizeof(Esc), _TRUNCATE, "\\u%04x", (unsigned)C);
					Cloud__JbRaw(B, Esc);
				}
				else
				{
					char One[2] = { (char)C, 0 };
					Cloud__JbRaw(B, One);
				}
			}
			HeapFree(GetProcessHeap(), 0, Utf8);
		}
	}
	Cloud__JbRaw(B, "\"");
}

static BOOL Cloud__EnsureStateDir(void)
{
	if (gCloudStateDirReady) return TRUE;
	WCHAR Base[MAX_PATH] = { 0 };
	DWORD N = GetEnvironmentVariableW(L"LOCALAPPDATA", Base, _countof(Base));
	if (N == 0 || N >= _countof(Base)) return FALSE;
	WCHAR Parent[MAX_PATH] = { 0 };
	_snwprintf_s(Parent, _countof(Parent), _TRUNCATE, L"%ls\\CamStudio", Base);
	CreateDirectoryW(Parent, NULL);
	_snwprintf_s(gCloudStateDir, _countof(gCloudStateDir), _TRUNCATE, L"%ls\\cloud", Parent);
	CreateDirectoryW(gCloudStateDir, NULL);
	if (_snwprintf_s(gCloudStatePath, _countof(gCloudStatePath), _TRUNCATE, L"%ls\\state.json", gCloudStateDir) < 0) return FALSE;
	if (_snwprintf_s(gCloudHistoryPath, _countof(gCloudHistoryPath), _TRUNCATE, L"%ls\\history.json", gCloudStateDir) < 0) return FALSE;
	DWORD Attr = GetFileAttributesW(gCloudStateDir);
	if (Attr == INVALID_FILE_ATTRIBUTES || !(Attr & FILE_ATTRIBUTE_DIRECTORY)) return FALSE;
	gCloudStateDirReady = TRUE;
	return TRUE;
}

static char* Cloud__ReadTextFile(LPCWSTR Path, DWORD MaxBytes)
{
	HANDLE File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
		NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, NULL);
	if (File == INVALID_HANDLE_VALUE) return NULL;
	LARGE_INTEGER Size;
	if (!GetFileSizeEx(File, &Size) || Size.QuadPart < 0 || Size.QuadPart > (LONGLONG)MaxBytes)
	{
		CloseHandle(File);
		return NULL;
	}
	DWORD Len = (DWORD)Size.QuadPart;
	char* Buffer = (char*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)Len + 1);
	if (!Buffer) { CloseHandle(File); return NULL; }
	DWORD Read = 0;
	BOOL Ok = Len == 0 || (ReadFile(File, Buffer, Len, &Read, NULL) && Read == Len);
	CloseHandle(File);
	if (!Ok) { HeapFree(GetProcessHeap(), 0, Buffer); return NULL; }
	Buffer[Len] = 0;
	return Buffer;
}

// Writes to a temp file beside the target, flushes it, then replaces the
// target in one step so a crash or power loss never leaves a half-written file.
static BOOL Cloud__WriteTextFileAtomic(LPCWSTR Path, const char* Data, DWORD Len)
{
	WCHAR Temp[MAX_PATH + 16];
	if (_snwprintf_s(Temp, _countof(Temp), _TRUNCATE, L"%ls.tmp", Path) < 0) return FALSE;
	HANDLE File = CreateFileW(Temp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
	if (File == INVALID_HANDLE_VALUE) return FALSE;
	DWORD Written = 0;
	BOOL Ok = WriteFile(File, Data, Len, &Written, NULL) && Written == Len;
	if (Ok) FlushFileBuffers(File);
	CloseHandle(File);
	if (!Ok) { DeleteFileW(Temp); return FALSE; }
	if (!MoveFileExW(Temp, Path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
	{
		DeleteFileW(Temp);
		return FALSE;
	}
	return TRUE;
}

static BOOL Cloud__GetFileInfo(LPCWSTR Path, UINT64* Size, UINT64* Mtime)
{
	if (Path == NULL || Path[0] == 0) return FALSE;
	WIN32_FILE_ATTRIBUTE_DATA Attributes;
	if (!GetFileAttributesExW(Path, GetFileExInfoStandard, &Attributes)) return FALSE;
	if (Attributes.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) return FALSE;
	if (Size)
	{
		ULARGE_INTEGER Value;
		Value.LowPart = Attributes.nFileSizeLow;
		Value.HighPart = Attributes.nFileSizeHigh;
		*Size = Value.QuadPart;
	}
	if (Mtime)
	{
		ULARGE_INTEGER Value;
		Value.LowPart = Attributes.ftLastWriteTime.dwLowDateTime;
		Value.HighPart = Attributes.ftLastWriteTime.dwHighDateTime;
		*Mtime = Value.QuadPart;
	}
	return TRUE;
}

static UINT64 Cloud__NowUnixSeconds(void)
{
	FILETIME Now;
	GetSystemTimeAsFileTime(&Now);
	ULARGE_INTEGER Value;
	Value.LowPart = Now.dwLowDateTime;
	Value.HighPart = Now.dwHighDateTime;
	// 100 ns ticks since 1601 to seconds since 1970.
	if (Value.QuadPart < 116444736000000000ULL) return 0;
	return (Value.QuadPart - 116444736000000000ULL) / 10000000ULL;
}

static BOOL Cloud__IsServerTrimChar(WCHAR C)
{
	return C == L' ' || C == L'\t' || C == L'\r' || C == L'\n';
}

static BOOL Cloud__IsControlStripped(WCHAR C)
{
	return (C < 0x20 && C != L'\t' && C != L'\n' && C != L'\r') || C == 0x7F;
}

// Mirrors the server's title cleaning (trim, collapse whitespace, 120 chars)
// so resumed or adopted uploads can be matched reliably.
static void Cloud__NormalizeTitle(LPCWSTR In, WCHAR* Out, size_t Cap)
{
	if (Cap == 0) return;
	size_t O = 0;
	BOOL PendingSpace = FALSE;
	if (In)
	{
		for (const WCHAR* P = In; *P && O + 1 < Cap && O < 120; P++)
		{
			WCHAR C = *P;
			if (Cloud__IsControlStripped(C)) continue;
			if (Cloud__IsServerTrimChar(C)) { if (O > 0) PendingSpace = TRUE; continue; }
			if (PendingSpace) { if (O + 2 >= Cap || O + 1 >= 120) break; Out[O++] = L' '; PendingSpace = FALSE; }
			Out[O++] = C;
		}
	}
	Out[O] = 0;
}

// Mirrors the server's description cleaning (control strip, CRLF -> LF, trim, 2000 chars).
static void Cloud__NormalizeDescription(LPCWSTR In, WCHAR* Out, size_t Cap)
{
	if (Cap == 0) return;
	WCHAR Temp[4096];
	size_t T = 0;
	if (In)
	{
		for (const WCHAR* P = In; *P && T + 1 < _countof(Temp); P++)
		{
			WCHAR C = *P;
			if (Cloud__IsControlStripped(C)) continue;
			if (C == L'\r' && P[1] == L'\n') continue;
			Temp[T++] = C;
		}
	}
	Temp[T] = 0;
	size_t Start = 0;
	while (Start < T && Cloud__IsServerTrimChar(Temp[Start])) Start++;
	size_t End = T;
	while (End > Start && Cloud__IsServerTrimChar(Temp[End - 1])) End--;
	size_t Len = End - Start;
	if (Len > 2000) Len = 2000;
	if (Len >= Cap) Len = Cap - 1;
	CopyMemory(Out, Temp + Start, Len * sizeof(WCHAR));
	Out[Len] = 0;
}

static void Cloud__SaveStateLocked(void)
{
	if (!gCloudJobPath[0] || !gCloudJobPhase[0]) return;
	if (!Cloud__EnsureStateDir()) return;
	CloudJsonBuf B;
	Cloud__JbInit(&B);
	Cloud__JbRaw(&B, "{\n  \"version\": 1,\n  \"job_id\": "); Cloud__JbWide(&B, gCloudJobId);
	Cloud__JbRaw(&B, ",\n  \"video_id\": "); Cloud__JbWide(&B, gCloudVideoId);
	Cloud__JbRaw(&B, ",\n  \"phase\": "); Cloud__JbWide(&B, gCloudJobPhase);
	Cloud__JbRaw(&B, ",\n  \"local_path\": "); Cloud__JbWide(&B, gCloudJobPath);
	Cloud__JbRaw(&B, ",\n  \"size_bytes\": "); Cloud__JbUInt(&B, gCloudJobSizeBytes);
	Cloud__JbRaw(&B, ",\n  \"last_write_time\": "); Cloud__JbUInt(&B, gCloudJobLastWriteTime);
	Cloud__JbRaw(&B, ",\n  \"duration_ms\": "); Cloud__JbUInt(&B, gCloudJobDurationMs);
	Cloud__JbRaw(&B, ",\n  \"width\": "); Cloud__JbUInt(&B, gCloudJobWidth);
	Cloud__JbRaw(&B, ",\n  \"height\": "); Cloud__JbUInt(&B, gCloudJobHeight);
	Cloud__JbRaw(&B, ",\n  \"title\": "); Cloud__JbWide(&B, gCloudJobTitle);
	Cloud__JbRaw(&B, ",\n  \"description\": "); Cloud__JbWide(&B, gCloudJobDescription);
	Cloud__JbRaw(&B, ",\n  \"visibility\": "); Cloud__JbWide(&B, gCloudJobPublic ? L"public" : L"unlisted");
	Cloud__JbRaw(&B, ",\n  \"allow_download\": "); Cloud__JbUInt(&B, gCloudJobAllowDownload ? 1 : 0);
	Cloud__JbRaw(&B, ",\n  \"parts_done\": "); Cloud__JbUInt(&B, (unsigned long long)(gCloudPartsDone < 0 ? 0 : gCloudPartsDone));
	Cloud__JbRaw(&B, ",\n  \"total_parts\": "); Cloud__JbUInt(&B, (unsigned long long)(gCloudTotalParts < 0 ? 0 : gCloudTotalParts));
	Cloud__JbRaw(&B, ",\n  \"created_at\": "); Cloud__JbUInt(&B, gCloudJobCreatedAt);
	Cloud__JbRaw(&B, ",\n  \"last_error\": "); Cloud__JbWide(&B, gCloudUploadError);
	Cloud__JbRaw(&B, ",\n  \"share_url\": "); Cloud__JbWide(&B, gCloudShareUrl);
	Cloud__JbRaw(&B, ",\n  \"embed_url\": "); Cloud__JbWide(&B, gCloudEmbedUrl);
	Cloud__JbRaw(&B, "\n}\n");
	if (!B.failed && B.data) Cloud__WriteTextFileAtomic(gCloudStatePath, B.data, (DWORD)B.len);
	Cloud__JbFree(&B);
}

static void Cloud__DeleteStateFile(void)
{
	if (gCloudStatePath[0]) DeleteFileW(gCloudStatePath);
}

static void Cloud__SaveHistoryUnlocked(void)
{
	if (!Cloud__EnsureStateDir()) return;
	CloudJsonBuf B;
	Cloud__JbInit(&B);
	Cloud__JbRaw(&B, "{\n  \"items\": [\n");
	for (int I = 0; I < gCloudHistoryCount; I++)
	{
		if (I > 0) Cloud__JbRaw(&B, ",\n");
		const CloudHistoryEntry* E = &gCloudHistory[I];
		Cloud__JbRaw(&B, "    {\"video_id\": "); Cloud__JbWide(&B, E->videoId);
		Cloud__JbRaw(&B, ", \"title\": "); Cloud__JbWide(&B, E->title);
		Cloud__JbRaw(&B, ", \"local_path\": "); Cloud__JbWide(&B, E->path);
		Cloud__JbRaw(&B, ", \"share_url\": "); Cloud__JbWide(&B, E->shareUrl);
		Cloud__JbRaw(&B, ", \"embed_url\": "); Cloud__JbWide(&B, E->embedUrl);
		Cloud__JbRaw(&B, ", \"embed_code\": "); Cloud__JbWide(&B, E->embedCode);
		Cloud__JbRaw(&B, ", \"size_bytes\": "); Cloud__JbUInt(&B, E->sizeBytes);
		Cloud__JbRaw(&B, ", \"last_write_time\": "); Cloud__JbUInt(&B, E->lastWriteTime);
		Cloud__JbRaw(&B, ", \"duration_ms\": "); Cloud__JbUInt(&B, E->durationMs);
		Cloud__JbRaw(&B, ", \"width\": "); Cloud__JbUInt(&B, E->width);
		Cloud__JbRaw(&B, ", \"height\": "); Cloud__JbUInt(&B, E->height);
		Cloud__JbRaw(&B, ", \"finished_at\": "); Cloud__JbUInt(&B, E->finishedAt);
		Cloud__JbRaw(&B, "}");
	}
	Cloud__JbRaw(&B, "\n  ]\n}\n");
	if (!B.failed && B.data) Cloud__WriteTextFileAtomic(gCloudHistoryPath, B.data, (DWORD)B.len);
	Cloud__JbFree(&B);
}

// Adds the finished current job to the front of history. Call with gCloudLock held.
static void Cloud__AddHistoryLocked(void)
{
	if (gCloudHistoryCount > CLOUD_HISTORY_MAX) gCloudHistoryCount = CLOUD_HISTORY_MAX;
	if (gCloudHistoryCount == CLOUD_HISTORY_MAX)
	{
		for (int I = CLOUD_HISTORY_MAX - 1; I > 0; I--) gCloudHistory[I] = gCloudHistory[I - 1];
	}
	else
	{
		for (int I = gCloudHistoryCount; I > 0; I--) gCloudHistory[I] = gCloudHistory[I - 1];
		gCloudHistoryCount++;
	}
	CloudHistoryEntry* E = &gCloudHistory[0];
	ZeroMemory(E, sizeof(*E));
	Cloud__SetWide(E->videoId, _countof(E->videoId), gCloudVideoId);
	Cloud__SetWide(E->title, _countof(E->title), gCloudJobTitle);
	Cloud__SetWide(E->path, _countof(E->path), gCloudJobPath);
	Cloud__SetWide(E->shareUrl, _countof(E->shareUrl), gCloudShareUrl);
	Cloud__SetWide(E->embedUrl, _countof(E->embedUrl), gCloudEmbedUrl);
	Cloud__SetWide(E->embedCode, _countof(E->embedCode), gCloudEmbedCode);
	E->sizeBytes = gCloudJobSizeBytes;
	E->lastWriteTime = gCloudJobLastWriteTime;
	E->durationMs = gCloudJobDurationMs;
	E->width = gCloudJobWidth;
	E->height = gCloudJobHeight;
	E->finishedAt = Cloud__NowUnixSeconds();
	Cloud__SaveHistoryUnlocked();
}

static void Cloud__RemoveHistoryLocked(LPCWSTR VideoId)
{
	if (!VideoId || !VideoId[0]) return;
	BOOL Changed = FALSE;
	for (int I = 0; I < gCloudHistoryCount; I++)
	{
		if (wcscmp(gCloudHistory[I].videoId, VideoId) == 0)
		{
			for (int J = I; J + 1 < gCloudHistoryCount; J++) gCloudHistory[J] = gCloudHistory[J + 1];
			gCloudHistoryCount--;
			Changed = TRUE;
			break;
		}
	}
	if (Changed) Cloud__SaveHistoryUnlocked();
}

static const char* Cloud__FindArrayStart(const char* Json, const char* QuotedKey)
{
	const char* P = Cloud__JsonValue(Json, QuotedKey);
	if (!P || *P != '[') return NULL;
	return P + 1;
}

static void Cloud__ParseHistoryObject(const char* Obj)
{
	if (gCloudHistoryCount >= CLOUD_HISTORY_MAX) return;
	CloudHistoryEntry* E = &gCloudHistory[gCloudHistoryCount];
	ZeroMemory(E, sizeof(*E));
	long long Value = 0;
	if (!Cloud__JsonGetString(Obj, "\"video_id\"", E->videoId, _countof(E->videoId))) return;
	Cloud__JsonGetString(Obj, "\"title\"", E->title, _countof(E->title));
	Cloud__JsonGetString(Obj, "\"local_path\"", E->path, _countof(E->path));
	Cloud__JsonGetString(Obj, "\"share_url\"", E->shareUrl, _countof(E->shareUrl));
	Cloud__JsonGetString(Obj, "\"embed_url\"", E->embedUrl, _countof(E->embedUrl));
	Cloud__JsonGetString(Obj, "\"embed_code\"", E->embedCode, _countof(E->embedCode));
	if (Cloud__JsonGetInt64(Obj, "\"size_bytes\"", &Value) && Value > 0) E->sizeBytes = (UINT64)Value;
	if (Cloud__JsonGetInt64(Obj, "\"last_write_time\"", &Value) && Value > 0) E->lastWriteTime = (UINT64)Value;
	if (Cloud__JsonGetInt64(Obj, "\"duration_ms\"", &Value) && Value > 0) E->durationMs = (UINT64)Value;
	if (Cloud__JsonGetInt64(Obj, "\"width\"", &Value) && Value > 0) E->width = (DWORD)Value;
	if (Cloud__JsonGetInt64(Obj, "\"height\"", &Value) && Value > 0) E->height = (DWORD)Value;
	if (Cloud__JsonGetInt64(Obj, "\"finished_at\"", &Value) && Value > 0) E->finishedAt = (UINT64)Value;
	gCloudHistoryCount++;
}

static void Cloud__LoadHistory(void)
{
	gCloudHistoryCount = 0;
	if (!Cloud__EnsureStateDir()) return;
	char* Json = Cloud__ReadTextFile(gCloudHistoryPath, 256 * 1024);
	if (!Json) return;
	const char* P = Cloud__FindArrayStart(Json, "\"items\"");
	if (P)
	{
		while (*P && gCloudHistoryCount < CLOUD_HISTORY_MAX)
		{
			while (*P == ' ' || *P == '\r' || *P == '\n' || *P == '\t' || *P == ',') P++;
			if (*P != '{') break;
			const char* Start = P;
			BOOL InString = FALSE;
			for (; *P; P++)
			{
				if (InString)
				{
					if (*P == '\\' && P[1]) { P++; continue; }
					if (*P == '"') InString = FALSE;
				}
				else
				{
					if (*P == '"') InString = TRUE;
					else if (*P == '}') { P++; break; }
				}
			}
			size_t Len = (size_t)(P - Start);
			if (Len > 0 && Len < 16384)
			{
				char Obj[16384];
				CopyMemory(Obj, Start, Len);
				Obj[Len] = 0;
				Cloud__ParseHistoryObject(Obj);
			}
			if (*P == 0) break;
		}
	}
	HeapFree(GetProcessHeap(), 0, Json);
}

// Loads state.json into the job globals without touching the network.
static BOOL Cloud__LoadState(void)
{
	if (!Cloud__EnsureStateDir()) return FALSE;
	char* Json = Cloud__ReadTextFile(gCloudStatePath, 256 * 1024);
	if (!Json) return FALSE;
	WCHAR Phase[32] = { 0 };
	BOOL HavePhase = Cloud__JsonGetString(Json, "\"phase\"", Phase, _countof(Phase));
	if (!HavePhase) { HeapFree(GetProcessHeap(), 0, Json); return FALSE; }
	long long Value = 0;
	WCHAR Tmp[2048] = { 0 };
	if (Cloud__JsonGetString(Json, "\"job_id\"", gCloudJobId, _countof(gCloudJobId))) {}
	if (Cloud__JsonGetString(Json, "\"video_id\"", gCloudVideoId, _countof(gCloudVideoId))) {}
	if (Cloud__JsonGetString(Json, "\"local_path\"", gCloudJobPath, _countof(gCloudJobPath))) {}
	Cloud__JsonGetString(Json, "\"title\"", gCloudJobTitle, _countof(gCloudJobTitle));
	Cloud__JsonGetString(Json, "\"description\"", gCloudJobDescription, _countof(gCloudJobDescription));
	if (Cloud__JsonGetString(Json, "\"visibility\"", Tmp, _countof(Tmp))) gCloudJobPublic = wcscmp(Tmp, L"public") == 0;
	if (Cloud__JsonGetInt64(Json, "\"allow_download\"", &Value)) gCloudJobAllowDownload = Value != 0;
	if (Cloud__JsonGetInt64(Json, "\"size_bytes\"", &Value) && Value > 0) gCloudJobSizeBytes = (UINT64)Value;
	if (Cloud__JsonGetInt64(Json, "\"last_write_time\"", &Value) && Value > 0) gCloudJobLastWriteTime = (UINT64)Value;
	if (Cloud__JsonGetInt64(Json, "\"duration_ms\"", &Value) && Value > 0) gCloudJobDurationMs = (UINT64)Value;
	if (Cloud__JsonGetInt64(Json, "\"width\"", &Value) && Value > 0) gCloudJobWidth = (DWORD)Value;
	if (Cloud__JsonGetInt64(Json, "\"height\"", &Value) && Value > 0) gCloudJobHeight = (DWORD)Value;
	if (Cloud__JsonGetInt64(Json, "\"parts_done\"", &Value) && Value >= 0) gCloudPartsDone = (int)Value;
	if (Cloud__JsonGetInt64(Json, "\"total_parts\"", &Value) && Value >= 0) gCloudTotalParts = (int)Value;
	if (Cloud__JsonGetInt64(Json, "\"created_at\"", &Value) && Value > 0) gCloudJobCreatedAt = (UINT64)Value;
	Cloud__JsonGetString(Json, "\"last_error\"", gCloudUploadError, _countof(gCloudUploadError));
	Cloud__JsonGetString(Json, "\"share_url\"", gCloudShareUrl, _countof(gCloudShareUrl));
	Cloud__JsonGetString(Json, "\"embed_url\"", gCloudEmbedUrl, _countof(gCloudEmbedUrl));
	HeapFree(GetProcessHeap(), 0, Json);

	if (gCloudJobPath[0] == 0) return FALSE;
	if (gCloudTotalParts > CLOUD_MAX_PARTS) gCloudTotalParts = 0;
	if (gCloudPartsDone > gCloudTotalParts) gCloudPartsDone = gCloudTotalParts;

	if (wcscmp(Phase, L"failed_processing") == 0)
	{
		gCloudUploadState = CLOUD_UPLOAD_FAILED_PROCESSING;
		Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"failed_processing");
	}
	else if (wcscmp(Phase, L"failed") == 0 && gCloudVideoId[0])
	{
		gCloudUploadState = CLOUD_UPLOAD_FAILED;
		Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"failed");
	}
	else if (wcscmp(Phase, L"uploading") == 0 || wcscmp(Phase, L"processing") == 0)
	{
		gCloudUploadState = CLOUD_UPLOAD_PAUSED;
		Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), Phase);
		Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus),
			wcscmp(Phase, L"processing") == 0 ? L"Making the web copy..." : L"Upload paused.");
	}
	else
	{
		return FALSE;
	}
	if (!gCloudJobTitle[0])
	{
		const WCHAR* Name = PathFindFileNameW(gCloudJobPath);
		Cloud__SetWide(gCloudJobTitle, _countof(gCloudJobTitle), Name ? Name : L"CamStudio recording");
	}
	return TRUE;
}

static void Cloud__SetDefaultTitleFromPath(LPCWSTR Path, WCHAR* Out, size_t Cap)
{
	Out[0] = 0;
	if (!Path || !Path[0]) return;
	const WCHAR* Name = PathFindFileNameW(Path);
	if (!Name) return;
	Cloud__SetWide(Out, Cap, Name);
	WCHAR* Dot = wcsrchr(Out, L'.');
	if (Dot && Dot != Out) *Dot = 0;
	if (Out[0] == 0) Cloud__SetWide(Out, Cap, L"CamStudio recording");
}

// Records the latest normally saved recording (called after a normal stop).
static void Cloud__SetLatestRecording(const RecordingResult* Result)
{
	if (Result == NULL || Result->Path[0] == 0) return;
	if (Result->Result == NULL || wcscmp(Result->Result, L"ok") != 0) return;
	UINT64 Size = 0, Mtime = 0;
	if (!Cloud__GetFileInfo(Result->Path, &Size, &Mtime)) return;
	ZeroMemory(&gCloudLatest, sizeof(gCloudLatest));
	gCloudLatest.valid = TRUE;
	Cloud__SetWide(gCloudLatest.path, _countof(gCloudLatest.path), Result->Path);
	gCloudLatest.sizeBytes = Size;
	gCloudLatest.lastWriteTime = Mtime;
	gCloudLatest.durationMs = Result->DurationMs;
	gCloudLatest.width = Result->Width;
	gCloudLatest.height = Result->Height;
}

// Finds the latest normally saved recording from this session, or from local
// history if the file is still there and unchanged.
static BOOL Cloud__FindLatestRecording(CloudRecordingRef* Out)
{
	ZeroMemory(Out, sizeof(*Out));
	if (gCloudLatest.valid && gCloudLatest.path[0])
	{
		UINT64 Size = 0, Mtime = 0;
		if (Cloud__GetFileInfo(gCloudLatest.path, &Size, &Mtime) &&
			Size == gCloudLatest.sizeBytes && Mtime == gCloudLatest.lastWriteTime)
		{
			*Out = gCloudLatest;
			Out->valid = TRUE;
			return TRUE;
		}
	}
	for (int I = 0; I < gCloudHistoryCount; I++)
	{
		const CloudHistoryEntry* E = &gCloudHistory[I];
		if (E->path[0] == 0) continue;
		UINT64 Size = 0, Mtime = 0;
		if (!Cloud__GetFileInfo(E->path, &Size, &Mtime)) continue;
		if (Size != E->sizeBytes || Mtime != E->lastWriteTime) continue;
		Out->valid = TRUE;
		Cloud__SetWide(Out->path, _countof(Out->path), E->path);
		Out->sizeBytes = Size;
		Out->lastWriteTime = Mtime;
		Out->durationMs = E->durationMs;
		Out->width = E->width;
		Out->height = E->height;
		return TRUE;
	}
	return FALSE;
}

static void Cloud__SetDialogTarget(const CloudRecordingRef* Ref)
{
	if (Ref && Ref->valid) gCloudDialogTarget = *Ref;
	else ZeroMemory(&gCloudDialogTarget, sizeof(gCloudDialogTarget));
}

// ---------------------------------------------------------------------------
// Credential Manager and account state
// ---------------------------------------------------------------------------

static BOOL Cloud__StoreCredential(LPCWSTR Email, LPCWSTR RefreshToken)
{
	char* Utf8 = NULL;
	DWORD Utf8Len = 0;
	if (!Cloud__WideToUtf8Alloc(RefreshToken, &Utf8, &Utf8Len)) return FALSE;
	CREDENTIALW Cred = { 0 };
	Cred.Type = CRED_TYPE_GENERIC;
	Cred.TargetName = (LPWSTR)CLOUD_CRED_TARGET;
	Cred.UserName = (LPWSTR)(Email && Email[0] ? Email : L"CamStudio Cloud account");
	Cred.CredentialBlobSize = Utf8Len;
	Cred.CredentialBlob = (LPBYTE)Utf8;
	Cred.Persist = CRED_PERSIST_LOCAL_MACHINE;
	BOOL Ok = CredWriteW(&Cred, 0);
	SecureZeroMemory(Utf8, Utf8Len);
	HeapFree(GetProcessHeap(), 0, Utf8);
	return Ok;
}

static BOOL Cloud__LoadCredential(WCHAR* Email, size_t EmailCap, WCHAR* Refresh, size_t RefreshCap)
{
	if (EmailCap > 0) Email[0] = 0;
	if (RefreshCap > 0) Refresh[0] = 0;
	PCREDENTIALW Cred = NULL;
	if (!CredReadW(CLOUD_CRED_TARGET, CRED_TYPE_GENERIC, 0, &Cred) || Cred == NULL) return FALSE;
	BOOL Ok = FALSE;
	if (Cred->UserName) Cloud__SetWide(Email, EmailCap, Cred->UserName);
	if (Cred->CredentialBlob && Cred->CredentialBlobSize > 0)
	{
		char Utf8[1024] = { 0 };
		DWORD Copy = Cred->CredentialBlobSize;
		if (Copy >= sizeof(Utf8)) Copy = sizeof(Utf8) - 1;
		CopyMemory(Utf8, Cred->CredentialBlob, Copy);
		Utf8[Copy] = 0;
		Cloud__Utf8ToWide(Utf8, -1, Refresh, RefreshCap);
		SecureZeroMemory(Utf8, sizeof(Utf8));
		Ok = Refresh[0] != 0;
	}
	CredFree(Cred);
	return Ok;
}

static void Cloud__DeleteCredential(void)
{
	CredDeleteW(CLOUD_CRED_TARGET, CRED_TYPE_GENERIC, 0);
}

static void Cloud__NotifySummary(void)
{
	HWND Summary = gSummaryWindow;
	if (Summary != NULL && IsWindow(Summary))
	{
		PostMessageW(Summary, WM_CAMSTUDIO_CLOUD_STATE, 0, 0);
	}
	// The main window refreshes the tray tooltip on the UI thread.
	HWND Main = gWindow;
	if (Main != NULL && IsWindow(Main))
	{
		PostMessageW(Main, WM_CAMSTUDIO_CLOUD_STATE, 0, 0);
	}
}

// ---------------------------------------------------------------------------
// Account / token helpers
// ---------------------------------------------------------------------------

static BOOL Cloud__ParseTokenResponse(const char* Json, WCHAR* Access, size_t AccessCap,
	WCHAR* Refresh, size_t RefreshCap, WCHAR* Email, size_t EmailCap)
{
	Access[0] = 0;
	Refresh[0] = 0;
	if (EmailCap > 0) Email[0] = 0;
	if (!Cloud__JsonGetString(Json, "\"access_token\"", Access, AccessCap)) return FALSE;
	if (!Cloud__JsonGetString(Json, "\"refresh_token\"", Refresh, RefreshCap)) return FALSE;
	if (EmailCap > 0) Cloud__JsonGetString(Json, "\"email\"", Email, EmailCap);
	return Access[0] != 0 && Refresh[0] != 0;
}

// Clears in-memory tokens (and optionally the Credential Manager target).
// Call with gCloudLock held.
static void Cloud__ClearSessionLocked(BOOL DeleteCredential)
{
	gCloudHasSession = FALSE;
	SecureZeroMemory(gCloudAccessToken, sizeof(gCloudAccessToken));
	SecureZeroMemory(gCloudRefreshToken, sizeof(gCloudRefreshToken));
	gCloudAccessExpiryTick = 0;
	gCloudAccountEmail[0] = 0;
	gCloudQuotaLine[0] = 0;
	if (DeleteCredential) Cloud__DeleteCredential();
}

static void Cloud__StoreSession(const WCHAR* Access, const WCHAR* Refresh, const WCHAR* Email)
{
	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(gCloudAccessToken, _countof(gCloudAccessToken), Access);
	Cloud__SetWide(gCloudRefreshToken, _countof(gCloudRefreshToken), Refresh);
	if (Email && Email[0]) Cloud__SetWide(gCloudAccountEmail, _countof(gCloudAccountEmail), Email);
	gCloudAccessExpiryTick = GetTickCount64() + 14ULL * 60ULL * 1000ULL;
	gCloudHasSession = TRUE;
	LeaveCriticalSection(&gCloudLock);
	if (Email && Email[0]) Cloud__StoreCredential(Email, Refresh);
	InterlockedExchange(&gCloudMeDirty, 1);
}

// Gets a valid access token into Out. Refreshes via the refresh token in
// Credential Manager when the in-memory access token is absent or near expiry.
// Only one refresh may be in flight at a time.
static BOOL Cloud__EnsureAccessTokenInner(WCHAR* Out, size_t OutCap)
{
	ULONGLONG Now = GetTickCount64();
	EnterCriticalSection(&gCloudLock);
	if (gCloudAccessToken[0] && Now + 30000ULL < gCloudAccessExpiryTick)
	{
		Cloud__SetWide(Out, OutCap, gCloudAccessToken);
		LeaveCriticalSection(&gCloudLock);
		return TRUE;
	}
	WCHAR Refresh[512] = { 0 };
	WCHAR Email[256] = { 0 };
	Cloud__SetWide(Refresh, _countof(Refresh), gCloudRefreshToken);
	Cloud__SetWide(Email, _countof(Email), gCloudAccountEmail);
	LeaveCriticalSection(&gCloudLock);

	if (!Refresh[0])
	{
		Cloud__LoadCredential(Email, _countof(Email), Refresh, _countof(Refresh));
	}
	if (!Refresh[0]) return FALSE;

	char RequestBody[1024];
	_snprintf_s(RequestBody, sizeof(RequestBody), _TRUNCATE, "{\"refresh_token\":\"%ls\"}", Refresh);
	CloudHttpResponse Response = { 0 };
	BOOL Ok = FALSE;
	if (Cloud__HttpRequest(L"POST", L"/api/desktop/auth/refresh", NULL, L"application/json", RequestBody, (DWORD)strlen(RequestBody), &Response))
	{
		if (Response.status == 200 && Response.body)
		{
			WCHAR Access[512] = { 0 }, NewRefresh[512] = { 0 }, NewEmail[256] = { 0 };
			if (Cloud__ParseTokenResponse(Response.body, Access, _countof(Access), NewRefresh, _countof(NewRefresh), NewEmail, _countof(NewEmail)))
			{
				if (!NewEmail[0]) Cloud__SetWide(NewEmail, _countof(NewEmail), Email);
				Cloud__StoreSession(Access, NewRefresh, NewEmail);
				Cloud__SetWide(Out, OutCap, Access);
				Ok = TRUE;
			}
		}
		else if (Response.status == 401)
		{
			// The refresh token was revoked or expired (for example an admin
			// revoked the device, or it was reused). Drop the local session so
			// the dialog asks for sign-in again rather than retrying forever.
			EnterCriticalSection(&gCloudLock);
			Cloud__ClearSessionLocked(TRUE);
			LeaveCriticalSection(&gCloudLock);
		}
	}
	Cloud__HttpFree(&Response);
	SecureZeroMemory(Refresh, sizeof(Refresh));
	SecureZeroMemory(RequestBody, sizeof(RequestBody));
	return Ok;
}

static BOOL Cloud__EnsureAccessToken(WCHAR* Out, size_t OutCap)
{
	if (!gCloudAuthLockReady) return FALSE;
	EnterCriticalSection(&gCloudAuthLock);
	BOOL Ok = Cloud__EnsureAccessTokenInner(Out, OutCap);
	LeaveCriticalSection(&gCloudAuthLock);
	return Ok;
}

static BOOL Cloud__ExchangeCodeForTokens(LPCWSTR Code, LPCWSTR Verifier, WCHAR* EmailOut, size_t EmailCap)
{
	WCHAR Body[512];
	_snwprintf_s(Body, _countof(Body), _TRUNCATE, L"{\"code\":\"%ls\",\"code_verifier\":\"%ls\"}", Code, Verifier);
	char* Utf8 = NULL;
	DWORD Utf8Len = 0;
	if (!Cloud__WideToUtf8Alloc(Body, &Utf8, &Utf8Len)) return FALSE;
	CloudHttpResponse Response = { 0 };
	BOOL Ok = FALSE;
	if (Cloud__HttpRequest(L"POST", L"/api/desktop/auth/token", NULL, L"application/json", Utf8, Utf8Len, &Response))
	{
		if (Response.status == 200 && Response.body)
		{
			WCHAR Access[512] = { 0 }, Refresh[512] = { 0 }, Email[256] = { 0 };
			if (Cloud__ParseTokenResponse(Response.body, Access, _countof(Access), Refresh, _countof(Refresh), Email, _countof(Email)))
			{
				if (!Email[0]) Cloud__SetWide(Email, _countof(Email), L"CamStudio Cloud account");
				Cloud__StoreSession(Access, Refresh, Email);
				if (EmailOut && EmailCap > 0) Cloud__SetWide(EmailOut, EmailCap, Email);
				Ok = TRUE;
			}
		}
	}
	Cloud__HttpFree(&Response);
	if (Utf8)
	{
		SecureZeroMemory(Utf8, Utf8Len);
		HeapFree(GetProcessHeap(), 0, Utf8);
	}
	SecureZeroMemory(Body, sizeof(Body));
	return Ok;
}

// ---------------------------------------------------------------------------
// Sign-in worker: loopback listener (same PC) + manual code (another device)
// ---------------------------------------------------------------------------

typedef struct
{
	WCHAR verifier[96];
	WCHAR state[64];
	WCHAR challenge[96];
} CloudSignInContext;

static SOCKET Cloud__CreateLoopbackListener(WORD* PortOut)
{
	SOCKET Listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	if (Listener == INVALID_SOCKET) return INVALID_SOCKET;
	struct sockaddr_in Addr;
	ZeroMemory(&Addr, sizeof(Addr));
	Addr.sin_family = AF_INET;
	Addr.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	Addr.sin_port = 0;
	if (bind(Listener, (struct sockaddr*)&Addr, sizeof(Addr)) == SOCKET_ERROR)
	{
		closesocket(Listener);
		return INVALID_SOCKET;
	}
	int AddrLen = sizeof(Addr);
	if (getsockname(Listener, (struct sockaddr*)&Addr, &AddrLen) == SOCKET_ERROR || listen(Listener, 1) == SOCKET_ERROR)
	{
		closesocket(Listener);
		return INVALID_SOCKET;
	}
	*PortOut = ntohs(Addr.sin_port);
	return Listener;
}

static BOOL Cloud__ExtractQueryValue(const char* Query, const char* Key, char* Out, size_t Cap)
{
	size_t KeyLen = strlen(Key);
	const char* P = Query;
	while (P && *P)
	{
		if (strncmp(P, Key, KeyLen) == 0 && P[KeyLen] == '=')
		{
			P += KeyLen + 1;
			size_t O = 0;
			while (*P && *P != '&' && *P != ' ' && *P != '\r' && *P != '\n' && O + 1 < Cap) Out[O++] = *P++;
			Out[O] = 0;
			return O > 0;
		}
		P = strchr(P, '&');
		if (P) P++;
	}
	return FALSE;
}

static void Cloud__SetSignInError(LPCWSTR Text)
{
	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(gCloudSignInError, _countof(gCloudSignInError), Text);
	Cloud__SetWide(gCloudSignInStatus, _countof(gCloudSignInStatus), L"");
	LeaveCriticalSection(&gCloudLock);
}

static BOOL Cloud__CompleteSignIn(const WCHAR* Code, const WCHAR* Verifier)
{
	WCHAR Email[256] = { 0 };
	if (Cloud__ExchangeCodeForTokens(Code, Verifier, Email, _countof(Email)))
	{
		EnterCriticalSection(&gCloudLock);
		gCloudHasSession = TRUE;
		Cloud__SetWide(gCloudAccountEmail, _countof(gCloudAccountEmail), Email);
		Cloud__SetWide(gCloudSignInStatus, _countof(gCloudSignInStatus), L"");
		gCloudSignInError[0] = 0;
		LeaveCriticalSection(&gCloudLock);
		InterlockedExchange(&gCloudMeDirty, 1);
		return TRUE;
	}
	return FALSE;
}

static DWORD WINAPI Cloud__SignInThreadProc(LPVOID Parameter)
{
	CloudSignInContext* Context = (CloudSignInContext*)Parameter;
	WCHAR RedirectUri[128];
	WCHAR EncodedRedirect[384];
	WCHAR EncodedDevice[128];
	WORD Port = 0;
	SOCKET Listener = INVALID_SOCKET;

	// Build redirect URI once we know the port.
	Listener = Cloud__CreateLoopbackListener(&Port);
	if (Listener == INVALID_SOCKET)
	{
		Cloud__SetSignInError(L"Could not start the local sign-in listener. Try again.");
		InterlockedExchange(&gCloudSignInActive, 0);
		return 0;
	}
	_snwprintf_s(RedirectUri, _countof(RedirectUri), _TRUNCATE, L"http://127.0.0.1:%u/callback", (unsigned)Port);
	Cloud__UrlEncode(RedirectUri, EncodedRedirect, _countof(EncodedRedirect));
	Cloud__UrlEncode(L"CamStudio on Windows", EncodedDevice, _countof(EncodedDevice));

	WCHAR AuthorizeUrl[1600];
	_snwprintf_s(AuthorizeUrl, _countof(AuthorizeUrl), _TRUNCATE,
		L"%ls/desktop/authorize?redirect_uri=%ls&state=%ls&code_challenge=%ls&device_name=%ls",
		CAMSTUDIO_CLOUD_ORIGIN, EncodedRedirect, Context->state, Context->challenge, EncodedDevice);

	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(gCloudSignInStatus, _countof(gCloudSignInStatus), L"Waiting for sign-in in your browser...");
	gCloudSignInError[0] = 0;
	gCloudHasPendingManualCode = FALSE;
	LeaveCriticalSection(&gCloudLock);

	ShellExecuteW(NULL, L"open", AuthorizeUrl, NULL, NULL, SW_SHOWNORMAL);

	ULONGLONG StartTick = GetTickCount64();
	BOOL Finished = FALSE;
	while (!Finished && (GetTickCount64() - StartTick) < 180000ULL)
	{
		if (InterlockedCompareExchange(&gCloudSignInCancel, 0, 0) != 0)
		{
			EnterCriticalSection(&gCloudLock);
			Cloud__SetWide(gCloudSignInStatus, _countof(gCloudSignInStatus), L"Sign-in cancelled.");
			LeaveCriticalSection(&gCloudLock);
			break;
		}

		// Manual code entered in the dialog (cross-device flow).
		WCHAR ManualCode[40] = { 0 };
		BOOL HaveManual = FALSE;
		EnterCriticalSection(&gCloudLock);
		if (gCloudHasPendingManualCode)
		{
			Cloud__SetWide(ManualCode, _countof(ManualCode), gCloudPendingManualCode);
			gCloudHasPendingManualCode = FALSE;
			HaveManual = ManualCode[0] != 0;
		}
		LeaveCriticalSection(&gCloudLock);
		if (HaveManual)
		{
			if (Cloud__CompleteSignIn(ManualCode, Context->verifier)) { Finished = TRUE; break; }
			Cloud__SetSignInError(L"That code was not accepted. Check it and try again, or use the browser link.");
		}

		fd_set ReadSet;
		FD_ZERO(&ReadSet);
		FD_SET(Listener, &ReadSet);
		struct timeval Timeout;
		Timeout.tv_sec = 0;
		Timeout.tv_usec = 200000;
		int Ready = select(0, &ReadSet, NULL, NULL, &Timeout);
		if (Ready > 0 && FD_ISSET(Listener, &ReadSet))
		{
			SOCKET Client = accept(Listener, NULL, NULL);
			if (Client == INVALID_SOCKET) continue;
			char Request[4096] = { 0 };
			int Received = recv(Client, Request, sizeof(Request) - 1, 0);
			BOOL CodeOk = FALSE;
			if (Received > 0)
			{
				Request[Received] = 0;
				const char* QueryStart = strstr(Request, "GET /callback?");
				if (QueryStart)
				{
					QueryStart += strlen("GET /callback?");
					char Code[256] = { 0 };
					char State[128] = { 0 };
					if (Cloud__ExtractQueryValue(QueryStart, "state", State, sizeof(State)) &&
						Cloud__ExtractQueryValue(QueryStart, "code", Code, sizeof(Code)))
					{
						char ExpectedState[128] = { 0 };
						WideCharToMultiByte(CP_UTF8, 0, Context->state, -1, ExpectedState, sizeof(ExpectedState), NULL, NULL);
						if (strcmp(State, ExpectedState) == 0)
						{
							WCHAR WideCode[256] = { 0 };
							Cloud__Utf8ToWide(Code, -1, WideCode, _countof(WideCode));
							CodeOk = Cloud__CompleteSignIn(WideCode, Context->verifier);
							if (!CodeOk) Cloud__SetSignInError(L"Sign-in could not be completed. Start sign-in again from CamStudio.");
						}
						else
						{
							Cloud__SetSignInError(L"Sign-in response did not match this request. Start sign-in again from CamStudio.");
						}
					}
				}
			}
			const char* Body = CodeOk
				? "<!doctype html><meta charset=utf-8><title>CamStudio Cloud</title><h1>Signed in</h1><p>You can return to CamStudio.</p>"
				: "<!doctype html><meta charset=utf-8><title>CamStudio Cloud</title><h1>Sign-in not completed</h1><p>Return to CamStudio and try again.</p>";
			char Response[1024];
			int ResponseLen = _snprintf_s(Response, sizeof(Response), _TRUNCATE,
				"HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: %u\r\nConnection: close\r\n\r\n%s",
				(unsigned)strlen(Body), Body);
			send(Client, Response, ResponseLen, 0);
			shutdown(Client, SD_BOTH);
			closesocket(Client);
			if (CodeOk) { Finished = TRUE; break; }
		}
	}
	if (!Finished && !gCloudSignInError[0] && InterlockedCompareExchange(&gCloudSignInCancel, 0, 0) == 0)
	{
		Cloud__SetSignInError(L"Sign-in timed out. Start sign-in again from CamStudio.");
	}

	closesocket(Listener);
	EnterCriticalSection(&gCloudLock);
	gCloudHasPendingManualCode = FALSE;
	SecureZeroMemory(Context->verifier, sizeof(Context->verifier));
	LeaveCriticalSection(&gCloudLock);
	HeapFree(GetProcessHeap(), 0, Context);
	InterlockedExchange(&gCloudSignInActive, 0);
	return 0;
}

static void Cloud__BeginSignIn(void)
{
	if (InterlockedCompareExchange(&gCloudSignInActive, 1, 0) != 0) return;

	CloudSignInContext* Context = (CloudSignInContext*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(CloudSignInContext));
	if (!Context) { InterlockedExchange(&gCloudSignInActive, 0); return; }

	BYTE VerifierBytes[32], StateBytes[16], ChallengeBytes[32];
	Cloud__RandomBytes(VerifierBytes, sizeof(VerifierBytes));
	Cloud__RandomBytes(StateBytes, sizeof(StateBytes));
	Cloud__Base64Url(VerifierBytes, sizeof(VerifierBytes), Context->verifier, _countof(Context->verifier));
	Cloud__Base64Url(StateBytes, sizeof(StateBytes), Context->state, _countof(Context->state));
	// PKCE hashes the ASCII verifier bytes, not the UTF-16 buffer.
	{
		char VerifierUtf8[128] = { 0 };
		WideCharToMultiByte(CP_UTF8, 0, Context->verifier, -1, VerifierUtf8, sizeof(VerifierUtf8), NULL, NULL);
		Cloud__Sha256(VerifierUtf8, (DWORD)strlen(VerifierUtf8), ChallengeBytes);
		SecureZeroMemory(VerifierUtf8, sizeof(VerifierUtf8));
	}
	Cloud__Base64Url(ChallengeBytes, sizeof(ChallengeBytes), Context->challenge, _countof(Context->challenge));

	InterlockedExchange(&gCloudSignInCancel, 0);
	if (gCloudSignInThread)
	{
		WaitForSingleObject(gCloudSignInThread, 0);
		CloseHandle(gCloudSignInThread);
		gCloudSignInThread = NULL;
	}
	HANDLE Thread = CreateThread(NULL, 0, Cloud__SignInThreadProc, Context, 0, NULL);
	if (!Thread)
	{
		HeapFree(GetProcessHeap(), 0, Context);
		InterlockedExchange(&gCloudSignInActive, 0);
		Cloud__SetSignInError(L"Could not start sign-in.");
	}
	else
	{
		gCloudSignInThread = Thread;
	}
}

static void Cloud__QueueManualCode(LPCWSTR Code)
{
	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(gCloudPendingManualCode, _countof(gCloudPendingManualCode), Code);
	gCloudHasPendingManualCode = TRUE;
	Cloud__SetWide(gCloudSignInStatus, _countof(gCloudSignInStatus), L"Checking code...");
	gCloudSignInError[0] = 0;
	LeaveCriticalSection(&gCloudLock);
}

// ---------------------------------------------------------------------------
// Account info (quota), sign-out and detached cancel helpers
// ---------------------------------------------------------------------------

static DWORD WINAPI Cloud__MeThreadProc(LPVOID Parameter)
{
	(void)Parameter;
	WCHAR Token[512] = { 0 };
	if (Cloud__EnsureAccessToken(Token, _countof(Token)))
	{
		CloudHttpResponse Response = { 0 };
		if (Cloud__HttpRequest(L"GET", L"/api/desktop/me", Token, NULL, NULL, 0, &Response) && Response.status == 200 && Response.body)
		{
			long long Used = 0, Limit = 0, Count = 0, VideoLimit = 0;
			Cloud__JsonGetInt64(Response.body, "\"used_bytes\"", &Used);
			Cloud__JsonGetInt64(Response.body, "\"limit_bytes\"", &Limit);
			Cloud__JsonGetInt64(Response.body, "\"video_count\"", &Count);
			Cloud__JsonGetInt64(Response.body, "\"video_limit\"", &VideoLimit);
			WCHAR Email[256] = { 0 };
			Cloud__JsonGetString(Response.body, "\"email\"", Email, _countof(Email));
			if (Used < 0) Used = 0;
			if (Count < 0) Count = 0;
			WCHAR Quota[192] = { 0 };
			if (Limit > 0 && VideoLimit > 0)
			{
				unsigned long long GB = 1024ULL * 1024ULL * 1024ULL;
				unsigned long long UsedTenths = ((unsigned long long)Used * 10ULL + GB / 2ULL) / GB;
				unsigned long long LimitGB = ((unsigned long long)Limit + GB / 2ULL) / GB;
				if (LimitGB == 0) LimitGB = 1;
				_snwprintf_s(Quota, _countof(Quota), _TRUNCATE, L"%lld of %lld videos, %llu.%llu GB of %llu GB used",
					Count, VideoLimit, UsedTenths / 10ULL, UsedTenths % 10ULL, LimitGB);
			}
			EnterCriticalSection(&gCloudLock);
			if (gCloudHasSession)
			{
				if (Email[0]) Cloud__SetWide(gCloudAccountEmail, _countof(gCloudAccountEmail), Email);
				Cloud__SetWide(gCloudQuotaLine, _countof(gCloudQuotaLine), Quota);
			}
			LeaveCriticalSection(&gCloudLock);
		}
		Cloud__HttpFree(&Response);
	}
	SecureZeroMemory(Token, sizeof(Token));
	InterlockedExchange(&gCloudMeActive, 0);
	return 0;
}

// Starts a short account-info fetch if one is not already running. Retries at
// most every 15 seconds while the cloud dialog is open; dirty forces a fetch.
static void Cloud__TriggerAccountRefresh(BOOL Force)
{
	if (!gCloudLockReady) return;
	BOOL SignedIn = FALSE;
	EnterCriticalSection(&gCloudLock);
	SignedIn = gCloudHasSession;
	LeaveCriticalSection(&gCloudLock);
	if (!SignedIn) return;
	if (InterlockedCompareExchange(&gCloudMeActive, 0, 0) != 0) return;
	ULONGLONG Now = GetTickCount64();
	BOOL Dirty = InterlockedCompareExchange(&gCloudMeDirty, 0, 0) != 0;
	if (!Force && !Dirty && gCloudMeAttemptTick != 0 && Now - gCloudMeAttemptTick < 15000ULL) return;
	if (InterlockedCompareExchange(&gCloudMeActive, 1, 0) != 0) return;
	gCloudMeAttemptTick = Now;
	InterlockedExchange(&gCloudMeDirty, 0);
	if (gCloudMeThread)
	{
		if (WaitForSingleObject(gCloudMeThread, 1000) == WAIT_OBJECT_0)
		{
			CloseHandle(gCloudMeThread);
			gCloudMeThread = NULL;
		}
		else
		{
			// Previous info thread is still blocked in a request; try later.
			InterlockedExchange(&gCloudMeActive, 0);
			return;
		}
	}
	HANDLE Thread = CreateThread(NULL, 0, Cloud__MeThreadProc, NULL, 0, NULL);
	if (!Thread)
	{
		InterlockedExchange(&gCloudMeActive, 0);
		return;
	}
	gCloudMeThread = Thread;
}

typedef struct
{
	WCHAR access[512];
	WCHAR refresh[512];
	WCHAR cancelVideoId[64];
	BOOL accessValid;
} CloudSignOutContext;

static DWORD WINAPI Cloud__SignOutThreadProc(LPVOID Parameter)
{
	CloudSignOutContext* Context = (CloudSignOutContext*)Parameter;
	WCHAR Access[512] = { 0 };
	Cloud__SetWide(Access, _countof(Access), Context->access);
	BOOL AccessValid = Context->accessValid;
	if ((!AccessValid || !Access[0]) && Context->refresh[0])
	{
		// Refresh only to obtain an access token for revoke/cancel; the rotated
		// tokens are deliberately not stored because the user signed out.
		char Body[1024];
		_snprintf_s(Body, _countof(Body), _TRUNCATE, "{\"refresh_token\":\"%ls\"}", Context->refresh);
		CloudHttpResponse RefreshResponse = { 0 };
		if (Cloud__HttpRequest(L"POST", L"/api/desktop/auth/refresh", NULL, L"application/json", Body, (DWORD)strlen(Body), &RefreshResponse) &&
			RefreshResponse.status == 200 && RefreshResponse.body)
		{
			Cloud__JsonGetString(RefreshResponse.body, "\"access_token\"", Access, _countof(Access));
		}
		Cloud__HttpFree(&RefreshResponse);
		SecureZeroMemory(Body, sizeof(Body));
	}
	if (Access[0])
	{
		if (Context->cancelVideoId[0])
		{
			WCHAR Path[160];
			_snwprintf_s(Path, _countof(Path), _TRUNCATE, L"/api/desktop/uploads/%ls/cancel", Context->cancelVideoId);
			CloudHttpResponse CancelResponse = { 0 };
			Cloud__HttpRequest(L"POST", Path, Access, NULL, NULL, 0, &CancelResponse);
			Cloud__HttpFree(&CancelResponse);
		}
		CloudHttpResponse RevokeResponse = { 0 };
		Cloud__HttpRequest(L"POST", L"/api/desktop/auth/revoke", Access, NULL, NULL, 0, &RevokeResponse);
		Cloud__HttpFree(&RevokeResponse);
	}
	SecureZeroMemory(Access, sizeof(Access));
	SecureZeroMemory(Context->access, sizeof(Context->access));
	SecureZeroMemory(Context->refresh, sizeof(Context->refresh));
	HeapFree(GetProcessHeap(), 0, Context);
	InterlockedExchange(&gCloudSignOutActive, 0);
	return 0;
}

static void Cloud__StartSignOutThread(CloudSignOutContext* Context)
{
	InterlockedExchange(&gCloudSignOutActive, 1);
	if (gCloudSignOutThread)
	{
		if (WaitForSingleObject(gCloudSignOutThread, 1000) == WAIT_OBJECT_0)
		{
			CloseHandle(gCloudSignOutThread);
			gCloudSignOutThread = NULL;
		}
		else
		{
			// A previous sign-out request is still in flight; local sign-out
			// already happened, so skip the extra network call.
			SecureZeroMemory(Context->access, sizeof(Context->access));
			SecureZeroMemory(Context->refresh, sizeof(Context->refresh));
			HeapFree(GetProcessHeap(), 0, Context);
			InterlockedExchange(&gCloudSignOutActive, 0);
			return;
		}
	}
	HANDLE Thread = CreateThread(NULL, 0, Cloud__SignOutThreadProc, Context, 0, NULL);
	if (!Thread)
	{
		SecureZeroMemory(Context->access, sizeof(Context->access));
		SecureZeroMemory(Context->refresh, sizeof(Context->refresh));
		HeapFree(GetProcessHeap(), 0, Context);
		InterlockedExchange(&gCloudSignOutActive, 0);
		return;
	}
	gCloudSignOutThread = Thread;
}

typedef struct
{
	WCHAR videoId[64];
} CloudCancelContext;

static DWORD WINAPI Cloud__CancelThreadProc(LPVOID Parameter)
{
	CloudCancelContext* Context = (CloudCancelContext*)Parameter;
	Cloud__CancelRemoteUpload(Context->videoId);
	InterlockedExchange(&gCloudMeDirty, 1);
	HeapFree(GetProcessHeap(), 0, Context);
	return 0;
}

// Best-effort remote cleanup for a discarded paused/failed upload. Runs off
// the UI thread so a slow or missing connection never freezes the window.
static void Cloud__SpawnCancelThread(LPCWSTR VideoId)
{
	if (!VideoId || !VideoId[0]) return;
	CloudCancelContext* Context = (CloudCancelContext*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(CloudCancelContext));
	if (!Context) return;
	Cloud__SetWide(Context->videoId, _countof(Context->videoId), VideoId);
	if (gCloudCancelThread)
	{
		if (WaitForSingleObject(gCloudCancelThread, 1000) == WAIT_OBJECT_0)
		{
			CloseHandle(gCloudCancelThread);
			gCloudCancelThread = NULL;
		}
		else
		{
			// Previous cleanup still in flight; the server also expires
			// abandoned uploads after 48 hours.
			HeapFree(GetProcessHeap(), 0, Context);
			return;
		}
	}
	HANDLE Thread = CreateThread(NULL, 0, Cloud__CancelThreadProc, Context, 0, NULL);
	if (!Thread)
	{
		HeapFree(GetProcessHeap(), 0, Context);
		return;
	}
	gCloudCancelThread = Thread;
}

// ---------------------------------------------------------------------------
// Upload worker
// ---------------------------------------------------------------------------

static void Cloud__FormatUploadStatusLocked(int DoneParts, int TotalParts, int CurrentPart)
{
	gCloudPartsDone = DoneParts;
	gCloudTotalParts = TotalParts;
	if (TotalParts <= 0)
	{
		Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Starting upload...");
		return;
	}
	int Percent = (int)((UINT64)DoneParts * 100ULL / (UINT64)TotalParts);
	if (CurrentPart > 0)
	{
		_snwprintf_s(gCloudUploadStatus, _countof(gCloudUploadStatus), _TRUNCATE,
			L"Uploading %d%% (part %d of %d)", Percent, CurrentPart, TotalParts);
	}
	else
	{
		_snwprintf_s(gCloudUploadStatus, _countof(gCloudUploadStatus), _TRUNCATE,
			L"Uploading %d%% (%d of %d parts)", Percent, DoneParts, TotalParts);
	}
}

// Sleeps in short slices so cancel/pause/exit reacts quickly.
static void Cloud__SleepInterruptible(DWORD Ms)
{
	ULONGLONG Start = GetTickCount64();
	while ((GetTickCount64() - Start) < (ULONGLONG)Ms)
	{
		if (InterlockedCompareExchange(&gCloudCancelRequested, 0, 0) != 0) return;
		if (InterlockedCompareExchange(&gCloudPauseRequested, 0, 0) != 0) return;
		Sleep(100);
	}
}

// Marks which part numbers (1..TotalParts) the server already has.
static void Cloud__ParseUploadedParts(const char* Json, BYTE* HavePart, int TotalParts)
{
	for (int I = 0; I <= TotalParts; I++) HavePart[I] = 0;
	const char* P = Cloud__JsonValue(Json, "\"uploaded_parts\"");
	if (!P || *P != '[') return;
	P++;
	while (*P && *P != ']')
	{
		while (*P == ' ' || *P == '\r' || *P == '\n' || *P == '\t' || *P == ',') P++;
		if (*P == ']' || *P == 0) break;
		if (*P < '0' || *P > '9') break;
		long Value = 0;
		while (*P >= '0' && *P <= '9')
		{
			Value = Value * 10 + (*P - '0');
			if (Value > 100000) Value = 100000;
			P++;
		}
		if (Value >= 1 && Value <= TotalParts) HavePart[Value] = 1;
	}
}

// Interprets a GET status / complete response body.
// Returns 1 ready (Share/Embed filled), 0 still processing, -1 processing
// failed (Err filled), -2 unexpected response (Err filled).
static int Cloud__InterpretStatusBody(const char* Body, WCHAR* Share, size_t ShareCap, WCHAR* Embed, size_t EmbedCap, WCHAR* Err, size_t ErrCap)
{
	WCHAR State[32] = { 0 };
	Cloud__JsonGetString(Body, "\"status\"", State, _countof(State));
	if (StrCmpW(State, L"ready") == 0)
	{
		Cloud__SetWide(Share, ShareCap, L"");
		Cloud__SetWide(Embed, EmbedCap, L"");
		Cloud__JsonGetString(Body, "\"playback_url\"", Share, ShareCap);
		Cloud__JsonGetString(Body, "\"embed_url\"", Embed, EmbedCap);
		if (Share[0] && Embed[0]) return 1;
		Cloud__SetWide(Err, ErrCap, L"The cloud service reported the video ready, but did not return its links. Resume to check again.");
		return -2;
	}
	if (StrCmpW(State, L"failed") == 0 || StrCmpW(State, L"rejected") == 0 || StrCmpW(State, L"deleting") == 0)
	{
		WCHAR FailureCode[64] = { 0 };
		Cloud__JsonGetString(Body, "\"error\"", FailureCode, _countof(FailureCode));
		if (StrCmpW(State, L"rejected") == 0)
		{
			Cloud__SetWide(Err, ErrCap, L"The recording is longer than the 60-minute limit and was not published. Delete the cloud copy, then try a shorter recording.");
		}
		else if (StrCmpW(FailureCode, L"upload_expired") == 0)
		{
			Cloud__SetWide(Err, ErrCap, L"This upload expired before it finished (upload sessions last 48 hours). Delete the cloud copy, then start a new upload.");
		}
		else if (StrCmpW(State, L"deleting") == 0)
		{
			Cloud__SetWide(Err, ErrCap, L"This upload was cancelled or deleted on the cloud service. Start a new upload.");
		}
		else
		{
			Cloud__SetWide(Err, ErrCap, L"The cloud service could not make a web copy of this recording. The local file was not changed.");
		}
		return -1;
	}
	if (StrCmpW(State, L"processing") == 0 || StrCmpW(State, L"uploading") == 0) return 0;
	Cloud__SetWide(Err, ErrCap, L"The cloud service returned an unexpected upload status. Resume to check again.");
	return -2;
}

static void Cloud__EnterCancelledState(void);

static void Cloud__FailUploadJob(LPCWSTR Error, BOOL ProcessingStage, BOOL ForgetRemote)
{
	if (InterlockedCompareExchange(&gCloudCancelRequested, 0, 0) != 0)
	{
		// A cancel-and-exit or Cancel click arrived while a request was in
		// flight; the job is cancelled, not failed, and must not leave state.
		Cloud__EnterCancelledState();
		return;
	}
	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(gCloudUploadError, _countof(gCloudUploadError), Error);
	Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"");
	if (ProcessingStage)
	{
		gCloudUploadState = CLOUD_UPLOAD_FAILED_PROCESSING;
		Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"failed_processing");
	}
	else
	{
		gCloudUploadState = CLOUD_UPLOAD_FAILED;
		Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"failed");
	}
	if (ForgetRemote)
	{
		gCloudVideoId[0] = 0;
		gCloudJobPhase[0] = 0;
	}
	if (gCloudVideoId[0] && gCloudJobPhase[0])
	{
		Cloud__SaveStateLocked();
	}
	else
	{
		Cloud__DeleteStateFile();
		if (!ProcessingStage) gCloudJobPhase[0] = 0;
	}
	LeaveCriticalSection(&gCloudLock);
	InterlockedExchange(&gCloudMeDirty, 1);
	Cloud__NotifySummary();
}

// Call with gCloudLock held.
static void Cloud__MarkReadyLocked(LPCWSTR ShareUrl, LPCWSTR EmbedUrl)
{
	Cloud__SetWide(gCloudShareUrl, _countof(gCloudShareUrl), ShareUrl);
	Cloud__SetWide(gCloudEmbedUrl, _countof(gCloudEmbedUrl), EmbedUrl);
	_snwprintf_s(gCloudEmbedCode, _countof(gCloudEmbedCode), _TRUNCATE,
		L"<iframe src=\"%ls\" style=\"width:100%%;aspect-ratio:16/9;border:0\" allow=\"autoplay; encrypted-media; picture-in-picture; fullscreen\" allowfullscreen></iframe>", EmbedUrl);
	Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Ready to share.");
	gCloudUploadError[0] = 0;
	gCloudUploadState = CLOUD_UPLOAD_READY;
	gCloudJobPhase[0] = 0;
	Cloud__DeleteStateFile();
	Cloud__AddHistoryLocked();
}

static void Cloud__EnterCancelledState(void)
{
	EnterCriticalSection(&gCloudLock);
	gCloudUploadState = CLOUD_UPLOAD_CANCELLED;
	gCloudUploadStatus[0] = 0;
	gCloudUploadError[0] = 0;
	gCloudVideoId[0] = 0;
	gCloudJobPhase[0] = 0;
	gCloudShareUrl[0] = 0;
	gCloudEmbedUrl[0] = 0;
	gCloudEmbedCode[0] = 0;
	gCloudPartsDone = 0;
	gCloudTotalParts = 0;
	gCloudConflictVideoId[0] = 0;
	Cloud__DeleteStateFile();
	LeaveCriticalSection(&gCloudLock);
	InterlockedExchange(&gCloudMeDirty, 1);
	Cloud__NotifySummary();
}

// Forward-declare the cancel API used by both the worker and the discard action.
static BOOL Cloud__CancelRemoteUpload(LPCWSTR VideoId);

static DWORD WINAPI Cloud__UploadThreadProc(LPVOID Parameter)
{
	(void)Parameter;
	WCHAR Token[512] = { 0 };
	WCHAR VideoId[64] = { 0 };
	WCHAR Title[160] = { 0 };
	WCHAR Description[2048] = { 0 };
	WCHAR Path[MAX_PATH] = { 0 };
	BOOL IsPublic = FALSE, AllowDownload = FALSE;
	UINT64 SizeBytes = 0, DurationMs = 0, LastWrite = 0;
	DWORD Width = 0, Height = 0;
	HANDLE File = INVALID_HANDLE_VALUE;
	BYTE* PartBuffer = NULL;
	BYTE* HavePart = NULL;
	int TotalParts = 0;
	int DoneParts = 0;
	char* CreateBody = NULL;
	CloudHttpResponse Response = { 0 };

	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(VideoId, _countof(VideoId), gCloudVideoId);
	Cloud__SetWide(Title, _countof(Title), gCloudJobTitle);
	Cloud__SetWide(Description, _countof(Description), gCloudJobDescription);
	Cloud__SetWide(Path, _countof(Path), gCloudJobPath);
	IsPublic = gCloudJobPublic;
	AllowDownload = gCloudJobAllowDownload;
	SizeBytes = gCloudJobSizeBytes;
	DurationMs = gCloudJobDurationMs;
	Width = gCloudJobWidth;
	Height = gCloudJobHeight;
	LastWrite = gCloudJobLastWriteTime;
	gCloudUploadError[0] = 0;
	gCloudShareUrl[0] = 0;
	gCloudEmbedUrl[0] = 0;
	gCloudEmbedCode[0] = 0;
	gCloudConflictVideoId[0] = 0;
	Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), VideoId[0] ? L"Resuming upload..." : L"Starting upload...");
	Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"uploading");
	Cloud__SaveStateLocked();
	LeaveCriticalSection(&gCloudLock);
	Cloud__NotifySummary();

	if (!Cloud__EnsureAccessToken(Token, _countof(Token)))
	{
		Cloud__FailUploadJob(L"Your sign-in has expired or the cloud service could not be reached. Check your connection, then resume the upload; if needed, sign in again.", FALSE, FALSE);
		goto done;
	}

	// Verify the recording file is still exactly the same file that was chosen.
	{
		UINT64 CurSize = 0, CurMtime = 0;
		if (!Cloud__GetFileInfo(Path, &CurSize, &CurMtime) || CurSize != SizeBytes || CurMtime != LastWrite)
		{
			Cloud__FailUploadJob(L"The recording file could not be found or has changed since the upload started. Discard this upload and start a new one.", FALSE, FALSE);
			goto done;
		}
	}
	File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
		FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		Cloud__FailUploadJob(L"Could not open the recording file. It may have been moved or deleted.", FALSE, FALSE);
		goto done;
	}
	PartBuffer = (BYTE*)HeapAlloc(GetProcessHeap(), 0, CLOUD_PART_SIZE);
	if (!PartBuffer)
	{
		Cloud__FailUploadJob(L"Not enough memory to upload.", FALSE, FALSE);
		goto done;
	}

#define CLOUD_CHECK_STOP() do { \
	if (InterlockedCompareExchange(&gCloudCancelRequested, 0, 0) != 0) goto cancelled; \
	if (InterlockedCompareExchange(&gCloudPauseRequested, 0, 0) != 0) goto paused; \
} while (0)

	if (VideoId[0] == 0)
	{
		// Fresh upload: build create-upload JSON.
		CreateBody = (char*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, 16384);
		if (!CreateBody)
		{
			Cloud__FailUploadJob(L"Not enough memory to upload.", FALSE, FALSE);
			goto done;
		}
		size_t Pos = 0;
		#define CLOUD_APPEND_LIT(s) do { size_t _n = strlen(s); if (Pos + _n < 16384) { CopyMemory(CreateBody + Pos, (s), _n); Pos += _n; } } while (0)
		#define CLOUD_APPEND_JSON_TEXT(text) do { \
			CLOUD_APPEND_LIT("\""); \
			char* _u = NULL; DWORD _ul = 0; \
			if (Cloud__WideToUtf8Alloc((text), &_u, &_ul)) { \
				for (DWORD _i = 0; _i < _ul && Pos + 8 < 16384; _i++) { \
					unsigned char _c = (unsigned char)_u[_i]; \
					if (_c == '"' || _c == '\\') { CreateBody[Pos++] = '\\'; CreateBody[Pos++] = (char)_c; } \
					else if (_c == '\n') { CreateBody[Pos++] = '\\'; CreateBody[Pos++] = 'n'; } \
					else if (_c == '\r') { CreateBody[Pos++] = '\\'; CreateBody[Pos++] = 'r'; } \
					else if (_c == '\t') { CreateBody[Pos++] = '\\'; CreateBody[Pos++] = 't'; } \
					else if (_c < 0x20) { Pos += (size_t)_snprintf_s(CreateBody + Pos, 16384 - Pos, _TRUNCATE, "\\u%04x", _c); } \
					else CreateBody[Pos++] = (char)_c; \
				} \
				HeapFree(GetProcessHeap(), 0, _u); \
			} \
			CLOUD_APPEND_LIT("\""); \
		} while (0)
		CLOUD_APPEND_LIT("{\"title\":");
		CLOUD_APPEND_JSON_TEXT(Title);
		CLOUD_APPEND_LIT(",\"description\":");
		CLOUD_APPEND_JSON_TEXT(Description);
		Pos += (size_t)_snprintf_s(CreateBody + Pos, 16384 - Pos, _TRUNCATE,
			",\"size_bytes\":%llu,\"duration_ms\":%llu,\"width\":%u,\"height\":%u,\"visibility\":\"%ls\",\"allow_download\":%ls}",
			(unsigned long long)SizeBytes, (unsigned long long)DurationMs, (unsigned)Width, (unsigned)Height,
			IsPublic ? L"public" : L"unlisted", AllowDownload ? L"true" : L"false");
		#undef CLOUD_APPEND_JSON_TEXT
		#undef CLOUD_APPEND_LIT

		BOOL Created = FALSE;
		for (int Attempt = 0; Attempt < 3 && !Created; Attempt++)
		{
			CLOUD_CHECK_STOP();
			ZeroMemory(&Response, sizeof(Response));
			if (!Cloud__HttpRequest(L"POST", L"/api/desktop/uploads", Token, L"application/json", CreateBody, (DWORD)Pos, &Response))
			{
				Cloud__HttpFree(&Response);
				if (Attempt < 2) { Cloud__SleepInterruptible(2000); CLOUD_CHECK_STOP(); continue; }
				Cloud__FailUploadJob(L"Could not reach the cloud service. Check your internet connection and try again.", FALSE, FALSE);
				goto done;
			}
			if (Response.status == 401)
			{
				Cloud__HttpFree(&Response);
				if (Cloud__EnsureAccessToken(Token, _countof(Token)) && Attempt < 2) continue;
				Cloud__FailUploadJob(L"Your sign-in has expired or the cloud service could not be reached. Check your connection, then try again; if needed, sign in again.", FALSE, FALSE);
				goto done;
			}
			if (Response.status == 201 && Response.body)
			{
				long long Total = 0;
				Cloud__JsonGetString(Response.body, "\"video_id\"", VideoId, _countof(VideoId));
				Cloud__JsonGetInt64(Response.body, "\"total_parts\"", &Total);
				Cloud__HttpFree(&Response);
				if (!VideoId[0] || Total <= 0 || Total > CLOUD_MAX_PARTS)
				{
					Cloud__FailUploadJob(L"The cloud service returned an unexpected response. Try again.", FALSE, FALSE);
					goto done;
				}
				TotalParts = (int)Total;
				HavePart = (BYTE*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)TotalParts + 1);
				if (!HavePart)
				{
					Cloud__FailUploadJob(L"Not enough memory to upload.", FALSE, FALSE);
					goto done;
				}
				DoneParts = 0;
				EnterCriticalSection(&gCloudLock);
				Cloud__SetWide(gCloudVideoId, _countof(gCloudVideoId), VideoId);
				gCloudUploadState = CLOUD_UPLOAD_UPLOADING;
				Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"uploading");
				Cloud__FormatUploadStatusLocked(0, TotalParts, 0);
				Cloud__SaveStateLocked();
				LeaveCriticalSection(&gCloudLock);
				Cloud__NotifySummary();
				Created = TRUE;
				goto upload_parts;
			}
			if (Response.status == 409 && Response.body && strstr(Response.body, "active_upload_exists"))
			{
				WCHAR OtherId[64] = { 0 };
				Cloud__JsonGetString(Response.body, "\"video_id\"", OtherId, _countof(OtherId));
				Cloud__HttpFree(&Response);
				if (!OtherId[0])
				{
					Cloud__FailUploadJob(L"Another upload is already in progress for this account. Wait for it to finish, then try again.", FALSE, FALSE);
					goto done;
				}
				// Look at the active upload: adopt it only when it matches this
				// recording and its metadata; otherwise explain and let the user
				// cancel the other upload from the dialog.
				WCHAR StatusPath[160];
				_snwprintf_s(StatusPath, _countof(StatusPath), _TRUNCATE, L"/api/desktop/uploads/%ls", OtherId);
				CloudHttpResponse Other = { 0 };
				BOOL Match = FALSE;
				if (Cloud__HttpRequest(L"GET", StatusPath, Token, NULL, NULL, 0, &Other) && Other.status == 200 && Other.body)
				{
					long long SrvSize = 0, SrvParts = 0;
					WCHAR SrvTitle[160] = { 0 }, SrvDesc[2048] = { 0 };
					Cloud__JsonGetInt64(Other.body, "\"size_bytes\"", &SrvSize);
					Cloud__JsonGetInt64(Other.body, "\"total_parts\"", &SrvParts);
					Cloud__JsonGetString(Other.body, "\"title\"", SrvTitle, _countof(SrvTitle));
					Cloud__JsonGetString(Other.body, "\"description\"", SrvDesc, _countof(SrvDesc));
					if (SrvSize == (long long)SizeBytes && SrvParts > 0 && SrvParts <= CLOUD_MAX_PARTS &&
						wcscmp(SrvTitle, Title) == 0 && wcscmp(SrvDesc, Description) == 0)
					{
						Match = TRUE;
					}
				}
				Cloud__HttpFree(&Other);
				if (Match)
				{
					Cloud__SetWide(VideoId, _countof(VideoId), OtherId);
					goto resume_existing;
				}
				EnterCriticalSection(&gCloudLock);
				Cloud__SetWide(gCloudConflictVideoId, _countof(gCloudConflictVideoId), OtherId);
				LeaveCriticalSection(&gCloudLock);
				Cloud__FailUploadJob(L"Another upload is already in progress for this account. It may be unfinished from another device or an earlier session. Click Cancel other upload to remove it, then upload again.", FALSE, FALSE);
				goto done;
			}
			if (Response.status >= 500 && Attempt < 2)
			{
				Cloud__HttpFree(&Response);
				Cloud__SleepInterruptible(2000);
				CLOUD_CHECK_STOP();
				continue;
			}
			{
				WCHAR ErrorText[512] = { 0 };
				Cloud__HttpErrorMessage(&Response, ErrorText, _countof(ErrorText));
				Cloud__HttpFree(&Response);
				Cloud__FailUploadJob(ErrorText[0] ? ErrorText : L"The cloud service could not start the upload. Try again.", FALSE, FALSE);
				goto done;
			}
		}
		if (!Created) goto done;
	}

resume_existing:
	// Re-sync against the server: it tells us which parts it already has and
	// whether the upload is uploading, processing or already finished.
	{
		BOOL GotStatus = FALSE;
		for (int Attempt = 0; Attempt < 4 && !GotStatus; Attempt++)
		{
			CLOUD_CHECK_STOP();
			ZeroMemory(&Response, sizeof(Response));
			WCHAR StatusPath[160];
			_snwprintf_s(StatusPath, _countof(StatusPath), _TRUNCATE, L"/api/desktop/uploads/%ls", VideoId);
			if (!Cloud__HttpRequest(L"GET", StatusPath, Token, NULL, NULL, 0, &Response))
			{
				Cloud__HttpFree(&Response);
				if (Attempt < 3) { Cloud__SleepInterruptible(2000); continue; }
				Cloud__FailUploadJob(L"Could not reach the cloud service. Check your internet connection, then resume the upload.", FALSE, FALSE);
				goto done;
			}
			if (Response.status == 401)
			{
				Cloud__HttpFree(&Response);
				if (Cloud__EnsureAccessToken(Token, _countof(Token)) && Attempt < 3) continue;
				Cloud__FailUploadJob(L"Your sign-in has expired or the cloud service could not be reached. Check your connection, then resume the upload; if needed, sign in again.", FALSE, FALSE);
				goto done;
			}
			if (Response.status == 404)
			{
				Cloud__HttpFree(&Response);
				Cloud__FailUploadJob(L"This upload is no longer on the cloud service. Start a new upload instead.", FALSE, TRUE);
				goto done;
			}
			if (Response.status == 200 && Response.body) { GotStatus = TRUE; break; }
			if (Response.status >= 500 && Attempt < 3)
			{
				Cloud__HttpFree(&Response);
				Cloud__SleepInterruptible(2000);
				continue;
			}
			{
				WCHAR ErrorText[512] = { 0 };
				Cloud__HttpErrorMessage(&Response, ErrorText, _countof(ErrorText));
				Cloud__HttpFree(&Response);
				Cloud__FailUploadJob(ErrorText[0] ? ErrorText : L"The cloud service returned an error while checking the upload.", FALSE, FALSE);
				goto done;
			}
		}
		if (!GotStatus)
		{
			Cloud__FailUploadJob(L"The cloud service returned an error while checking the upload.", FALSE, FALSE);
			goto done;
		}
		WCHAR StateStr[32] = { 0 };
		Cloud__JsonGetString(Response.body, "\"status\"", StateStr, _countof(StateStr));
		if (StrCmpW(StateStr, L"ready") == 0 || StrCmpW(StateStr, L"processing") == 0)
		{
			if (StrCmpW(StateStr, L"ready") == 0)
			{
				WCHAR Share[512] = { 0 }, Embed[512] = { 0 }, Err[512] = { 0 };
				long long SrvParts = 0;
				Cloud__JsonGetInt64(Response.body, "\"total_parts\"", &SrvParts);
				int Result = Cloud__InterpretStatusBody(Response.body, Share, _countof(Share), Embed, _countof(Embed), Err, _countof(Err));
				Cloud__HttpFree(&Response);
				if (Result == 1)
				{
					EnterCriticalSection(&gCloudLock);
					if (SrvParts > 0 && SrvParts <= CLOUD_MAX_PARTS) { gCloudTotalParts = (int)SrvParts; gCloudPartsDone = (int)SrvParts; }
					Cloud__MarkReadyLocked(Share, Embed);
					LeaveCriticalSection(&gCloudLock);
					InterlockedExchange(&gCloudMeDirty, 1);
					Cloud__NotifySummary();
				}
				else
				{
					Cloud__FailUploadJob(Err[0] ? Err : L"The cloud service returned an unexpected response.", FALSE, FALSE);
				}
				goto done;
			}
			long long SrvParts = 0;
			Cloud__JsonGetInt64(Response.body, "\"total_parts\"", &SrvParts);
			Cloud__HttpFree(&Response);
			EnterCriticalSection(&gCloudLock);
			gCloudUploadState = CLOUD_UPLOAD_PROCESSING;
			Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"processing");
			Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Making the web copy...");
			if (SrvParts > 0 && SrvParts <= CLOUD_MAX_PARTS) { gCloudTotalParts = (int)SrvParts; gCloudPartsDone = (int)SrvParts; }
			Cloud__SaveStateLocked();
			LeaveCriticalSection(&gCloudLock);
			Cloud__NotifySummary();
			goto poll;
		}
		if (StrCmpW(StateStr, L"failed") == 0 || StrCmpW(StateStr, L"rejected") == 0 || StrCmpW(StateStr, L"deleting") == 0)
		{
			WCHAR Err[512] = { 0 }, Dummy1[8] = { 0 }, Dummy2[8] = { 0 };
			Cloud__InterpretStatusBody(Response.body, Dummy1, _countof(Dummy1), Dummy2, _countof(Dummy2), Err, _countof(Err));
			Cloud__HttpFree(&Response);
			Cloud__FailUploadJob(Err[0] ? Err : L"The cloud service could not make a web copy of this recording. The local file was not changed.", TRUE, FALSE);
			goto done;
		}
		if (StrCmpW(StateStr, L"uploading") != 0)
		{
			Cloud__HttpFree(&Response);
			Cloud__FailUploadJob(L"The cloud service returned an unexpected upload status. Resume to check again.", FALSE, FALSE);
			goto done;
		}
		{
			long long SrvSize = 0, SrvTotal = 0;
			Cloud__JsonGetInt64(Response.body, "\"size_bytes\"", &SrvSize);
			Cloud__JsonGetInt64(Response.body, "\"total_parts\"", &SrvTotal);
			if (SrvSize != (long long)SizeBytes || SrvTotal <= 0 || SrvTotal > CLOUD_MAX_PARTS)
			{
				Cloud__HttpFree(&Response);
				Cloud__FailUploadJob(L"This upload on the cloud service does not match the local recording. Discard it and start a new upload.", FALSE, FALSE);
				goto done;
			}
			TotalParts = (int)SrvTotal;
			HavePart = (BYTE*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, (SIZE_T)TotalParts + 1);
			if (!HavePart)
			{
				Cloud__HttpFree(&Response);
				Cloud__FailUploadJob(L"Not enough memory to upload.", FALSE, FALSE);
				goto done;
			}
			Cloud__ParseUploadedParts(Response.body, HavePart, TotalParts);
			DoneParts = 0;
			for (int I = 1; I <= TotalParts; I++) if (HavePart[I]) DoneParts++;
			Cloud__HttpFree(&Response);
			EnterCriticalSection(&gCloudLock);
			gCloudUploadState = CLOUD_UPLOAD_UPLOADING;
			Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"uploading");
			Cloud__FormatUploadStatusLocked(DoneParts, TotalParts, 0);
			Cloud__SaveStateLocked();
			LeaveCriticalSection(&gCloudLock);
			Cloud__NotifySummary();
		}
	}

upload_parts:
	if (TotalParts <= 0 || HavePart == NULL)
	{
		Cloud__FailUploadJob(L"The upload could not be prepared. Try again.", FALSE, FALSE);
		goto done;
	}
	for (int Part = 1; Part <= TotalParts; Part++)
	{
		if (HavePart[Part]) continue;
		CLOUD_CHECK_STOP();
		UINT64 Offset = (UINT64)(Part - 1) * (UINT64)CLOUD_PART_SIZE;
		UINT64 Remaining = SizeBytes - Offset;
		DWORD PartLen = (DWORD)(Remaining < (UINT64)CLOUD_PART_SIZE ? Remaining : (UINT64)CLOUD_PART_SIZE);
		LARGE_INTEGER FilePos;
		FilePos.QuadPart = (LONGLONG)Offset;
		if (!SetFilePointerEx(File, FilePos, NULL, FILE_BEGIN))
		{
			Cloud__FailUploadJob(L"Could not read the recording file.", FALSE, FALSE);
			goto done;
		}
		DWORD Read = 0;
		if (!ReadFile(File, PartBuffer, PartLen, &Read, NULL) || Read != PartLen)
		{
			Cloud__FailUploadJob(L"Could not read the recording file. It may have changed during the upload.", FALSE, FALSE);
			goto done;
		}

		WCHAR PartPath[160];
		_snwprintf_s(PartPath, _countof(PartPath), _TRUNCATE, L"/api/desktop/uploads/%ls/parts/%d", VideoId, Part);
		BOOL PartOk = FALSE;
		for (int Attempt = 0; Attempt < 4 && !PartOk; Attempt++)
		{
			CLOUD_CHECK_STOP();
			CloudHttpResponse PartResponse = { 0 };
			if (!Cloud__HttpRequest(L"PUT", PartPath, Token, L"application/octet-stream", PartBuffer, PartLen, &PartResponse))
			{
				Cloud__HttpFree(&PartResponse);
				if (Attempt < 3) { Cloud__SleepInterruptible(1500); CLOUD_CHECK_STOP(); continue; }
				Cloud__FailUploadJob(L"Upload was interrupted. Check your internet connection, then resume the upload.", FALSE, FALSE);
				goto done;
			}
			if (PartResponse.status == 200)
			{
				PartOk = TRUE;
			}
			else if (PartResponse.status == 401)
			{
				Cloud__HttpFree(&PartResponse);
				if (Cloud__EnsureAccessToken(Token, _countof(Token)) && Attempt < 3) continue;
				Cloud__FailUploadJob(L"Your sign-in has expired or the cloud service could not be reached. Check your connection, then resume the upload; if needed, sign in again.", FALSE, FALSE);
				goto done;
			}
			else if ((PartResponse.status >= 500 || PartResponse.status == 429) && Attempt < 3)
			{
				Cloud__HttpFree(&PartResponse);
				Cloud__SleepInterruptible(1500);
				CLOUD_CHECK_STOP();
				continue;
			}
			else
			{
				WCHAR ErrorText[512] = { 0 };
				Cloud__HttpErrorMessage(&PartResponse, ErrorText, _countof(ErrorText));
				Cloud__HttpFree(&PartResponse);
				Cloud__FailUploadJob(ErrorText[0] ? ErrorText : L"The cloud service refused this part of the upload.", FALSE, FALSE);
				goto done;
			}
			Cloud__HttpFree(&PartResponse);
		}
		if (!PartOk) goto done;

		HavePart[Part] = 1;
		DoneParts++;
		EnterCriticalSection(&gCloudLock);
		gCloudUploadState = CLOUD_UPLOAD_UPLOADING;
		Cloud__FormatUploadStatusLocked(DoneParts, TotalParts, Part);
		Cloud__SaveStateLocked();
		LeaveCriticalSection(&gCloudLock);
		Cloud__NotifySummary();
	}

	CLOUD_CHECK_STOP();

	// Ask the server to complete the upload and start making the web copy.
	{
		WCHAR CompletePath[160];
		_snwprintf_s(CompletePath, _countof(CompletePath), _TRUNCATE, L"/api/desktop/uploads/%ls/complete", VideoId);
		BOOL Completed = FALSE;
		for (int Attempt = 0; Attempt < 3 && !Completed; Attempt++)
		{
			CLOUD_CHECK_STOP();
			ZeroMemory(&Response, sizeof(Response));
			if (!Cloud__HttpRequest(L"POST", CompletePath, Token, NULL, NULL, 0, &Response))
			{
				Cloud__HttpFree(&Response);
				if (Attempt < 2) { Cloud__SleepInterruptible(2000); continue; }
				Cloud__FailUploadJob(L"All parts were sent, but the cloud service could not be reached to start processing. Check your connection, then resume the upload.", FALSE, FALSE);
				goto done;
			}
			if (Response.status == 401)
			{
				Cloud__HttpFree(&Response);
				if (Cloud__EnsureAccessToken(Token, _countof(Token)) && Attempt < 2) continue;
				Cloud__FailUploadJob(L"Your sign-in has expired or the cloud service could not be reached. Check your connection, then resume the upload; if needed, sign in again.", FALSE, FALSE);
				goto done;
			}
			if (Response.status == 404)
			{
				Cloud__HttpFree(&Response);
				Cloud__FailUploadJob(L"This upload is no longer on the cloud service. Start a new upload instead.", FALSE, TRUE);
				goto done;
			}
			if ((Response.status == 200 || Response.status == 202) && Response.body)
			{
				WCHAR Share[512] = { 0 }, Embed[512] = { 0 }, Err[512] = { 0 };
				WCHAR StateStr[32] = { 0 };
				Cloud__JsonGetString(Response.body, "\"status\"", StateStr, _countof(StateStr));
				if (StrCmpW(StateStr, L"ready") == 0)
				{
					int Result = Cloud__InterpretStatusBody(Response.body, Share, _countof(Share), Embed, _countof(Embed), Err, _countof(Err));
					Cloud__HttpFree(&Response);
					if (Result == 1)
					{
						Completed = TRUE;
						EnterCriticalSection(&gCloudLock);
						gCloudPartsDone = TotalParts;
						Cloud__MarkReadyLocked(Share, Embed);
						LeaveCriticalSection(&gCloudLock);
						InterlockedExchange(&gCloudMeDirty, 1);
						Cloud__NotifySummary();
						goto done;
					}
					Cloud__FailUploadJob(Err[0] ? Err : L"The cloud service returned an unexpected response.", FALSE, FALSE);
					goto done;
				}
				if (StrCmpW(StateStr, L"failed") == 0 || StrCmpW(StateStr, L"rejected") == 0 || StrCmpW(StateStr, L"deleting") == 0)
				{
					Cloud__InterpretStatusBody(Response.body, Share, _countof(Share), Embed, _countof(Embed), Err, _countof(Err));
					Cloud__HttpFree(&Response);
					Cloud__FailUploadJob(Err[0] ? Err : L"The cloud service could not make a web copy of this recording. The local file was not changed.", TRUE, FALSE);
					goto done;
				}
				Cloud__HttpFree(&Response);
				Completed = TRUE;
				break;
			}
			if (Response.status >= 500 && Attempt < 2)
			{
				Cloud__HttpFree(&Response);
				Cloud__SleepInterruptible(2000);
				continue;
			}
			{
				WCHAR ErrorText[512] = { 0 };
				Cloud__HttpErrorMessage(&Response, ErrorText, _countof(ErrorText));
				Cloud__HttpFree(&Response);
				Cloud__FailUploadJob(ErrorText[0] ? ErrorText : L"The cloud service could not start processing after the upload.", FALSE, FALSE);
				goto done;
			}
		}
		if (!Completed)
		{
			Cloud__FailUploadJob(L"All parts were sent, but the cloud service could not be reached to start processing. Check your connection, then resume the upload.", FALSE, FALSE);
			goto done;
		}
	}

	EnterCriticalSection(&gCloudLock);
	gCloudUploadState = CLOUD_UPLOAD_PROCESSING;
	Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"processing");
	Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Making the web copy...");
	gCloudPartsDone = TotalParts;
	gCloudTotalParts = TotalParts;
	Cloud__SaveStateLocked();
	LeaveCriticalSection(&gCloudLock);
	Cloud__NotifySummary();

poll:
	{
		WCHAR StatusPath[160];
		_snwprintf_s(StatusPath, _countof(StatusPath), _TRUNCATE, L"/api/desktop/uploads/%ls", VideoId);
		ULONGLONG StartTick = GetTickCount64();
		BOOL Finished = FALSE;
		while (!Finished && (GetTickCount64() - StartTick) < 15ULL * 60ULL * 1000ULL)
		{
			CLOUD_CHECK_STOP();
			ZeroMemory(&Response, sizeof(Response));
			if (!Cloud__HttpRequest(L"GET", StatusPath, Token, NULL, NULL, 0, &Response))
			{
				Cloud__HttpFree(&Response);
				Cloud__SleepInterruptible(3000);
				continue;
			}
			if (Response.status == 401)
			{
				Cloud__HttpFree(&Response);
				if (Cloud__EnsureAccessToken(Token, _countof(Token))) continue;
				Cloud__FailUploadJob(L"Your sign-in has expired or the cloud service could not be reached. Check your connection, then resume the upload; if needed, sign in again.", FALSE, FALSE);
				goto done;
			}
			if (Response.status == 404)
			{
				Cloud__HttpFree(&Response);
				Cloud__FailUploadJob(L"This upload is no longer on the cloud service. Start a new upload instead.", FALSE, TRUE);
				goto done;
			}
			if (Response.status == 200 && Response.body)
			{
				WCHAR Share[512] = { 0 }, Embed[512] = { 0 }, Err[512] = { 0 };
				int Result = Cloud__InterpretStatusBody(Response.body, Share, _countof(Share), Embed, _countof(Embed), Err, _countof(Err));
				Cloud__HttpFree(&Response);
				if (Result == 1)
				{
					EnterCriticalSection(&gCloudLock);
					Cloud__MarkReadyLocked(Share, Embed);
					LeaveCriticalSection(&gCloudLock);
					InterlockedExchange(&gCloudMeDirty, 1);
					Cloud__NotifySummary();
					Finished = TRUE;
					goto done;
				}
				if (Result == -1)
				{
					Cloud__FailUploadJob(Err[0] ? Err : L"The cloud service could not make a web copy of this recording. The local file was not changed.", TRUE, FALSE);
					goto done;
				}
				if (Result == -2)
				{
					Cloud__FailUploadJob(Err[0] ? Err : L"The cloud service returned an unexpected upload status. Resume to check again.", FALSE, FALSE);
					goto done;
				}
			}
			else
			{
				Cloud__HttpFree(&Response);
			}
			Cloud__SleepInterruptible(3000);
		}
		if (!Finished)
		{
			Cloud__FailUploadJob(L"Timed out waiting for the web copy to finish. Resume the upload to check again.", FALSE, FALSE);
			goto done;
		}
	}

cancelled:
	Cloud__CancelRemoteUpload(VideoId);
	Cloud__EnterCancelledState();
	goto done;

paused:
	// Exit/logoff pause: keep the persisted state as it is and stop without
	// cancelling the remote upload.
	InterlockedExchange(&gCloudPauseRequested, 0);
	goto done;

done:
#undef CLOUD_CHECK_STOP
	if (CreateBody) HeapFree(GetProcessHeap(), 0, CreateBody);
	if (HavePart) HeapFree(GetProcessHeap(), 0, HavePart);
	if (PartBuffer) HeapFree(GetProcessHeap(), 0, PartBuffer);
	if (File != INVALID_HANDLE_VALUE) CloseHandle(File);
	SecureZeroMemory(Token, sizeof(Token));
	InterlockedExchange(&gCloudWorkerRunning, 0);
	Cloud__NotifySummary();
	return 0;
}

static BOOL Cloud__CancelRemoteUpload(LPCWSTR VideoId)
{
	if (VideoId == NULL || !VideoId[0]) return FALSE;
	WCHAR Token[512] = { 0 };
	BOOL GotToken = Cloud__EnsureAccessToken(Token, _countof(Token));
	if (!GotToken)
	{
		SecureZeroMemory(Token, sizeof(Token));
		return FALSE;
	}
	WCHAR Path[160];
	_snwprintf_s(Path, _countof(Path), _TRUNCATE, L"/api/desktop/uploads/%ls/cancel", VideoId);
	CloudHttpResponse Response = { 0 };
	BOOL Ok = FALSE;
	if (Cloud__HttpRequest(L"POST", Path, Token, NULL, NULL, 0, &Response))
	{
		Ok = Response.status == 200 || Response.status == 404;
	}
	Cloud__HttpFree(&Response);
	SecureZeroMemory(Token, sizeof(Token));
	return Ok;
}

// Best-effort cancel used on "Cancel upload and exit": only the in-memory
// access token is used, with short timeouts, so exiting is never blocked for long.
static BOOL Cloud__CancelRemoteUploadShort(LPCWSTR VideoId)
{
	if (VideoId == NULL || !VideoId[0]) return TRUE;
	WCHAR Token[512] = { 0 };
	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(Token, _countof(Token), gCloudAccessToken);
	LeaveCriticalSection(&gCloudLock);
	if (!Token[0]) { SecureZeroMemory(Token, sizeof(Token)); return FALSE; }
	WCHAR Path[160];
	_snwprintf_s(Path, _countof(Path), _TRUNCATE, L"/api/desktop/uploads/%ls/cancel", VideoId);
	CloudHttpResponse Response = { 0 };
	BOOL Ok = FALSE;
	if (Cloud__HttpRequestEx(L"POST", Path, Token, NULL, NULL, 0, TRUE, &Response))
	{
		Ok = Response.status == 200 || Response.status == 404;
	}
	Cloud__HttpFree(&Response);
	SecureZeroMemory(Token, sizeof(Token));
	return Ok;
}

// ---------------------------------------------------------------------------
// Small modal choice dialog (Resume/Discard, exit prompt, sign-out confirm)
// ---------------------------------------------------------------------------

typedef struct
{
	const int* ids;
	int count;
} CloudChoiceContext;

static void Cloud__SetDefaultButton(HWND Dialog, int DefaultId)
{
	static const int Buttons[] =
	{
		ID_CLOUD_UPLOAD, ID_CLOUD_CANCEL, ID_CLOUD_RESUME, ID_CLOUD_DISCARD,
		ID_CLOUD_COPY_LINK, ID_CLOUD_COPY_EMBED, ID_CLOUD_OPEN, ID_CLOUD_DELETE,
		ID_CLOUD_SIGNOUT, IDCANCEL,
	};
	for (int I = 0; I < (int)(sizeof(Buttons) / sizeof(Buttons[0])); I++)
	{
		HWND Control = GetDlgItem(Dialog, Buttons[I]);
		if (!Control) continue;
		SendMessageW(Control, BM_SETSTYLE, (WPARAM)(Buttons[I] == DefaultId ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON), TRUE);
	}
	SendMessageW(Dialog, DM_SETDEFID, (WPARAM)DefaultId, 0);
}

static INT_PTR CALLBACK Cloud__ChoiceDialogProc(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam)
{
	switch (Message)
	{
	case WM_INITDIALOG:
		SetWindowLongPtrW(Dialog, DWLP_USER, (LONG_PTR)LParam);
		return TRUE;
	case WM_COMMAND:
	{
		CloudChoiceContext* Context = (CloudChoiceContext*)GetWindowLongPtrW(Dialog, DWLP_USER);
		if (Context)
		{
			int Id = LOWORD(WParam);
			for (int I = 0; I < Context->count; I++)
			{
				if (Context->ids[I] == Id)
				{
					EndDialog(Dialog, Id);
					return TRUE;
				}
			}
		}
		return FALSE;
	}
	case WM_CLOSE:
		EndDialog(Dialog, 0);
		return TRUE;
	}
	return FALSE;
}

// Returns the chosen id, or 0 when the dialog is closed/cancelled.
static int Cloud__ChoiceDialog(HWND Owner, LPCWSTR Title, LPCWSTR Text, const WCHAR* const* Labels, const int* Ids, int Count, int DefaultIndex)
{
	if (Count < 1 || Count > 3) return 0;
	int Widths[3] = { 0, 0, 0 };
	int TotalWidth = 12;
	for (int I = 0; I < Count; I++)
	{
		int W = (int)wcslen(Labels[I]) * 7 + 22;
		if (W < 84) W = 84;
		Widths[I] = W;
		TotalWidth += W + (I > 0 ? 8 : 0);
	}
	int Cx = TotalWidth + 12;
	if (Cx < 260) Cx = 260;
	int Cy = 112;

	BYTE __declspec(align(4)) Data[4096];
	ZeroMemory(Data, sizeof(Data));
	BYTE* End = Data + sizeof(Data);
	BYTE* Ptr = Data;
	DLGTEMPLATE* Dialog = (DLGTEMPLATE*)Ptr;
	Ptr += sizeof(DLGTEMPLATE);
	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	*(WCHAR*)Ptr = 0; Ptr += sizeof(WCHAR);
	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	*(WCHAR*)Ptr = 0; Ptr += sizeof(WCHAR);
	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	{
		const WCHAR DialogTitle[] = L"CamStudio Cloud";
		CopyMemory(Ptr, DialogTitle, sizeof(DialogTitle));
		Ptr += sizeof(DialogTitle);
	}
	Ptr = Config__Align(Ptr, sizeof(WORD));
	*(WORD*)Ptr = 9; Ptr += sizeof(WORD);
	Ptr = Config__Align(Ptr, sizeof(WCHAR));
	{
		const WCHAR Font[] = L"Segoe UI";
		CopyMemory(Ptr, Font, sizeof(Font));
		Ptr += sizeof(Font);
	}
	(void)Title;
	char TextUtf8[8192] = { 0 };
	WideCharToMultiByte(CP_UTF8, 0, Text ? Text : L"", -1, TextUtf8, sizeof(TextUtf8), NULL, NULL);
	char LabelUtf8[3][256];
	ZeroMemory(LabelUtf8, sizeof(LabelUtf8));
	for (int I = 0; I < Count; I++)
	{
		WideCharToMultiByte(CP_UTF8, 0, Labels[I], -1, LabelUtf8[I], sizeof(LabelUtf8[I]), NULL, NULL);
	}
	int Items = 0;
	Ptr = Config__DoDialogItem(Ptr, TextUtf8, 100, CONTROL_STATIC, SS_LEFT | SS_NOPREFIX, 12, 12, Cx - 24, 62);
	Items++;
	int X = 12;
	int Y = 84;
	for (int I = 0; I < Count; I++)
	{
		DWORD Style = WS_TABSTOP | (I == DefaultIndex ? BS_DEFPUSHBUTTON : BS_PUSHBUTTON);
		Ptr = Config__DoDialogItem(Ptr, LabelUtf8[I], Ids[I], CONTROL_BUTTON, Style, X, Y, Widths[I], 14);
		Items++;
		X += Widths[I] + 8;
	}
	*Dialog = (DLGTEMPLATE)
	{
		.style = DS_SETFONT | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU,
		.dwExtendedStyle = WS_EX_APPWINDOW,
		.cdit = (WORD)Items,
		.cx = (short)Cx,
		.cy = (short)Cy,
	};
	Assert(Ptr <= End);
	CloudChoiceContext Context;
	Context.ids = Ids;
	Context.count = Count;
	return (int)DialogBoxIndirectParamW(GetModuleHandleW(NULL), (LPCDLGTEMPLATEW)Data, Owner, (DLGPROC)Cloud__ChoiceDialogProc, (LPARAM)&Context);
}

typedef struct
{
	BOOL signedIn;
	WCHAR email[256];
	WCHAR quotaLine[192];
	int uploadState;
	int partsDone;
	int totalParts;
	WCHAR uploadStatus[256];
	WCHAR uploadError[512];
	WCHAR videoId[64];
	WCHAR conflictVideoId[64];
	WCHAR jobTitle[160];
	WCHAR jobPath[MAX_PATH];
	UINT64 jobSizeBytes;
	UINT64 jobLastWriteTime;
	WCHAR shareUrl[512];
	WCHAR embedUrl[512];
	WCHAR embedCode[1024];
	BOOL signInActive;
	WCHAR signInStatus[256];
	WCHAR signInError[256];
} CloudDialogSnapshot;

static void Cloud__Snapshot(CloudDialogSnapshot* S)
{
	ZeroMemory(S, sizeof(*S));
	EnterCriticalSection(&gCloudLock);
	S->signedIn = gCloudHasSession;
	Cloud__SetWide(S->email, _countof(S->email), gCloudAccountEmail);
	Cloud__SetWide(S->quotaLine, _countof(S->quotaLine), gCloudQuotaLine);
	S->uploadState = gCloudUploadState;
	S->partsDone = gCloudPartsDone;
	S->totalParts = gCloudTotalParts;
	Cloud__SetWide(S->uploadStatus, _countof(S->uploadStatus), gCloudUploadStatus);
	Cloud__SetWide(S->uploadError, _countof(S->uploadError), gCloudUploadError);
	Cloud__SetWide(S->videoId, _countof(S->videoId), gCloudVideoId);
	Cloud__SetWide(S->conflictVideoId, _countof(S->conflictVideoId), gCloudConflictVideoId);
	Cloud__SetWide(S->jobTitle, _countof(S->jobTitle), gCloudJobTitle);
	Cloud__SetWide(S->jobPath, _countof(S->jobPath), gCloudJobPath);
	S->jobSizeBytes = gCloudJobSizeBytes;
	S->jobLastWriteTime = gCloudJobLastWriteTime;
	Cloud__SetWide(S->shareUrl, _countof(S->shareUrl), gCloudShareUrl);
	Cloud__SetWide(S->embedUrl, _countof(S->embedUrl), gCloudEmbedUrl);
	Cloud__SetWide(S->embedCode, _countof(S->embedCode), gCloudEmbedCode);
	S->signInActive = gCloudSignInActive != 0;
	Cloud__SetWide(S->signInStatus, _countof(S->signInStatus), gCloudSignInStatus);
	Cloud__SetWide(S->signInError, _countof(S->signInError), gCloudSignInError);
	LeaveCriticalSection(&gCloudLock);
}

// ---------------------------------------------------------------------------
// Job reset / prefill helpers
// ---------------------------------------------------------------------------

// Clears the current job and the state file. Call with gCloudLock held and no
// worker running.
static void Cloud__ClearJobFieldsLocked(void)
{
	gCloudUploadState = CLOUD_UPLOAD_IDLE;
	gCloudVideoId[0] = 0;
	gCloudJobId[0] = 0;
	gCloudJobTitle[0] = 0;
	gCloudJobDescription[0] = 0;
	gCloudJobPath[0] = 0;
	gCloudJobPublic = FALSE;
	gCloudJobAllowDownload = FALSE;
	gCloudJobSizeBytes = 0;
	gCloudJobDurationMs = 0;
	gCloudJobLastWriteTime = 0;
	gCloudJobCreatedAt = 0;
	gCloudJobWidth = 0;
	gCloudJobHeight = 0;
	gCloudJobPhase[0] = 0;
	gCloudConflictVideoId[0] = 0;
	gCloudTotalParts = 0;
	gCloudPartsDone = 0;
	gCloudUploadStatus[0] = 0;
	gCloudUploadError[0] = 0;
	gCloudShareUrl[0] = 0;
	gCloudEmbedUrl[0] = 0;
	gCloudEmbedCode[0] = 0;
	Cloud__DeleteStateFile();
}

// Returns to the upload form. With FromJob = TRUE the dialog target and the
// form fields come from the discarded/cancelled/failed job; with FALSE the
// current target is kept and defaults are rebuilt from it.
static void Cloud__ResetJobToForm(BOOL FromJob)
{
	WCHAR Path[MAX_PATH] = { 0 }, Title[160] = { 0 }, Description[2048] = { 0 };
	UINT64 Size = 0, Mtime = 0, Duration = 0;
	DWORD Width = 0, Height = 0;
	BOOL IsPublic = FALSE, AllowDownload = FALSE;
	EnterCriticalSection(&gCloudLock);
	if (FromJob)
	{
		Cloud__SetWide(Path, _countof(Path), gCloudJobPath);
		Cloud__SetWide(Title, _countof(Title), gCloudJobTitle);
		Cloud__SetWide(Description, _countof(Description), gCloudJobDescription);
		Size = gCloudJobSizeBytes;
		Mtime = gCloudJobLastWriteTime;
		Duration = gCloudJobDurationMs;
		Width = gCloudJobWidth;
		Height = gCloudJobHeight;
		IsPublic = gCloudJobPublic;
		AllowDownload = gCloudJobAllowDownload;
	}
	Cloud__ClearJobFieldsLocked();
	LeaveCriticalSection(&gCloudLock);

	if (FromJob && Path[0])
	{
		CloudRecordingRef Ref;
		ZeroMemory(&Ref, sizeof(Ref));
		Ref.valid = TRUE;
		Cloud__SetWide(Ref.path, _countof(Ref.path), Path);
		Ref.sizeBytes = Size;
		Ref.lastWriteTime = Mtime;
		Ref.durationMs = Duration;
		Ref.width = Width;
		Ref.height = Height;
		Cloud__SetDialogTarget(&Ref);
		gCloudPrefill.valid = TRUE;
		Cloud__SetWide(gCloudPrefill.title, _countof(gCloudPrefill.title), Title);
		Cloud__SetWide(gCloudPrefill.description, _countof(gCloudPrefill.description), Description);
		gCloudPrefill.isPublic = IsPublic;
		gCloudPrefill.allowDownload = AllowDownload;
	}
	else
	{
		gCloudPrefill.valid = FALSE;
	}
	InterlockedExchange(&gCloudMeDirty, 1);
	Cloud__NotifySummary();
}

static BOOL Cloud__LookupHistoryMeta(LPCWSTR Path, UINT64* Duration, DWORD* Width, DWORD* Height)
{
	BOOL Found = FALSE;
	if (!Path || !Path[0]) return FALSE;
	EnterCriticalSection(&gCloudLock);
	for (int I = 0; I < gCloudHistoryCount; I++)
	{
		if (_wcsicmp(gCloudHistory[I].path, Path) == 0)
		{
			*Duration = gCloudHistory[I].durationMs;
			*Width = gCloudHistory[I].width;
			*Height = gCloudHistory[I].height;
			Found = TRUE;
			break;
		}
	}
	LeaveCriticalSection(&gCloudLock);
	return Found;
}

static void Cloud__SetDialogTargetFromSummary(void)
{
	CloudRecordingRef Ref;
	ZeroMemory(&Ref, sizeof(Ref));
	if (gSummaryPath[0])
	{
		UINT64 Size = 0, Mtime = 0;
		if (Cloud__GetFileInfo(gSummaryPath, &Size, &Mtime))
		{
			Ref.valid = TRUE;
			Cloud__SetWide(Ref.path, _countof(Ref.path), gSummaryPath);
			Ref.sizeBytes = Size;
			Ref.lastWriteTime = Mtime;
			if (gRecordingResult.Path[0] && _wcsicmp(gRecordingResult.Path, gSummaryPath) == 0 &&
				gRecordingResult.Result && wcscmp(gRecordingResult.Result, L"ok") == 0)
			{
				Ref.durationMs = gRecordingResult.DurationMs;
				Ref.width = gRecordingResult.Width;
				Ref.height = gRecordingResult.Height;
			}
			else
			{
				Cloud__LookupHistoryMeta(gSummaryPath, &Ref.durationMs, &Ref.width, &Ref.height);
			}
		}
	}
	Cloud__SetDialogTarget(&Ref);
}

static void Cloud__ApplyPrefill(HWND Dialog)
{
	if (gCloudPrefill.valid)
	{
		SetDlgItemTextW(Dialog, ID_CLOUD_TITLE, gCloudPrefill.title);
		SetDlgItemTextW(Dialog, ID_CLOUD_DESC, gCloudPrefill.description);
		CheckRadioButton(Dialog, ID_CLOUD_UNLISTED, ID_CLOUD_PUBLIC, gCloudPrefill.isPublic ? ID_CLOUD_PUBLIC : ID_CLOUD_UNLISTED);
		CheckDlgButton(Dialog, ID_CLOUD_CONFIRM_PUBLIC, BST_UNCHECKED);
		CheckDlgButton(Dialog, ID_CLOUD_ALLOW_DOWNLOAD, gCloudPrefill.allowDownload ? BST_CHECKED : BST_UNCHECKED);
	}
	else
	{
		WCHAR Title[160] = { 0 };
		Cloud__SetDefaultTitleFromPath(gCloudDialogTarget.valid ? gCloudDialogTarget.path : L"", Title, _countof(Title));
		SetDlgItemTextW(Dialog, ID_CLOUD_TITLE, Title);
		SetDlgItemTextW(Dialog, ID_CLOUD_DESC, L"");
		CheckRadioButton(Dialog, ID_CLOUD_UNLISTED, ID_CLOUD_PUBLIC, ID_CLOUD_UNLISTED);
		CheckDlgButton(Dialog, ID_CLOUD_CONFIRM_PUBLIC, BST_UNCHECKED);
		CheckDlgButton(Dialog, ID_CLOUD_ALLOW_DOWNLOAD, BST_UNCHECKED);
	}
}

static void Cloud__MakeJobId(WCHAR* Out, size_t Cap)
{
	BYTE Bytes[8] = { 0 };
	Cloud__RandomBytes(Bytes, sizeof(Bytes));
	WCHAR Temp[17];
	for (int I = 0; I < 8; I++)
	{
		_snwprintf_s(Temp + I * 2, 3, _TRUNCATE, L"%02x", (unsigned)Bytes[I]);
	}
	Temp[16] = 0;
	Cloud__SetWide(Out, Cap, Temp);
}

// ---------------------------------------------------------------------------
// Job actions
// ---------------------------------------------------------------------------

static void Cloud__StartUploadFromControls(HWND Dialog)
{
	if (InterlockedCompareExchange(&gCloudWorkerRunning, 0, 0) != 0)
	{
		MessageBoxW(Dialog, L"An upload is already running. Close this window to let it continue in the background.", L"CamStudio Cloud", MB_ICONINFORMATION);
		return;
	}
	if (gCloudWorkerThread)
	{
		if (WaitForSingleObject(gCloudWorkerThread, 2000) == WAIT_OBJECT_0)
		{
			CloseHandle(gCloudWorkerThread);
			gCloudWorkerThread = NULL;
		}
		else
		{
			MessageBoxW(Dialog, L"The previous upload is still stopping. Try again in a moment.", L"CamStudio Cloud", MB_ICONINFORMATION);
			return;
		}
	}
	WCHAR RawTitle[160] = { 0 }, RawDescription[2048] = { 0 };
	GetDlgItemTextW(Dialog, ID_CLOUD_TITLE, RawTitle, _countof(RawTitle));
	GetDlgItemTextW(Dialog, ID_CLOUD_DESC, RawDescription, _countof(RawDescription));
	WCHAR Title[160] = { 0 }, Description[2048] = { 0 };
	Cloud__NormalizeTitle(RawTitle, Title, _countof(Title));
	Cloud__NormalizeDescription(RawDescription, Description, _countof(Description));
	if (Title[0] == 0)
	{
		MessageBoxW(Dialog, L"Enter a title for the video.", L"CamStudio Cloud", MB_ICONWARNING);
		SetFocus(GetDlgItem(Dialog, ID_CLOUD_TITLE));
		return;
	}
	BOOL IsPublic = IsDlgButtonChecked(Dialog, ID_CLOUD_PUBLIC) == BST_CHECKED;
	if (IsPublic && IsDlgButtonChecked(Dialog, ID_CLOUD_CONFIRM_PUBLIC) != BST_CHECKED)
	{
		MessageBoxW(Dialog, L"Tick the confirmation box before making this video public.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}
	BOOL AllowDownload = IsDlgButtonChecked(Dialog, ID_CLOUD_ALLOW_DOWNLOAD) == BST_CHECKED;

	EnterCriticalSection(&gCloudLock);
	BOOL SignedIn = gCloudHasSession;
	LeaveCriticalSection(&gCloudLock);
	if (!SignedIn)
	{
		MessageBoxW(Dialog, L"Sign in before uploading.", L"CamStudio Cloud", MB_ICONINFORMATION);
		return;
	}

	if (!gCloudDialogTarget.valid || gCloudDialogTarget.path[0] == 0)
	{
		MessageBoxW(Dialog, L"No saved recording is selected. Open the recording's summary or use Upload latest recording from the tray menu.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}
	UINT64 Size = 0, Mtime = 0;
	if (!Cloud__GetFileInfo(gCloudDialogTarget.path, &Size, &Mtime))
	{
		MessageBoxW(Dialog, L"The recording file could not be found. It may have been moved or deleted.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}
	if (Size == 0 || Size > CLOUD_MAX_FILE_BYTES)
	{
		MessageBoxW(Dialog, L"This recording is larger than the 2 GB beta upload limit.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}
	UINT64 Duration = gCloudDialogTarget.durationMs;
	if (Duration == 0 || Duration > CLOUD_MAX_DURATION_MS)
	{
		MessageBoxW(Dialog, L"This recording is longer than the 60 minute beta upload limit.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}
	gCloudDialogTarget.sizeBytes = Size;
	gCloudDialogTarget.lastWriteTime = Mtime;

	WCHAR JobId[64] = { 0 };
	Cloud__MakeJobId(JobId, _countof(JobId));
	int TotalParts = (int)((Size + CLOUD_PART_SIZE - 1ULL) / CLOUD_PART_SIZE);
	if (TotalParts < 1) TotalParts = 1;
	if (TotalParts > CLOUD_MAX_PARTS)
	{
		MessageBoxW(Dialog, L"This recording is too large for the beta upload limit.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}
	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(gCloudJobId, _countof(gCloudJobId), JobId);
	Cloud__SetWide(gCloudJobTitle, _countof(gCloudJobTitle), Title);
	Cloud__SetWide(gCloudJobDescription, _countof(gCloudJobDescription), Description);
	Cloud__SetWide(gCloudJobPath, _countof(gCloudJobPath), gCloudDialogTarget.path);
	gCloudJobPublic = IsPublic;
	gCloudJobAllowDownload = AllowDownload;
	gCloudJobSizeBytes = Size;
	gCloudJobLastWriteTime = Mtime;
	gCloudJobDurationMs = Duration;
	gCloudJobWidth = gCloudDialogTarget.width;
	gCloudJobHeight = gCloudDialogTarget.height;
	gCloudJobCreatedAt = Cloud__NowUnixSeconds();
	Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"uploading");
	gCloudUploadState = CLOUD_UPLOAD_UPLOADING;
	Cloud__SetWide(gCloudVideoId, _countof(gCloudVideoId), L"");
	gCloudConflictVideoId[0] = 0;
	gCloudTotalParts = TotalParts;
	gCloudPartsDone = 0;
	Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Starting upload...");
	gCloudUploadError[0] = 0;
	gCloudShareUrl[0] = 0;
	gCloudEmbedUrl[0] = 0;
	gCloudEmbedCode[0] = 0;
	Cloud__SaveStateLocked();
	LeaveCriticalSection(&gCloudLock);
	gCloudPrefill.valid = FALSE;
	InterlockedExchange(&gCloudMeDirty, 1);

	InterlockedExchange(&gCloudCancelRequested, 0);
	InterlockedExchange(&gCloudPauseRequested, 0);
	InterlockedExchange(&gCloudWorkerRunning, 1);
	Cloud__NotifySummary();
	HANDLE Thread = CreateThread(NULL, 0, Cloud__UploadThreadProc, NULL, 0, NULL);
	if (!Thread)
	{
		InterlockedExchange(&gCloudWorkerRunning, 0);
		Cloud__FailUploadJob(L"Could not start the upload worker.", FALSE, FALSE);
	}
	else
	{
		gCloudWorkerThread = Thread;
	}
}

static void Cloud__StartResumeWorker(void)
{
	if (InterlockedCompareExchange(&gCloudWorkerRunning, 0, 0) != 0) return;
	if (gCloudWorkerThread)
	{
		if (WaitForSingleObject(gCloudWorkerThread, 2000) == WAIT_OBJECT_0)
		{
			CloseHandle(gCloudWorkerThread);
			gCloudWorkerThread = NULL;
		}
		else
		{
			return;
		}
	}
	EnterCriticalSection(&gCloudLock);
	if (gCloudUploadState != CLOUD_UPLOAD_PAUSED && gCloudUploadState != CLOUD_UPLOAD_FAILED)
	{
		LeaveCriticalSection(&gCloudLock);
		return;
	}
	gCloudUploadState = CLOUD_UPLOAD_UPLOADING;
	Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"uploading");
	Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), gCloudVideoId[0] ? L"Resuming upload..." : L"Starting upload...");
	gCloudUploadError[0] = 0;
	gCloudConflictVideoId[0] = 0;
	Cloud__SaveStateLocked();
	LeaveCriticalSection(&gCloudLock);

	InterlockedExchange(&gCloudCancelRequested, 0);
	InterlockedExchange(&gCloudPauseRequested, 0);
	InterlockedExchange(&gCloudWorkerRunning, 1);
	Cloud__NotifySummary();
	HANDLE Thread = CreateThread(NULL, 0, Cloud__UploadThreadProc, NULL, 0, NULL);
	if (!Thread)
	{
		InterlockedExchange(&gCloudWorkerRunning, 0);
		Cloud__FailUploadJob(L"Could not start the upload worker.", FALSE, FALSE);
	}
	else
	{
		gCloudWorkerThread = Thread;
	}
}

static void Cloud__ResumeOrTryAgain(HWND Dialog)
{
	CloudDialogSnapshot S;
	Cloud__Snapshot(&S);
	if (!S.signedIn) return;
	if (S.uploadState == CLOUD_UPLOAD_CANCELLED || (S.uploadState == CLOUD_UPLOAD_FAILED && S.videoId[0] == 0))
	{
		Cloud__ResetJobToForm(TRUE);
		Cloud__ApplyPrefill(Dialog);
		return;
	}
	if (S.uploadState == CLOUD_UPLOAD_PAUSED || S.uploadState == CLOUD_UPLOAD_FAILED)
	{
		UINT64 Size = 0, Mtime = 0;
		if (!Cloud__GetFileInfo(S.jobPath, &Size, &Mtime) || Size != S.jobSizeBytes || Mtime != S.jobLastWriteTime)
		{
			MessageBoxW(Dialog, L"The recording file has changed or is no longer there, so this upload cannot be resumed. Click Discard and start a new upload.", L"CamStudio Cloud", MB_ICONWARNING);
			return;
		}
		Cloud__StartResumeWorker();
	}
}

static void Cloud__DiscardAction(HWND Dialog)
{
	CloudDialogSnapshot S;
	Cloud__Snapshot(&S);
	if (!S.signedIn) return;
	if (S.uploadState == CLOUD_UPLOAD_FAILED && S.conflictVideoId[0])
	{
		if (!Cloud__CancelRemoteUpload(S.conflictVideoId))
		{
			MessageBoxW(Dialog, L"Could not cancel the other upload. Check your connection and try again.", L"CamStudio Cloud", MB_ICONWARNING);
			return;
		}
		Cloud__ResetJobToForm(TRUE);
		Cloud__ApplyPrefill(Dialog);
		return;
	}
	if (S.uploadState != CLOUD_UPLOAD_PAUSED && S.uploadState != CLOUD_UPLOAD_FAILED) return;
	const WCHAR* Labels[2] = { L"Discard upload", L"Keep it" };
	const int Ids[2] = { 1, 0 };
	WCHAR Text[1024];
	if (S.videoId[0])
	{
		_snwprintf_s(Text, _countof(Text), _TRUNCATE,
			L"Discard this upload?\n\nThe partial cloud copy of \"%ls\" will be removed. Your local recording is not changed.",
			S.jobTitle[0] ? S.jobTitle : L"recording");
	}
	else
	{
		Cloud__SetWide(Text, _countof(Text), L"Discard this upload? Your local recording is not changed.");
	}
	if (Cloud__ChoiceDialog(Dialog, L"CamStudio Cloud", Text, Labels, Ids, 2, 1) != 1) return;
	WCHAR VideoId[64] = { 0 };
	Cloud__SetWide(VideoId, _countof(VideoId), S.videoId);
	Cloud__ResetJobToForm(TRUE);
	Cloud__ApplyPrefill(Dialog);
	if (VideoId[0]) Cloud__SpawnCancelThread(VideoId);
}

// "Delete from cloud" for a finished (Ready) or failed-processing video, or a
// discard that removes the remote partial upload synchronously.
static void Cloud__DeleteCloudCopy(HWND Dialog)
{
	if (InterlockedCompareExchange(&gCloudWorkerRunning, 0, 0) != 0)
	{
		MessageBoxW(Dialog, L"Cancel the active upload first.", L"CamStudio Cloud", MB_ICONINFORMATION);
		return;
	}
	CloudDialogSnapshot S;
	Cloud__Snapshot(&S);
	if (S.videoId[0] && !Cloud__CancelRemoteUpload(S.videoId))
	{
		MessageBoxW(Dialog, L"Could not delete the cloud copy. Check your connection and try again.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}
	if (S.videoId[0])
	{
		EnterCriticalSection(&gCloudLock);
		Cloud__RemoveHistoryLocked(S.videoId);
		LeaveCriticalSection(&gCloudLock);
	}
	Cloud__ResetJobToForm(TRUE);
	Cloud__ApplyPrefill(Dialog);
}

static void Cloud__SignOut(HWND Dialog)
{
	CloudDialogSnapshot S;
	Cloud__Snapshot(&S);
	if (!S.signedIn) return;
	if (S.uploadState == CLOUD_UPLOAD_UPLOADING || S.uploadState == CLOUD_UPLOAD_PROCESSING)
	{
		MessageBoxW(Dialog, L"Cancel the upload before signing out.", L"CamStudio Cloud", MB_ICONINFORMATION);
		return;
	}
	BOOL HasUnfinishedRemote = S.videoId[0] &&
		(S.uploadState == CLOUD_UPLOAD_PAUSED || S.uploadState == CLOUD_UPLOAD_FAILED || S.uploadState == CLOUD_UPLOAD_FAILED_PROCESSING);
	const WCHAR* Labels[2] = { L"Sign out", L"Cancel" };
	const int Ids[2] = { 1, 0 };
	WCHAR Text[1024];
	if (HasUnfinishedRemote)
	{
		_snwprintf_s(Text, _countof(Text), _TRUNCATE,
			L"Sign out of CamStudio Cloud?\n\nSigned in as %ls.\n\nThe unfinished upload will be discarded and its partial cloud copy removed. Your local recordings and finished-video links are not changed.",
			S.email);
	}
	else
	{
		_snwprintf_s(Text, _countof(Text), _TRUNCATE,
			L"Sign out of CamStudio Cloud?\n\nSigned in as %ls.\n\nUploads need sign-in. Your local recordings are not changed.", S.email);
	}
	if (Cloud__ChoiceDialog(Dialog, L"CamStudio Cloud", Text, Labels, Ids, 2, 1) != 1) return;

	CloudSignOutContext* Context = (CloudSignOutContext*)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(CloudSignOutContext));
	EnterCriticalSection(&gCloudLock);
	if (Context)
	{
		Cloud__SetWide(Context->access, _countof(Context->access), gCloudAccessToken);
		Cloud__SetWide(Context->refresh, _countof(Context->refresh), gCloudRefreshToken);
		Context->accessValid = gCloudAccessToken[0] && GetTickCount64() + 30000ULL < gCloudAccessExpiryTick;
		if (HasUnfinishedRemote) Cloud__SetWide(Context->cancelVideoId, _countof(Context->cancelVideoId), S.videoId);
	}
	Cloud__ClearSessionLocked(TRUE);
	Cloud__ClearJobFieldsLocked();
	InterlockedExchange(&gCloudMeDirty, 0);
	LeaveCriticalSection(&gCloudLock);
	gCloudMeAttemptTick = 0;
	gCloudPrefill.valid = FALSE;
	if (Context) Cloud__StartSignOutThread(Context);
	Cloud__NotifySummary();
}

// ---------------------------------------------------------------------------
// Dialog
// ---------------------------------------------------------------------------

static void Cloud__ShowCtl(HWND Dialog, int Id, BOOL Visible)
{
	HWND Control = GetDlgItem(Dialog, Id);
	if (Control)
	{
		ShowWindow(Control, Visible ? SW_SHOWNA : SW_HIDE);
		EnableWindow(Control, Visible);
	}
}

static int gCloudDialogUiKey = -1;

static void Cloud__RefreshDialog(HWND Dialog)
{
	CloudDialogSnapshot S;
	Cloud__Snapshot(&S);
	BOOL Idle = S.uploadState == CLOUD_UPLOAD_IDLE;
	BOOL Busy = S.uploadState == CLOUD_UPLOAD_UPLOADING || S.uploadState == CLOUD_UPLOAD_PROCESSING;
	BOOL Ready = S.uploadState == CLOUD_UPLOAD_READY;
	BOOL Paused = S.uploadState == CLOUD_UPLOAD_PAUSED;
	BOOL Failed = S.uploadState == CLOUD_UPLOAD_FAILED;
	BOOL FailedProcessing = S.uploadState == CLOUD_UPLOAD_FAILED_PROCESSING;
	BOOL Cancelled = S.uploadState == CLOUD_UPLOAD_CANCELLED;
	BOOL NotSignedIn = !S.signedIn;
	BOOL UploadForm = S.signedIn && Idle;
	BOOL HasConflict = Failed && S.conflictVideoId[0] != 0;
	BOOL HasVideo = S.videoId[0] != 0;
	BOOL Unfinished = Paused || Failed || FailedProcessing;

	if (S.signedIn) Cloud__TriggerAccountRefresh(FALSE);

	WCHAR Status[1024] = { 0 };
	if (NotSignedIn)
	{
		if (Unfinished)
		{
			if (S.signInError[0]) _snwprintf_s(Status, _countof(Status), _TRUNCATE, L"Sign in to continue the unfinished upload. %ls", S.signInError);
			else if (S.signInActive) _snwprintf_s(Status, _countof(Status), _TRUNCATE, L"Sign in to upload. %ls", S.signInStatus[0] ? S.signInStatus : L"Waiting for sign-in in your browser...");
			else _snwprintf_s(Status, _countof(Status), _TRUNCATE, L"Sign in to continue the unfinished upload of \"%ls\".", S.jobTitle[0] ? S.jobTitle : L"recording");
		}
		else if (S.signInError[0]) _snwprintf_s(Status, _countof(Status), _TRUNCATE, L"Sign in to upload. %ls", S.signInError);
		else if (S.signInActive) _snwprintf_s(Status, _countof(Status), _TRUNCATE, L"Sign in to upload. %ls", S.signInStatus[0] ? S.signInStatus : L"Waiting for sign-in in your browser...");
		else Cloud__SetWide(Status, _countof(Status), L"Sign in with your invited email address to upload this recording.");
	}
	else
	{
		if (S.quotaLine[0]) _snwprintf_s(Status, _countof(Status), _TRUNCATE, L"Signed in as %ls.\n%ls", S.email, S.quotaLine);
		else _snwprintf_s(Status, _countof(Status), _TRUNCATE, L"Signed in as %ls.", S.email);
	}
	SetDlgItemTextW(Dialog, ID_CLOUD_STATUS, Status);

	Cloud__ShowCtl(Dialog, ID_CLOUD_SIGNIN_HELP, NotSignedIn);
	Cloud__ShowCtl(Dialog, ID_CLOUD_SIGNIN, NotSignedIn);
	Cloud__ShowCtl(Dialog, ID_CLOUD_CODE_LABEL, NotSignedIn);
	Cloud__ShowCtl(Dialog, ID_CLOUD_CODE, NotSignedIn);
	Cloud__ShowCtl(Dialog, ID_CLOUD_USECODE, NotSignedIn);
	if (NotSignedIn)
	{
		EnableWindow(GetDlgItem(Dialog, ID_CLOUD_SIGNIN), !S.signInActive);
	}
	Cloud__ShowCtl(Dialog, ID_CLOUD_SIGNOUT, S.signedIn);
	if (S.signedIn)
	{
		EnableWindow(GetDlgItem(Dialog, ID_CLOUD_SIGNOUT), !Busy && !S.signInActive);
	}

	Cloud__ShowCtl(Dialog, ID_CLOUD_TITLE_LABEL, UploadForm);
	Cloud__ShowCtl(Dialog, ID_CLOUD_TITLE, UploadForm);
	Cloud__ShowCtl(Dialog, ID_CLOUD_DESC_LABEL, UploadForm);
	Cloud__ShowCtl(Dialog, ID_CLOUD_DESC, UploadForm);
	Cloud__ShowCtl(Dialog, ID_CLOUD_UNLISTED, UploadForm);
	Cloud__ShowCtl(Dialog, ID_CLOUD_PUBLIC, UploadForm);
	Cloud__ShowCtl(Dialog, ID_CLOUD_CONFIRM_PUBLIC, UploadForm);
	Cloud__ShowCtl(Dialog, ID_CLOUD_ALLOW_DOWNLOAD, UploadForm);
	Cloud__ShowCtl(Dialog, ID_CLOUD_CONSENT, UploadForm);
	if (UploadForm)
	{
		BOOL PublicSelected = IsDlgButtonChecked(Dialog, ID_CLOUD_PUBLIC) == BST_CHECKED;
		EnableWindow(GetDlgItem(Dialog, ID_CLOUD_CONFIRM_PUBLIC), PublicSelected);
	}

	Cloud__ShowCtl(Dialog, ID_CLOUD_PROGRESS, S.signedIn && !Idle);
	WCHAR Progress[1024] = { 0 };
	if (Busy)
	{
		if (S.uploadState == CLOUD_UPLOAD_PROCESSING)
		{
			Cloud__SetWide(Progress, _countof(Progress), L"Making the web copy...\r\n\r\nYou can close this window; the upload continues in the background.");
		}
		else if (S.totalParts > 0)
		{
			int Percent = (int)((UINT64)S.partsDone * 100ULL / (UINT64)S.totalParts);
			_snwprintf_s(Progress, _countof(Progress), _TRUNCATE,
				L"%ls\r\n%d%% complete (%d of %d parts).\r\nYou can close this window; the upload continues in the background.",
				S.uploadStatus[0] ? S.uploadStatus : L"Uploading...", Percent, S.partsDone, S.totalParts);
		}
		else
		{
			_snwprintf_s(Progress, _countof(Progress), _TRUNCATE,
				L"%ls\r\nYou can close this window; the upload continues in the background.",
				S.uploadStatus[0] ? S.uploadStatus : L"Starting upload...");
		}
	}
	else if (Ready)
	{
		_snwprintf_s(Progress, _countof(Progress), _TRUNCATE, L"Ready to share.\r\n%ls", S.shareUrl);
	}
	else if (Paused)
	{
		if (S.totalParts > 0)
		{
			_snwprintf_s(Progress, _countof(Progress), _TRUNCATE,
				L"Upload paused: \"%ls\"\r\n%d of %d parts uploaded.\r\nClick Resume upload to continue, or Discard to remove the cloud copy.",
				S.jobTitle[0] ? S.jobTitle : L"recording", S.partsDone, S.totalParts);
		}
		else
		{
			_snwprintf_s(Progress, _countof(Progress), _TRUNCATE,
				L"Upload paused: \"%ls\"\r\nThis upload has not reached the cloud yet.\r\nClick Resume upload to try again, or Discard to forget it.",
				S.jobTitle[0] ? S.jobTitle : L"recording");
		}
	}
	else if (Failed)
	{
		WCHAR Err[512];
		Cloud__SetWide(Err, _countof(Err), S.uploadError[0] ? S.uploadError : L"Something went wrong.");
		if (HasConflict)
		{
			_snwprintf_s(Progress, _countof(Progress), _TRUNCATE, L"Upload blocked.\r\n%ls", Err);
		}
		else if (HasVideo)
		{
			_snwprintf_s(Progress, _countof(Progress), _TRUNCATE,
				L"Upload failed.\r\n%ls\r\n\r\nClick Resume upload to continue from the last completed part, or Discard to remove the partial upload.", Err);
		}
		else
		{
			_snwprintf_s(Progress, _countof(Progress), _TRUNCATE, L"Upload failed.\r\n%ls", Err);
		}
	}
	else if (FailedProcessing)
	{
		_snwprintf_s(Progress, _countof(Progress), _TRUNCATE,
			L"The web copy could not be made.\r\n%ls\r\n\r\nDelete the cloud copy to remove it, then start a new upload.",
			S.uploadError[0] ? S.uploadError : L"Something went wrong.");
	}
	else if (Cancelled)
	{
		Cloud__SetWide(Progress, _countof(Progress), L"Upload cancelled. The local recording was not changed.");
	}
	SetDlgItemTextW(Dialog, ID_CLOUD_PROGRESS, Progress);

	Cloud__ShowCtl(Dialog, ID_CLOUD_UPLOAD, UploadForm);
	Cloud__ShowCtl(Dialog, ID_CLOUD_CANCEL, S.signedIn && Busy);
	BOOL ShowResume = S.signedIn && (Paused || Cancelled || (Failed && !HasConflict));
	Cloud__ShowCtl(Dialog, ID_CLOUD_RESUME, ShowResume);
	if (ShowResume)
	{
		SetDlgItemTextW(Dialog, ID_CLOUD_RESUME, (Cancelled || (Failed && !HasVideo)) ? L"Try again" : L"Resume upload");
	}
	BOOL ShowDiscard = S.signedIn && (Paused || (Failed && (HasVideo || HasConflict)));
	Cloud__ShowCtl(Dialog, ID_CLOUD_DISCARD, ShowDiscard);
	if (ShowDiscard)
	{
		SetDlgItemTextW(Dialog, ID_CLOUD_DISCARD, HasConflict ? L"Cancel other upload" : L"Discard");
	}
	Cloud__ShowCtl(Dialog, ID_CLOUD_COPY_LINK, S.signedIn && Ready);
	Cloud__ShowCtl(Dialog, ID_CLOUD_COPY_EMBED, S.signedIn && Ready);
	Cloud__ShowCtl(Dialog, ID_CLOUD_OPEN, S.signedIn && Ready);
	Cloud__ShowCtl(Dialog, ID_CLOUD_DELETE, S.signedIn && (Ready || FailedProcessing));
	if (S.signedIn && (Ready || FailedProcessing))
	{
		SetDlgItemTextW(Dialog, ID_CLOUD_DELETE, L"Delete from cloud");
	}
	Cloud__ShowCtl(Dialog, IDCANCEL, TRUE);

	int DefaultId = IDCANCEL;
	int FocusId = IDCANCEL;
	if (UploadForm) { DefaultId = ID_CLOUD_UPLOAD; FocusId = ID_CLOUD_TITLE; }
	else if (NotSignedIn) { FocusId = ID_CLOUD_SIGNIN; }
	else if (ShowResume) { DefaultId = ID_CLOUD_RESUME; FocusId = ID_CLOUD_RESUME; }
	else if (FailedProcessing) { DefaultId = ID_CLOUD_DELETE; FocusId = ID_CLOUD_DELETE; }
	else if (Ready) { FocusId = ID_CLOUD_COPY_LINK; }
	int Key = S.uploadState * 4 + (S.signedIn ? 2 : 0) + (S.signInActive ? 1 : 0);
	if (Key != gCloudDialogUiKey)
	{
		gCloudDialogUiKey = Key;
		Cloud__SetDefaultButton(Dialog, DefaultId);
		HWND Focus = GetDlgItem(Dialog, FocusId);
		if (Focus && IsWindowVisible(Focus)) SetFocus(Focus);
	}
}

static INT_PTR CALLBACK Cloud__DialogProc(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam);

static void Cloud__ShowDialog(HWND Parent)
{
	if (gCloudDialog != NULL && IsWindow(gCloudDialog))
	{
		SetForegroundWindow(gCloudDialog);
		return;
	}
	BYTE __declspec(align(4)) Data[6144];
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
		const WCHAR Title[] = L"Upload to CamStudio Cloud";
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

	int Items = 0;
#define CLOUD_ITEM(text, id, control, style, x, y, w, h) \
	do { Ptr = Config__DoDialogItem(Ptr, text, id, control, style, x, y, w, h); Items++; } while (0)

	CLOUD_ITEM("", ID_CLOUD_STATUS, CONTROL_STATIC, SS_LEFT | SS_NOPREFIX, 8, 8, 338, 30);
	CLOUD_ITEM("Sign out", ID_CLOUD_SIGNOUT, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 352, 6, 70, 14);
	// Sign-in section
	CLOUD_ITEM("Sign in with your invited email address. No password is needed.", ID_CLOUD_SIGNIN_HELP, CONTROL_STATIC, SS_LEFT | SS_NOPREFIX, 8, 44, 414, 10);
	CLOUD_ITEM("Sign in with browser", ID_CLOUD_SIGNIN, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 8, 58, 100, 14);
	CLOUD_ITEM("Browser on another device? Paste the one-time code here:", ID_CLOUD_CODE_LABEL, CONTROL_STATIC, SS_LEFT | SS_NOPREFIX, 8, 80, 280, 10);
	CLOUD_ITEM("", ID_CLOUD_CODE, CONTROL_EDIT, WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, 8, 94, 110, 14);
	CLOUD_ITEM("Use code", ID_CLOUD_USECODE, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 124, 94, 64, 14);
	// Upload form section
	CLOUD_ITEM("Title", ID_CLOUD_TITLE_LABEL, CONTROL_STATIC, SS_LEFT | SS_NOPREFIX, 8, 116, 80, 10);
	CLOUD_ITEM("", ID_CLOUD_TITLE, CONTROL_EDIT, WS_TABSTOP | WS_BORDER | ES_AUTOHSCROLL, 8, 128, 414, 14);
	CLOUD_ITEM("Description (optional)", ID_CLOUD_DESC_LABEL, CONTROL_STATIC, SS_LEFT | SS_NOPREFIX, 8, 148, 160, 10);
	CLOUD_ITEM("", ID_CLOUD_DESC, CONTROL_EDIT, WS_TABSTOP | WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | ES_WANTRETURN | WS_VSCROLL, 8, 160, 414, 42);
	CLOUD_ITEM("Unlisted - anyone with the link can view or embed it", ID_CLOUD_UNLISTED, CONTROL_BUTTON, WS_TABSTOP | BS_AUTORADIOBUTTON | WS_GROUP, 8, 208, 300, 12);
	CLOUD_ITEM("Public - search engines may index the page", ID_CLOUD_PUBLIC, CONTROL_BUTTON, WS_TABSTOP | BS_AUTORADIOBUTTON, 8, 222, 300, 12);
	CLOUD_ITEM("I understand a public page can be found by anyone and may be copied", ID_CLOUD_CONFIRM_PUBLIC, CONTROL_BUTTON, WS_TABSTOP | BS_AUTOCHECKBOX, 16, 236, 380, 12);
	CLOUD_ITEM("Allow viewers to download the original recording", ID_CLOUD_ALLOW_DOWNLOAD, CONTROL_BUTTON, WS_TABSTOP | BS_AUTOCHECKBOX, 8, 250, 330, 12);
	CLOUD_ITEM("Uploads the video, title, description, size and duration. Your manifest, local file path, settings and diagnostics are not uploaded.", ID_CLOUD_CONSENT, CONTROL_STATIC, SS_LEFT | SS_NOPREFIX, 8, 266, 414, 22);
	// Progress / state section
	CLOUD_ITEM("", ID_CLOUD_PROGRESS, CONTROL_STATIC, SS_LEFT | SS_NOPREFIX, 8, 112, 414, 134);
	// Bottom row (states show different subsets at the same positions)
	CLOUD_ITEM("Upload", ID_CLOUD_UPLOAD, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 8, 294, 70, 14);
	CLOUD_ITEM("Cancel upload", ID_CLOUD_CANCEL, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 8, 294, 80, 14);
	CLOUD_ITEM("Resume upload", ID_CLOUD_RESUME, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 8, 294, 96, 14);
	CLOUD_ITEM("Discard", ID_CLOUD_DISCARD, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 110, 294, 84, 14);
	CLOUD_ITEM("Copy link", ID_CLOUD_COPY_LINK, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 8, 294, 70, 14);
	CLOUD_ITEM("Copy embed", ID_CLOUD_COPY_EMBED, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 82, 294, 80, 14);
	CLOUD_ITEM("Open page", ID_CLOUD_OPEN, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 166, 294, 64, 14);
	CLOUD_ITEM("Delete from cloud", ID_CLOUD_DELETE, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 234, 294, 92, 14);
	CLOUD_ITEM("Close", IDCANCEL, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 336, 294, 86, 14);
#undef CLOUD_ITEM

	*Dialog = (DLGTEMPLATE)
	{
		.style = DS_SETFONT | DS_CENTER | WS_POPUP | WS_CAPTION | WS_SYSMENU,
		.dwExtendedStyle = WS_EX_APPWINDOW,
		.cdit = (WORD)Items,
		.cx = 430,
		.cy = 316,
	};
	Assert(Ptr <= End);
	DialogBoxIndirectParamW(GetModuleHandleW(NULL), (LPCDLGTEMPLATEW)Data, Parent, (DLGPROC)Cloud__DialogProc, 0);
}

static INT_PTR CALLBACK Cloud__DialogProc(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam)
{
	(void)LParam;
	switch (Message)
	{
	case WM_INITDIALOG:
		gCloudDialog = Dialog;
		gCloudDialogUiKey = -1;
		SendDlgItemMessageW(Dialog, ID_CLOUD_TITLE, EM_SETLIMITTEXT, 120, 0);
		SendDlgItemMessageW(Dialog, ID_CLOUD_DESC, EM_SETLIMITTEXT, 2000, 0);
		Cloud__ApplyPrefill(Dialog);
		SetTimer(Dialog, ID_CLOUD_TIMER, 250, NULL);
		Cloud__RefreshDialog(Dialog);
		return TRUE;
	case WM_TIMER:
		if (WParam == ID_CLOUD_TIMER) Cloud__RefreshDialog(Dialog);
		return TRUE;
	case WM_COMMAND:
		switch (LOWORD(WParam))
		{
		case ID_CLOUD_SIGNIN:
			Cloud__BeginSignIn();
			Cloud__RefreshDialog(Dialog);
			return TRUE;
		case ID_CLOUD_USECODE:
		{
			WCHAR Code[40] = { 0 };
			GetDlgItemTextW(Dialog, ID_CLOUD_CODE, Code, _countof(Code));
			if (Code[0] == 0)
			{
				MessageBoxW(Dialog, L"Paste the one-time code shown in your browser first.", L"CamStudio Cloud", MB_ICONINFORMATION);
				return TRUE;
			}
			Cloud__QueueManualCode(Code);
			SetDlgItemTextW(Dialog, ID_CLOUD_CODE, L"");
			Cloud__RefreshDialog(Dialog);
			return TRUE;
		}
		case ID_CLOUD_UPLOAD:
			Cloud__StartUploadFromControls(Dialog);
			Cloud__RefreshDialog(Dialog);
			return TRUE;
		case ID_CLOUD_CANCEL:
		{
			CloudDialogSnapshot S;
			Cloud__Snapshot(&S);
			if (S.signInActive && !S.signedIn)
			{
				InterlockedExchange(&gCloudSignInCancel, 1);
				EnterCriticalSection(&gCloudLock);
				Cloud__SetWide(gCloudSignInStatus, _countof(gCloudSignInStatus), L"Cancelling sign-in...");
				LeaveCriticalSection(&gCloudLock);
			}
			if (S.signedIn && (S.uploadState == CLOUD_UPLOAD_UPLOADING || S.uploadState == CLOUD_UPLOAD_PROCESSING))
			{
				InterlockedExchange(&gCloudCancelRequested, 1);
				EnterCriticalSection(&gCloudLock);
				Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Cancelling upload...");
				LeaveCriticalSection(&gCloudLock);
			}
			Cloud__RefreshDialog(Dialog);
			return TRUE;
		}
		case ID_CLOUD_RESUME:
			Cloud__ResumeOrTryAgain(Dialog);
			Cloud__RefreshDialog(Dialog);
			return TRUE;
		case ID_CLOUD_DISCARD:
			Cloud__DiscardAction(Dialog);
			Cloud__RefreshDialog(Dialog);
			return TRUE;
		case ID_CLOUD_SIGNOUT:
			Cloud__SignOut(Dialog);
			Cloud__RefreshDialog(Dialog);
			return TRUE;
		case ID_CLOUD_COPY_LINK:
		{
			CloudDialogSnapshot S;
			Cloud__Snapshot(&S);
			if (S.shareUrl[0] && !Config__CopyTextToClipboard(Dialog, S.shareUrl))
				MessageBoxW(Dialog, L"Could not copy the link to the clipboard.", L"CamStudio Cloud", MB_ICONWARNING);
			return TRUE;
		}
		case ID_CLOUD_COPY_EMBED:
		{
			CloudDialogSnapshot S;
			Cloud__Snapshot(&S);
			if (S.embedCode[0] && !Config__CopyTextToClipboard(Dialog, S.embedCode))
				MessageBoxW(Dialog, L"Could not copy the embed code to the clipboard.", L"CamStudio Cloud", MB_ICONWARNING);
			return TRUE;
		}
		case ID_CLOUD_OPEN:
		{
			CloudDialogSnapshot S;
			Cloud__Snapshot(&S);
			if (S.shareUrl[0]) ShellExecuteW(Dialog, L"open", S.shareUrl, NULL, NULL, SW_SHOWNORMAL);
			return TRUE;
		}
		case ID_CLOUD_DELETE:
			Cloud__DeleteCloudCopy(Dialog);
			Cloud__RefreshDialog(Dialog);
			return TRUE;
		case IDCANCEL:
		case IDOK:
			if (gCloudSignInActive) InterlockedExchange(&gCloudSignInCancel, 1);
			EndDialog(Dialog, 0);
			return TRUE;
		}
		return FALSE;
	case WM_CLOSE:
		if (gCloudSignInActive) InterlockedExchange(&gCloudSignInCancel, 1);
		EndDialog(Dialog, 0);
		return TRUE;
	case WM_DESTROY:
		KillTimer(Dialog, ID_CLOUD_TIMER);
		if (gCloudDialog == Dialog) gCloudDialog = NULL;
		if (gCloudSignInActive) InterlockedExchange(&gCloudSignInCancel, 1);
		return TRUE;
	}
	return FALSE;
}

// ---------------------------------------------------------------------------
// Prompts and hooks used by camstudio.c
// ---------------------------------------------------------------------------

// Returns 1 when Resume was chosen (worker started, or the user needs to sign
// in first), 2 when Discard was chosen, 0 when there is nothing to resume or
// the prompt was closed without a choice.
static int Cloud__PromptResumeIfNeeded(HWND Owner)
{
	if (!gCloudLockReady) return 0;
	if (InterlockedCompareExchange(&gCloudWorkerRunning, 0, 0) != 0) return 0;
	CloudDialogSnapshot S;
	Cloud__Snapshot(&S);
	if (S.uploadState != CLOUD_UPLOAD_PAUSED && S.uploadState != CLOUD_UPLOAD_FAILED && S.uploadState != CLOUD_UPLOAD_FAILED_PROCESSING) return 0;
	if (gCloudStatePath[0] == 0 || GetFileAttributesW(gCloudStatePath) == INVALID_FILE_ATTRIBUTES) return 0;

	WCHAR Text[1400];
	_snwprintf_s(Text, _countof(Text), _TRUNCATE,
		L"An upload of \"%ls\" was not finished.\n\n%ls\n\nResume the upload now, or discard it?",
		S.jobTitle[0] ? S.jobTitle : L"recording", S.jobPath);
	const WCHAR* Labels[2] = { L"Resume upload", L"Discard" };
	const int Ids[2] = { 1, 2 };
	int Choice = Cloud__ChoiceDialog(Owner, L"CamStudio Cloud", Text, Labels, Ids, 2, 0);
	if (Choice == 1)
	{
		if (S.uploadState != CLOUD_UPLOAD_FAILED_PROCESSING && S.signedIn)
		{
			UINT64 Size = 0, Mtime = 0;
			if (!Cloud__GetFileInfo(S.jobPath, &Size, &Mtime) || Size != S.jobSizeBytes || Mtime != S.jobLastWriteTime)
			{
				MessageBoxW(Owner, L"The recording file has changed or is no longer there, so this upload cannot be resumed. Open the cloud window and click Discard, then start a new upload.", L"CamStudio Cloud", MB_ICONWARNING);
				return 0;
			}
			Cloud__StartResumeWorker();
		}
		return 1;
	}
	if (Choice == 2)
	{
		WCHAR VideoId[64] = { 0 };
		Cloud__SetWide(VideoId, _countof(VideoId), S.videoId);
		Cloud__ResetJobToForm(FALSE);
		if (VideoId[0]) Cloud__SpawnCancelThread(VideoId);
		return 2;
	}
	return 0;
}

static void Cloud__PrepareAndShow(HWND Owner)
{
	if (gCloudDialog != NULL && IsWindow(gCloudDialog))
	{
		SetForegroundWindow(gCloudDialog);
		return;
	}
	Cloud__PromptResumeIfNeeded(Owner);
	Cloud__ShowDialog(Owner);
}

static void Cloud__OpenFromSummary(HWND Window)
{
	if (!gCloudLockReady) return;
	if (gCloudDialog != NULL && IsWindow(gCloudDialog))
	{
		SetForegroundWindow(gCloudDialog);
		return;
	}
	Cloud__SetDialogTargetFromSummary();
	CloudDialogSnapshot S;
	Cloud__Snapshot(&S);
	if (S.uploadState == CLOUD_UPLOAD_READY || S.uploadState == CLOUD_UPLOAD_CANCELLED || (S.uploadState == CLOUD_UPLOAD_FAILED && S.videoId[0] == 0))
	{
		BOOL SameReady = S.uploadState == CLOUD_UPLOAD_READY && gCloudDialogTarget.valid &&
			_wcsicmp(gCloudDialogTarget.path, S.jobPath) == 0;
		if (!SameReady) Cloud__ResetJobToForm(FALSE);
	}
	else if (S.uploadState == CLOUD_UPLOAD_IDLE)
	{
		gCloudPrefill.valid = FALSE;
	}
	Cloud__PrepareAndShow(Window);
}

static void Cloud__OpenFromTray(HWND Window)
{
	if (!gCloudLockReady) return;
	if (gCloudDialog != NULL && IsWindow(gCloudDialog))
	{
		SetForegroundWindow(gCloudDialog);
		return;
	}
	CloudDialogSnapshot S;
	Cloud__Snapshot(&S);
	BOOL JobFinished = S.uploadState == CLOUD_UPLOAD_IDLE || S.uploadState == CLOUD_UPLOAD_READY ||
		S.uploadState == CLOUD_UPLOAD_CANCELLED || (S.uploadState == CLOUD_UPLOAD_FAILED && S.videoId[0] == 0);
	CloudRecordingRef Ref;
	BOOL HaveLatest = Cloud__FindLatestRecording(&Ref);
	if (JobFinished)
	{
		BOOL KeepReady = FALSE;
		if (S.uploadState == CLOUD_UPLOAD_READY && S.jobPath[0])
		{
			if (!HaveLatest || _wcsicmp(Ref.path, S.jobPath) == 0) KeepReady = TRUE;
		}
		if (KeepReady)
		{
			// Keep showing the just-finished video (copy link/embed).
		}
		else if (HaveLatest)
		{
			Cloud__SetDialogTarget(&Ref);
			if (S.uploadState != CLOUD_UPLOAD_IDLE) Cloud__ResetJobToForm(FALSE);
			else gCloudPrefill.valid = FALSE;
		}
		else if (S.uploadState == CLOUD_UPLOAD_IDLE)
		{
			MessageBoxW(Window, L"No saved recording is available to upload. Record and save a clip first.", L"CamStudio Cloud", MB_ICONINFORMATION);
			return;
		}
		else
		{
			Cloud__ResetJobToForm(FALSE);
		}
	}
	else if (HaveLatest)
	{
		// Target for the form in case the user discards the unfinished job.
		Cloud__SetDialogTarget(&Ref);
	}
	Cloud__PrepareAndShow(Window);
}

static BOOL Cloud__TrayMenuEnabled(void)
{
	if (!gCloudLockReady) return FALSE;
	BOOL Busy = InterlockedCompareExchange(&gCloudWorkerRunning, 0, 0) != 0 || gCloudSignInActive != 0;
	EnterCriticalSection(&gCloudLock);
	int State = gCloudUploadState;
	LeaveCriticalSection(&gCloudLock);
	if (Busy || State != CLOUD_UPLOAD_IDLE) return TRUE;
	CloudRecordingRef Ref;
	return Cloud__FindLatestRecording(&Ref);
}

// Appended to "CamStudio - Ready" in the tray tooltip when idle.
static void Cloud__GetTraySuffix(WCHAR* Out, size_t Cap)
{
	if (Cap == 0) return;
	Out[0] = 0;
	if (!gCloudLockReady) return;
	EnterCriticalSection(&gCloudLock);
	int State = gCloudUploadState;
	int Done = gCloudPartsDone;
	int Total = gCloudTotalParts;
	LeaveCriticalSection(&gCloudLock);
	switch (State)
	{
	case CLOUD_UPLOAD_UPLOADING:
		if (Total > 0)
		{
			int Percent = (int)((UINT64)Done * 100ULL / (UINT64)Total);
			_snwprintf_s(Out, Cap, _TRUNCATE, L" - Uploading %d%%", Percent);
		}
		else
		{
			Cloud__SetWide(Out, Cap, L" - Uploading...");
		}
		break;
	case CLOUD_UPLOAD_PROCESSING:
		Cloud__SetWide(Out, Cap, L" - Making web copy");
		break;
	case CLOUD_UPLOAD_READY:
		Cloud__SetWide(Out, Cap, L" - Uploaded");
		break;
	case CLOUD_UPLOAD_FAILED:
	case CLOUD_UPLOAD_FAILED_PROCESSING:
		Cloud__SetWide(Out, Cap, L" - Upload failed");
		break;
	case CLOUD_UPLOAD_PAUSED:
		Cloud__SetWide(Out, Cap, L" - Upload paused");
		break;
	}
}

// Called from WM_CLOSE and the tray Exit command. Returns TRUE when the close
// request has been handled (stay open, or exit after pausing/cancelling);
// returns FALSE when the caller should destroy the window as usual.
static BOOL Cloud__HandleClose(HWND Owner)
{
	if (!gCloudLockReady || gCliOneShot) return FALSE;
	BOOL UploadActive = InterlockedCompareExchange(&gCloudWorkerRunning, 0, 0) != 0;
	if (!UploadActive)
	{
		if (InterlockedCompareExchange(&gCloudSignInActive, 0, 0) != 0) InterlockedExchange(&gCloudSignInCancel, 1);
		return FALSE;
	}
	CloudDialogSnapshot S;
	Cloud__Snapshot(&S);
	WCHAR Text[1200];
	if (S.uploadState == CLOUD_UPLOAD_PROCESSING)
	{
		_snwprintf_s(Text, _countof(Text), _TRUNCATE,
			L"CamStudio is still making the web copy of \"%ls\".\n\nIf you exit now, the upload is paused and CamStudio will offer to resume it next time you open it.",
			S.jobTitle[0] ? S.jobTitle : L"recording");
	}
	else
	{
		int Percent = S.totalParts > 0 ? (int)((UINT64)S.partsDone * 100ULL / (UINT64)S.totalParts) : 0;
		_snwprintf_s(Text, _countof(Text), _TRUNCATE,
			L"An upload of \"%ls\" is still in progress (%d%%).\n\nIf you exit now, the upload is paused and CamStudio will offer to resume it next time you open it.",
			S.jobTitle[0] ? S.jobTitle : L"recording", Percent);
	}
	const WCHAR* Labels[3] = { L"Stay open", L"Exit and resume next launch", L"Cancel upload and exit" };
	const int Ids[3] = { 101, 102, 103 };
	int Choice = Cloud__ChoiceDialog(Owner, L"CamStudio Cloud", Text, Labels, Ids, 3, 0);
	if (Choice == 101 || Choice == 0) return TRUE;

	if (Choice == 102)
	{
		EnterCriticalSection(&gCloudLock);
		if (gCloudJobPath[0] && gCloudJobPhase[0])
		{
			if (gCloudUploadState == CLOUD_UPLOAD_PROCESSING)
				Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"processing");
			else
				Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"uploading");
			Cloud__SaveStateLocked();
		}
		Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Upload paused.");
		if (gCloudUploadState == CLOUD_UPLOAD_UPLOADING || gCloudUploadState == CLOUD_UPLOAD_PROCESSING)
			gCloudUploadState = CLOUD_UPLOAD_PAUSED;
		LeaveCriticalSection(&gCloudLock);
		InterlockedExchange(&gCloudPauseRequested, 1);
		DestroyWindow(Owner);
		return TRUE;
	}

	if (Choice == 103)
	{
		WCHAR VideoId[64] = { 0 };
		EnterCriticalSection(&gCloudLock);
		Cloud__SetWide(VideoId, _countof(VideoId), gCloudVideoId);
		InterlockedExchange(&gCloudCancelRequested, 1);
		Cloud__DeleteStateFile();
		Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Cancelling upload...");
		LeaveCriticalSection(&gCloudLock);
		Cloud__NotifySummary();
		BOOL WorkerStopped = TRUE;
		if (gCloudWorkerThread)
		{
			WorkerStopped = WaitForSingleObject(gCloudWorkerThread, 1500) == WAIT_OBJECT_0;
		}
		if (!WorkerStopped && VideoId[0])
		{
			// The worker is still inside a slow request; make a bounded
			// best-effort cancel call so the partial upload is removed now.
			Cloud__CancelRemoteUploadShort(VideoId);
		}
		DestroyWindow(Owner);
		return TRUE;
	}
	return TRUE;
}

// Logoff/shutdown query: persist the job as paused and ask the worker to stop
// without cancelling. Returning TRUE lets logoff continue.
static void Cloud__OnQueryEndSession(void)
{
	if (!gCloudLockReady || gCliOneShot) return;
	if (InterlockedCompareExchange(&gCloudSignInActive, 0, 0) != 0) InterlockedExchange(&gCloudSignInCancel, 1);
	BOOL WorkerActive = InterlockedCompareExchange(&gCloudWorkerRunning, 0, 0) != 0;
	if (!WorkerActive) return;
	EnterCriticalSection(&gCloudLock);
	if (gCloudJobPath[0] && gCloudJobPhase[0] &&
		(gCloudUploadState == CLOUD_UPLOAD_UPLOADING || gCloudUploadState == CLOUD_UPLOAD_PROCESSING))
	{
		if (gCloudUploadState == CLOUD_UPLOAD_PROCESSING)
			Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"processing");
		else
			Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"uploading");
		Cloud__SaveStateLocked();
	}
	Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Upload paused.");
	if (gCloudUploadState == CLOUD_UPLOAD_UPLOADING || gCloudUploadState == CLOUD_UPLOAD_PROCESSING)
		gCloudUploadState = CLOUD_UPLOAD_PAUSED;
	LeaveCriticalSection(&gCloudLock);
	InterlockedExchange(&gCloudPauseRequested, 1);
}

static void Cloud__OnEndSession(void)
{
	if (!gCloudLockReady || gCliOneShot) return;
	if (InterlockedCompareExchange(&gCloudSignInActive, 0, 0) != 0) InterlockedExchange(&gCloudSignInCancel, 1);
}

// Launch prompt: if an unfinished upload was saved, ask Resume/Discard and do
// not upload anything until the user chooses Resume.
static void Cloud__HandleResumePrompt(HWND Window)
{
	if (!gCloudLockReady || gCliOneShot) return;
	if (gCloudDialog != NULL && IsWindow(gCloudDialog)) return;
	int Choice = Cloud__PromptResumeIfNeeded(Window);
	if (Choice == 1)
	{
		Cloud__ShowDialog(Window);
	}
	else if (Choice == 2)
	{
		Tray__RefreshStatus();
	}
}

static void Cloud__Init(void)
{
	if (gCloudLockReady) return;
	InitializeCriticalSection(&gCloudLock);
	InitializeCriticalSection(&gCloudAuthLock);
	gCloudAuthLockReady = TRUE;
	gCloudLockReady = TRUE;
	WSADATA Wsa;
	gCloudWsaReady = WSAStartup(MAKEWORD(2, 2), &Wsa) == 0;
	gCloudUploadState = CLOUD_UPLOAD_IDLE;
	gCloudHasSession = FALSE;
	gCloudAccessToken[0] = 0;
	gCloudRefreshToken[0] = 0;
	gCloudAccountEmail[0] = 0;
	gCloudStateDirReady = FALSE;
	Cloud__LoadHistory();
	BOOL LoadedState = Cloud__LoadState();
	if (!LoadedState)
	{
		// Corrupt, unsupported or partial state file: start clean rather than
		// prompting forever.
		Cloud__ClearJobFieldsLocked();
	}
	// Reading Credential Manager does not touch the network.
	WCHAR Email[256] = { 0 }, Refresh[512] = { 0 };
	if (Cloud__LoadCredential(Email, _countof(Email), Refresh, _countof(Refresh)))
	{
		Cloud__SetWide(gCloudAccountEmail, _countof(gCloudAccountEmail), Email);
		Cloud__SetWide(gCloudRefreshToken, _countof(gCloudRefreshToken), Refresh);
		gCloudHasSession = TRUE;
	}
	SecureZeroMemory(Refresh, sizeof(Refresh));
	if (LoadedState && gWindow)
	{
		PostMessageW(gWindow, WM_CAMSTUDIO_CLOUD_PROMPT, 0, 0);
	}
}

static void Cloud__Shutdown(void)
{
	if (!gCloudLockReady) return;
	InterlockedExchange(&gCloudSignInCancel, 1);
	BOOL CancelRequested = InterlockedCompareExchange(&gCloudCancelRequested, 0, 0) != 0;
	BOOL WorkerActive = InterlockedCompareExchange(&gCloudWorkerRunning, 0, 0) != 0;
	if (WorkerActive) InterlockedExchange(&gCloudPauseRequested, 1);

	// Make sure an unfinished job is saved as paused (never auto-cancelled by
	// shutdown); a cancel-and-exit keeps the job cancelled.
	if (!CancelRequested)
	{
		EnterCriticalSection(&gCloudLock);
		if (gCloudJobPath[0] && gCloudJobPhase[0] &&
			(gCloudUploadState == CLOUD_UPLOAD_UPLOADING || gCloudUploadState == CLOUD_UPLOAD_PROCESSING))
		{
			if (gCloudUploadState == CLOUD_UPLOAD_PROCESSING)
				Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"processing");
			else
				Cloud__SetWide(gCloudJobPhase, _countof(gCloudJobPhase), L"uploading");
			Cloud__SaveStateLocked();
			Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Upload paused.");
			gCloudUploadState = CLOUD_UPLOAD_PAUSED;
		}
		LeaveCriticalSection(&gCloudLock);
	}

	BOOL WorkersStopped = TRUE;
	if (gCloudSignInThread)
	{
		if (WaitForSingleObject(gCloudSignInThread, 1000) == WAIT_TIMEOUT) WorkersStopped = FALSE;
		CloseHandle(gCloudSignInThread);
		gCloudSignInThread = NULL;
	}
	if (gCloudWorkerThread)
	{
		if (WaitForSingleObject(gCloudWorkerThread, 2000) == WAIT_TIMEOUT) WorkersStopped = FALSE;
		CloseHandle(gCloudWorkerThread);
		gCloudWorkerThread = NULL;
	}
	if (gCloudMeThread)
	{
		if (WaitForSingleObject(gCloudMeThread, 500) == WAIT_TIMEOUT) WorkersStopped = FALSE;
		CloseHandle(gCloudMeThread);
		gCloudMeThread = NULL;
	}
	if (gCloudSignOutThread)
	{
		if (WaitForSingleObject(gCloudSignOutThread, 500) == WAIT_TIMEOUT) WorkersStopped = FALSE;
		CloseHandle(gCloudSignOutThread);
		gCloudSignOutThread = NULL;
	}
	if (gCloudCancelThread)
	{
		if (WaitForSingleObject(gCloudCancelThread, 500) == WAIT_TIMEOUT) WorkersStopped = FALSE;
		CloseHandle(gCloudCancelThread);
		gCloudCancelThread = NULL;
	}
	// If any worker is still inside a network call, leave the lock/Winsock
	// state allocated and let process exit reclaim it. Deleting it under a
	// live thread would crash during shutdown.
	if (!WorkersStopped) return;
	if (gCloudWsaReady)
	{
		WSACleanup();
		gCloudWsaReady = FALSE;
	}
	SecureZeroMemory(gCloudAccessToken, sizeof(gCloudAccessToken));
	SecureZeroMemory(gCloudRefreshToken, sizeof(gCloudRefreshToken));
	DeleteCriticalSection(&gCloudAuthLock);
	gCloudAuthLockReady = FALSE;
	DeleteCriticalSection(&gCloudLock);
	gCloudLockReady = FALSE;
}

static void Cloud__GetSummaryLine(WCHAR* Out, size_t Cap)
{
	Out[0] = 0;
	if (!gCloudLockReady) return;
	EnterCriticalSection(&gCloudLock);
	int State = gCloudUploadState;
	int PartsDone = gCloudPartsDone;
	int TotalParts = gCloudTotalParts;
	BOOL SameFile = gCloudJobPath[0] && gSummaryPath[0] && _wcsicmp(gCloudJobPath, gSummaryPath) == 0;
	LeaveCriticalSection(&gCloudLock);

	switch (State)
	{
	case CLOUD_UPLOAD_UPLOADING:
		if (TotalParts > 0)
			_snwprintf_s(Out, Cap, _TRUNCATE, L"Cloud: Uploading %d%%", (int)((UINT64)PartsDone * 100ULL / (UINT64)TotalParts));
		else
			Cloud__SetWide(Out, Cap, L"Cloud: Starting upload...");
		break;
	case CLOUD_UPLOAD_PROCESSING:
		Cloud__SetWide(Out, Cap, L"Cloud: Making web copy...");
		break;
	case CLOUD_UPLOAD_READY:
		if (SameFile) Cloud__SetWide(Out, Cap, L"Cloud: Ready - open Upload... to copy the link");
		break;
	case CLOUD_UPLOAD_FAILED:
	case CLOUD_UPLOAD_FAILED_PROCESSING:
		if (SameFile) Cloud__SetWide(Out, Cap, L"Cloud: Upload failed - open Upload... for details");
		break;
	case CLOUD_UPLOAD_PAUSED:
		if (SameFile) Cloud__SetWide(Out, Cap, L"Cloud: Upload paused - open Upload... to resume");
		break;
	case CLOUD_UPLOAD_CANCELLED:
		if (SameFile) Cloud__SetWide(Out, Cap, L"Cloud: Upload cancelled");
		break;
	}
}

static void Cloud__RefreshSummaryWindow(HWND SummaryWindow)
{
	if (!SummaryWindow || !IsWindow(SummaryWindow)) return;
	Recording__BuildSummaryText(&gRecordingResult, gCloudSummaryManifestWritten, gSummaryText, _countof(gSummaryText));
	SetDlgItemTextW(SummaryWindow, ID_SUMMARY_TEXT, gSummaryText);
}
