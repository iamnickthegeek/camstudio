#pragma once

// CamStudio Cloud upload support (M2 vertical slice).
// This file is included once from camstudio.c after all shared helpers are
// defined. It uses WinHTTP, Windows Credential Manager and Winsock loopback
// only; no third-party libraries and no INI settings.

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
static HANDLE gCloudWorkerThread;
static int gCloudUploadState;
static WCHAR gCloudVideoId[64];
static WCHAR gCloudJobTitle[160];
static WCHAR gCloudJobDescription[2048];
static WCHAR gCloudJobPath[MAX_PATH];
static BOOL gCloudJobPublic;
static BOOL gCloudJobAllowDownload;
static UINT64 gCloudJobSizeBytes;
static UINT64 gCloudJobDurationMs;
static DWORD gCloudJobWidth;
static DWORD gCloudJobHeight;
static int gCloudTotalParts;
static int gCloudPartsDone;
static WCHAR gCloudUploadStatus[256];
static WCHAR gCloudUploadError[512];
static WCHAR gCloudShareUrl[512];
static WCHAR gCloudEmbedUrl[512];
static WCHAR gCloudEmbedCode[1024];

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

static BOOL Cloud__HttpRequest(LPCWSTR Method, LPCWSTR Path, LPCWSTR Bearer, LPCWSTR ContentType,
	const void* Body, DWORD BodyLen, CloudHttpResponse* Out)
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
	WinHttpSetTimeouts(Session, 30000, 30000, 60000, 120000);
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
}

// Gets a valid access token into Out. Refreshes via the refresh token in
// Credential Manager when the in-memory access token is absent or near expiry.
static BOOL Cloud__EnsureAccessToken(WCHAR* Out, size_t OutCap)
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
	}
	Cloud__HttpFree(&Response);
	SecureZeroMemory(Refresh, sizeof(Refresh));
	SecureZeroMemory(RequestBody, sizeof(RequestBody));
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
// Upload worker
// ---------------------------------------------------------------------------

static void Cloud__SetUploadState(int State)
{
	EnterCriticalSection(&gCloudLock);
	gCloudUploadState = State;
	LeaveCriticalSection(&gCloudLock);
	Cloud__NotifySummary();
}

static void Cloud__SetUploadError(LPCWSTR Text)
{
	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(gCloudUploadError, _countof(gCloudUploadError), Text);
	Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"");
	gCloudUploadState = CLOUD_UPLOAD_FAILED;
	LeaveCriticalSection(&gCloudLock);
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
	UINT64 SizeBytes = 0, DurationMs = 0;
	DWORD Width = 0, Height = 0;
	HANDLE File = INVALID_HANDLE_VALUE;
	BYTE* PartBuffer = NULL;
	BOOL Ok = FALSE;

	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(Title, _countof(Title), gCloudJobTitle);
	Cloud__SetWide(Description, _countof(Description), gCloudJobDescription);
	Cloud__SetWide(Path, _countof(Path), gCloudJobPath);
	IsPublic = gCloudJobPublic;
	AllowDownload = gCloudJobAllowDownload;
	SizeBytes = gCloudJobSizeBytes;
	DurationMs = gCloudJobDurationMs;
	Width = gCloudJobWidth;
	Height = gCloudJobHeight;
	Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Starting upload...");
	gCloudUploadError[0] = 0;
	gCloudVideoId[0] = 0;
	gCloudShareUrl[0] = 0;
	gCloudEmbedUrl[0] = 0;
	gCloudEmbedCode[0] = 0;
	gCloudTotalParts = 0;
	gCloudPartsDone = 0;
	LeaveCriticalSection(&gCloudLock);

	if (!Cloud__EnsureAccessToken(Token, _countof(Token)))
	{
		Cloud__SetUploadError(L"Your session has expired. Close this window and sign in again.");
		goto done;
	}

	// Build create-upload JSON.
	char CreateBody[16384];
	ZeroMemory(CreateBody, sizeof(CreateBody));
	size_t Pos = 0;
	#define CLOUD_APPEND_LIT(s) do { size_t _n = strlen(s); if (Pos + _n < sizeof(CreateBody)) { CopyMemory(CreateBody + Pos, (s), _n); Pos += _n; } } while (0)
	#define CLOUD_APPEND_JSON_TEXT(label, text) do { \
		CLOUD_APPEND_LIT(label); CLOUD_APPEND_LIT("\""); \
		char* _u = NULL; DWORD _ul = 0; \
		if (Cloud__WideToUtf8Alloc((text), &_u, &_ul)) { \
			for (DWORD _i = 0; _i < _ul && Pos + 8 < sizeof(CreateBody); _i++) { \
				unsigned char _c = (unsigned char)_u[_i]; \
				if (_c == '"' || _c == '\\') { CreateBody[Pos++] = '\\'; CreateBody[Pos++] = (char)_c; } \
				else if (_c == '\n') { CreateBody[Pos++] = '\\'; CreateBody[Pos++] = 'n'; } \
				else if (_c == '\r') { CreateBody[Pos++] = '\\'; CreateBody[Pos++] = 'r'; } \
				else if (_c == '\t') { CreateBody[Pos++] = '\\'; CreateBody[Pos++] = 't'; } \
				else if (_c < 0x20) { Pos += (size_t)_snprintf_s(CreateBody + Pos, sizeof(CreateBody) - Pos, _TRUNCATE, "\\u%04x", _c); } \
				else CreateBody[Pos++] = (char)_c; \
			} \
			HeapFree(GetProcessHeap(), 0, _u); \
		} \
		CLOUD_APPEND_LIT("\""); \
	} while (0)

	CLOUD_APPEND_LIT("{\"title\":");
	{
		CLOUD_APPEND_JSON_TEXT("", Title);
		CLOUD_APPEND_LIT(",\"description\":");
		CLOUD_APPEND_JSON_TEXT("", Description);
		Pos += (size_t)_snprintf_s(CreateBody + Pos, sizeof(CreateBody) - Pos, _TRUNCATE,
			",\"size_bytes\":%llu,\"duration_ms\":%llu,\"width\":%u,\"height\":%u}",
			(unsigned long long)SizeBytes, (unsigned long long)DurationMs, (unsigned)Width, (unsigned)Height);
	}
	#undef CLOUD_APPEND_JSON_TEXT
	#undef CLOUD_APPEND_LIT

	CloudHttpResponse Response = { 0 };
	BOOL Created = FALSE;
	for (int Attempt = 0; Attempt < 2 && !Created; Attempt++)
	{
		if (!Cloud__HttpRequest(L"POST", L"/api/desktop/uploads", Token, L"application/json", CreateBody, (DWORD)Pos, &Response))
		{
			Cloud__SetUploadError(L"Could not reach the cloud service. Check your internet connection and try again.");
			Cloud__HttpFree(&Response);
			goto done;
		}
		if (Response.status == 401)
		{
			Cloud__HttpFree(&Response);
			if (Cloud__EnsureAccessToken(Token, _countof(Token)) && Attempt == 0) continue;
			Cloud__SetUploadError(L"Your session has expired. Close this window and sign in again.");
			goto done;
		}
		if (Response.status == 201 && Response.body)
		{
			long long TotalParts = 0;
			Cloud__JsonGetString(Response.body, "\"video_id\"", VideoId, _countof(VideoId));
			Cloud__JsonGetInt64(Response.body, "\"total_parts\"", &TotalParts);
			if (VideoId[0] && TotalParts > 0)
			{
				EnterCriticalSection(&gCloudLock);
				Cloud__SetWide(gCloudVideoId, _countof(gCloudVideoId), VideoId);
				gCloudTotalParts = (int)TotalParts;
				gCloudPartsDone = 0;
				LeaveCriticalSection(&gCloudLock);
				Created = TRUE;
			}
		}
		if (!Created)
		{
			if (Response.status == 409 && Response.body && strstr(Response.body, "active_upload_exists"))
			{
				Cloud__SetUploadError(L"Another upload is already in progress for this account. Wait for it to finish, then try again.");
			}
			else
			{
				WCHAR ErrorText[512] = { 0 };
				Cloud__HttpErrorMessage(&Response, ErrorText, _countof(ErrorText));
				Cloud__SetUploadError(ErrorText);
			}
		}
		Cloud__HttpFree(&Response);
		if (!Created) goto done;
	}

	File = CreateFileW(Path, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_SEQUENTIAL_SCAN, NULL);
	if (File == INVALID_HANDLE_VALUE)
	{
		Cloud__SetUploadError(L"Could not open the recording file. It may have been moved or deleted.");
		goto done;
	}
	PartBuffer = (BYTE*)HeapAlloc(GetProcessHeap(), 0, CLOUD_PART_SIZE);
	if (!PartBuffer)
	{
		Cloud__SetUploadError(L"Not enough memory to upload.");
		goto done;
	}

	int TotalParts = 0;
	EnterCriticalSection(&gCloudLock);
	TotalParts = gCloudTotalParts;
	LeaveCriticalSection(&gCloudLock);

	for (int Part = 1; Part <= TotalParts; Part++)
	{
		if (InterlockedCompareExchange(&gCloudCancelRequested, 0, 0) != 0)
		{
			Cloud__CancelRemoteUpload(VideoId);
			Cloud__SetUploadState(CLOUD_UPLOAD_CANCELLED);
			Ok = TRUE;
			goto done;
		}

		UINT64 Offset = (UINT64)(Part - 1) * (UINT64)CLOUD_PART_SIZE;
		DWORD PartLen = (DWORD)((SizeBytes - Offset) < (UINT64)CLOUD_PART_SIZE ? (SizeBytes - Offset) : (UINT64)CLOUD_PART_SIZE);
		LARGE_INTEGER FilePos;
		FilePos.QuadPart = (LONGLONG)Offset;
		if (!SetFilePointerEx(File, FilePos, NULL, FILE_BEGIN))
		{
			Cloud__SetUploadError(L"Could not read the recording file.");
			goto done;
		}
		DWORD Read = 0;
		if (!ReadFile(File, PartBuffer, PartLen, &Read, NULL) || Read != PartLen)
		{
			Cloud__SetUploadError(L"Could not read the recording file. It may have changed during upload.");
			goto done;
		}

		WCHAR PartPath[160];
		_snwprintf_s(PartPath, _countof(PartPath), _TRUNCATE, L"/api/desktop/uploads/%ls/parts/%d", VideoId, Part);
		BOOL PartOk = FALSE;
		for (int Attempt = 0; Attempt < 4 && !PartOk; Attempt++)
		{
			CloudHttpResponse PartResponse = { 0 };
			if (!Cloud__HttpRequest(L"PUT", PartPath, Token, L"application/octet-stream", PartBuffer, PartLen, &PartResponse))
			{
				if (Attempt < 3) { Sleep(1500); continue; }
				Cloud__SetUploadError(L"Upload was interrupted. Check your connection and try again.");
				Cloud__HttpFree(&PartResponse);
				goto done;
			}
			if (PartResponse.status == 200) { PartOk = TRUE; }
			else if (PartResponse.status == 401)
			{
				Cloud__HttpFree(&PartResponse);
				if (Cloud__EnsureAccessToken(Token, _countof(Token)) && Attempt < 3) continue;
				Cloud__SetUploadError(L"Your session has expired. Close this window and sign in again.");
				goto done;
			}
			else if (PartResponse.status >= 500 && Attempt < 3)
			{
				Cloud__HttpFree(&PartResponse);
				Sleep(1500);
				continue;
			}
			else
			{
				WCHAR ErrorText[512] = { 0 };
				Cloud__HttpErrorMessage(&PartResponse, ErrorText, _countof(ErrorText));
				Cloud__SetUploadError(ErrorText);
				Cloud__HttpFree(&PartResponse);
				goto done;
			}
			Cloud__HttpFree(&PartResponse);
		}
		if (!PartOk) goto done;

		EnterCriticalSection(&gCloudLock);
		gCloudPartsDone = Part;
		gCloudTotalParts = TotalParts;
		int Percent = (int)((UINT64)Part * 100ULL / (UINT64)TotalParts);
		_snwprintf_s(gCloudUploadStatus, _countof(gCloudUploadStatus), _TRUNCATE, L"Uploading %d%% (part %d of %d)", Percent, Part, TotalParts);
		LeaveCriticalSection(&gCloudLock);
		Cloud__NotifySummary();
	}

	if (InterlockedCompareExchange(&gCloudCancelRequested, 0, 0) != 0)
	{
		Cloud__CancelRemoteUpload(VideoId);
		Cloud__SetUploadState(CLOUD_UPLOAD_CANCELLED);
		Ok = TRUE;
		goto done;
	}

	// Ask the server to complete the upload and start making the web copy.
	{
		WCHAR CompletePath[160];
		_snwprintf_s(CompletePath, _countof(CompletePath), _TRUNCATE, L"/api/desktop/uploads/%ls/complete", VideoId);
		for (int Attempt = 0; Attempt < 3; Attempt++)
		{
			if (!Cloud__HttpRequest(L"POST", CompletePath, Token, NULL, NULL, 0, &Response))
			{
				if (Attempt < 2) { Sleep(2000); continue; }
				Cloud__SetUploadError(L"Upload finished, but the cloud service could not be reached to start processing. Try again later.");
				Cloud__HttpFree(&Response);
				goto done;
			}
			if (Response.status == 401)
			{
				Cloud__HttpFree(&Response);
				if (Cloud__EnsureAccessToken(Token, _countof(Token)) && Attempt < 2) continue;
				Cloud__SetUploadError(L"Your session has expired. Close this window and sign in again.");
				goto done;
			}
			if (Response.status == 200 || Response.status == 202) break;
			if (Response.status >= 500 && Attempt < 2)
			{
				Cloud__HttpFree(&Response);
				Sleep(2000);
				continue;
			}
			{
				WCHAR ErrorText[512] = { 0 };
				Cloud__HttpErrorMessage(&Response, ErrorText, _countof(ErrorText));
				Cloud__SetUploadError(ErrorText);
				Cloud__HttpFree(&Response);
				goto done;
			}
		}
	}

	Cloud__SetUploadState(CLOUD_UPLOAD_PROCESSING);
	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Making the web copy...");
	LeaveCriticalSection(&gCloudLock);
	Cloud__NotifySummary();

	// Poll status until ready or failed.
	{
		WCHAR StatusPath[160];
		_snwprintf_s(StatusPath, _countof(StatusPath), _TRUNCATE, L"/api/desktop/uploads/%ls", VideoId);
		ULONGLONG StartTick = GetTickCount64();
		BOOL Ready = FALSE;
		while (!Ready && (GetTickCount64() - StartTick) < 15ULL * 60ULL * 1000ULL)
		{
			if (InterlockedCompareExchange(&gCloudCancelRequested, 0, 0) != 0)
			{
				Cloud__CancelRemoteUpload(VideoId);
				Cloud__SetUploadState(CLOUD_UPLOAD_CANCELLED);
				Ok = TRUE;
				goto done;
			}
			if (!Cloud__HttpRequest(L"GET", StatusPath, Token, NULL, NULL, 0, &Response))
			{
				Sleep(3000);
				continue;
			}
			if (Response.status == 401)
			{
				Cloud__HttpFree(&Response);
				if (Cloud__EnsureAccessToken(Token, _countof(Token))) continue;
				Cloud__SetUploadError(L"Your session has expired. Close this window and sign in again.");
				goto done;
			}
			if (Response.status == 200 && Response.body)
			{
				WCHAR State[32] = { 0 };
				Cloud__JsonGetString(Response.body, "\"status\"", State, _countof(State));
				if (StrCmpW(State, L"ready") == 0)
				{
					WCHAR Share[512] = { 0 }, Embed[512] = { 0 };
					Cloud__JsonGetString(Response.body, "\"playback_url\"", Share, _countof(Share));
					Cloud__JsonGetString(Response.body, "\"embed_url\"", Embed, _countof(Embed));
					EnterCriticalSection(&gCloudLock);
					Cloud__SetWide(gCloudShareUrl, _countof(gCloudShareUrl), Share);
					Cloud__SetWide(gCloudEmbedUrl, _countof(gCloudEmbedUrl), Embed);
					_snwprintf_s(gCloudEmbedCode, _countof(gCloudEmbedCode), _TRUNCATE,
						L"<iframe src=\"%ls\" style=\"width:100%%;aspect-ratio:16/9;border:0\" allow=\"autoplay; encrypted-media; picture-in-picture; fullscreen\" allowfullscreen></iframe>", Embed);
					Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Ready to share.");
					gCloudUploadState = CLOUD_UPLOAD_READY;
					LeaveCriticalSection(&gCloudLock);
					Cloud__NotifySummary();
					Ready = TRUE;
					Ok = TRUE;
				}
				else if (StrCmpW(State, L"failed") == 0 || StrCmpW(State, L"rejected") == 0)
				{
					WCHAR ErrorText[512] = { 0 };
					if (StrCmpW(State, L"rejected") == 0)
						Cloud__SetWide(ErrorText, _countof(ErrorText), L"The recording is longer than the 60-minute limit and was not published.");
					else
						Cloud__SetWide(ErrorText, _countof(ErrorText), L"The cloud service could not make a web copy of this recording. The local file was not changed.");
					Cloud__SetUploadError(ErrorText);
					Cloud__HttpFree(&Response);
					goto done;
				}
			}
			Cloud__HttpFree(&Response);
			if (!Ready) Sleep(3000);
		}
		if (!Ready)
		{
			Cloud__SetUploadError(L"Timed out waiting for the web copy. Check the cloud page later or try again.");
			goto done;
		}
	}

done:
	if (PartBuffer) HeapFree(GetProcessHeap(), 0, PartBuffer);
	if (File != INVALID_HANDLE_VALUE) CloseHandle(File);
	SecureZeroMemory(Token, sizeof(Token));
	SecureZeroMemory(CreateBody, sizeof(CreateBody));
	InterlockedExchange(&gCloudWorkerRunning, 0);
	Cloud__NotifySummary();
	return 0;
}

static BOOL Cloud__CancelRemoteUpload(LPCWSTR VideoId)
{
	if (VideoId == NULL || !VideoId[0]) return FALSE;
	WCHAR Token[512] = { 0 };
	if (!Cloud__EnsureAccessToken(Token, _countof(Token))) return FALSE;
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

static void Cloud__StartUploadFromControls(HWND Dialog)
{
	if (InterlockedCompareExchange(&gCloudWorkerRunning, 0, 0) != 0)
	{
		MessageBoxW(Dialog, L"An upload is already running.", L"CamStudio Cloud", MB_ICONINFORMATION);
		return;
	}
	WCHAR Title[160] = { 0 }, Description[2048] = { 0 };
	GetDlgItemTextW(Dialog, ID_CLOUD_TITLE, Title, _countof(Title));
	GetDlgItemTextW(Dialog, ID_CLOUD_DESC, Description, _countof(Description));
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

	if (gSummaryPath[0] == 0)
	{
		MessageBoxW(Dialog, L"No saved recording is selected.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}
	WIN32_FILE_ATTRIBUTE_DATA Attributes;
	if (!GetFileAttributesExW(gSummaryPath, GetFileExInfoStandard, &Attributes))
	{
		MessageBoxW(Dialog, L"The recording file could not be found. It may have been moved or deleted.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}
	ULARGE_INTEGER Size;
	Size.LowPart = Attributes.nFileSizeLow;
	Size.HighPart = Attributes.nFileSizeHigh;
	if (Size.QuadPart == 0 || Size.QuadPart > CLOUD_MAX_FILE_BYTES)
	{
		MessageBoxW(Dialog, L"This recording is larger than the 2 GB beta upload limit.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}
	UINT64 Duration = gRecordingResult.DurationMs;
	if (Duration == 0 || Duration > CLOUD_MAX_DURATION_MS)
	{
		MessageBoxW(Dialog, L"This recording is longer than the 60 minute beta upload limit.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}

	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(gCloudJobTitle, _countof(gCloudJobTitle), Title);
	Cloud__SetWide(gCloudJobDescription, _countof(gCloudJobDescription), Description);
	Cloud__SetWide(gCloudJobPath, _countof(gCloudJobPath), gSummaryPath);
	gCloudJobPublic = IsPublic;
	gCloudJobAllowDownload = AllowDownload;
	gCloudJobSizeBytes = Size.QuadPart;
	gCloudJobDurationMs = Duration;
	gCloudJobWidth = gRecordingResult.Width;
	gCloudJobHeight = gRecordingResult.Height;
	gCloudUploadState = CLOUD_UPLOAD_UPLOADING;
	gCloudTotalParts = 0;
	gCloudPartsDone = 0;
	Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Starting upload...");
	gCloudUploadError[0] = 0;
	gCloudShareUrl[0] = 0;
	gCloudEmbedUrl[0] = 0;
	gCloudEmbedCode[0] = 0;
	gCloudVideoId[0] = 0;
	LeaveCriticalSection(&gCloudLock);

	if (gCloudWorkerThread)
	{
		WaitForSingleObject(gCloudWorkerThread, 0);
		CloseHandle(gCloudWorkerThread);
		gCloudWorkerThread = NULL;
	}
	InterlockedExchange(&gCloudCancelRequested, 0);
	InterlockedExchange(&gCloudWorkerRunning, 1);
	Cloud__NotifySummary();
	HANDLE Thread = CreateThread(NULL, 0, Cloud__UploadThreadProc, NULL, 0, NULL);
	if (!Thread)
	{
		InterlockedExchange(&gCloudWorkerRunning, 0);
		Cloud__SetUploadError(L"Could not start the upload worker.");
	}
	else
	{
		gCloudWorkerThread = Thread;
	}
}

static void Cloud__DiscardCurrentUpload(HWND Dialog)
{
	if (InterlockedCompareExchange(&gCloudWorkerRunning, 0, 0) != 0)
	{
		MessageBoxW(Dialog, L"Cancel the active upload first.", L"CamStudio Cloud", MB_ICONINFORMATION);
		return;
	}
	WCHAR VideoId[64] = { 0 };
	EnterCriticalSection(&gCloudLock);
	Cloud__SetWide(VideoId, _countof(VideoId), gCloudVideoId);
	LeaveCriticalSection(&gCloudLock);
	if (VideoId[0] && !Cloud__CancelRemoteUpload(VideoId))
	{
		MessageBoxW(Dialog, L"Could not delete the cloud copy. Check your connection and try again.", L"CamStudio Cloud", MB_ICONWARNING);
		return;
	}
	EnterCriticalSection(&gCloudLock);
	gCloudUploadState = CLOUD_UPLOAD_IDLE;
	gCloudVideoId[0] = 0;
	gCloudShareUrl[0] = 0;
	gCloudEmbedUrl[0] = 0;
	gCloudEmbedCode[0] = 0;
	gCloudPartsDone = 0;
	gCloudTotalParts = 0;
	gCloudUploadStatus[0] = 0;
	gCloudUploadError[0] = 0;
	LeaveCriticalSection(&gCloudLock);
	Cloud__NotifySummary();
}

// ---------------------------------------------------------------------------
// Dialog
// ---------------------------------------------------------------------------

static void Cloud__GetDefaultTitle(WCHAR* Out, size_t Cap)
{
	Out[0] = 0;
	if (gSummaryPath[0] == 0) return;
	const WCHAR* Name = PathFindFileNameW(gSummaryPath);
	if (!Name) return;
	Cloud__SetWide(Out, Cap, Name);
	WCHAR* Dot = wcsrchr(Out, L'.');
	if (Dot && Dot != Out) *Dot = 0;
	if (Out[0] == 0) Cloud__SetWide(Out, Cap, L"CamStudio recording");
}

typedef struct
{
	BOOL signedIn;
	WCHAR email[256];
	int uploadState;
	int partsDone;
	int totalParts;
	WCHAR uploadStatus[256];
	WCHAR uploadError[512];
	WCHAR videoId[64];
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
	S->uploadState = gCloudUploadState;
	S->partsDone = gCloudPartsDone;
	S->totalParts = gCloudTotalParts;
	Cloud__SetWide(S->uploadStatus, _countof(S->uploadStatus), gCloudUploadStatus);
	Cloud__SetWide(S->uploadError, _countof(S->uploadError), gCloudUploadError);
	Cloud__SetWide(S->videoId, _countof(S->videoId), gCloudVideoId);
	Cloud__SetWide(S->shareUrl, _countof(S->shareUrl), gCloudShareUrl);
	Cloud__SetWide(S->embedUrl, _countof(S->embedUrl), gCloudEmbedUrl);
	Cloud__SetWide(S->embedCode, _countof(S->embedCode), gCloudEmbedCode);
	S->signInActive = gCloudSignInActive != 0;
	Cloud__SetWide(S->signInStatus, _countof(S->signInStatus), gCloudSignInStatus);
	Cloud__SetWide(S->signInError, _countof(S->signInError), gCloudSignInError);
	LeaveCriticalSection(&gCloudLock);
}

static void Cloud__ShowCtl(HWND Dialog, int Id, BOOL Visible)
{
	HWND Control = GetDlgItem(Dialog, Id);
	if (Control)
	{
		ShowWindow(Control, Visible ? SW_SHOWNA : SW_HIDE);
		EnableWindow(Control, Visible);
	}
}

static void Cloud__RefreshDialog(HWND Dialog)
{
	CloudDialogSnapshot S;
	Cloud__Snapshot(&S);
	BOOL Idle = S.uploadState == CLOUD_UPLOAD_IDLE;
	BOOL Busy = S.uploadState == CLOUD_UPLOAD_UPLOADING || S.uploadState == CLOUD_UPLOAD_PROCESSING;
	BOOL Ready = S.uploadState == CLOUD_UPLOAD_READY;
	BOOL FailedOrCancelled = S.uploadState == CLOUD_UPLOAD_FAILED || S.uploadState == CLOUD_UPLOAD_CANCELLED;
	BOOL NotSignedIn = !S.signedIn;
	BOOL UploadForm = S.signedIn && Idle;

	WCHAR Status[1024] = { 0 };
	if (NotSignedIn)
	{
		if (S.signInError[0]) _snwprintf_s(Status, _countof(Status), _TRUNCATE, L"Sign in to upload. %ls", S.signInError);
		else if (S.signInActive) _snwprintf_s(Status, _countof(Status), _TRUNCATE, L"Sign in to upload. %ls", S.signInStatus[0] ? S.signInStatus : L"Waiting for sign-in in your browser...");
		else Cloud__SetWide(Status, _countof(Status), L"Sign in with your invited email address to upload this recording.");
	}
	else
	{
		_snwprintf_s(Status, _countof(Status), _TRUNCATE, L"Signed in as %ls.", S.email);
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

	Cloud__ShowCtl(Dialog, ID_CLOUD_PROGRESS, !Idle && !UploadForm);
	WCHAR Progress[1024] = { 0 };
	if (Busy)
	{
		if (S.totalParts > 0)
		{
			int Percent = (int)((UINT64)S.partsDone * 100ULL / (UINT64)S.totalParts);
			_snwprintf_s(Progress, _countof(Progress), _TRUNCATE, L"%ls\r\n%d%% complete (%d of %d parts).\r\nYou can close this window; the upload continues in the background.",
				S.uploadStatus[0] ? S.uploadStatus : L"Uploading...", Percent, S.partsDone, S.totalParts);
		}
		else
		{
			_snwprintf_s(Progress, _countof(Progress), _TRUNCATE, L"%ls\r\nYou can close this window; the upload continues in the background.",
				S.uploadStatus[0] ? S.uploadStatus : L"Starting upload...");
		}
	}
	else if (Ready)
	{
		_snwprintf_s(Progress, _countof(Progress), _TRUNCATE, L"Ready to share.\r\n%ls", S.shareUrl);
	}
	else if (S.uploadState == CLOUD_UPLOAD_FAILED)
	{
		_snwprintf_s(Progress, _countof(Progress), _TRUNCATE, L"Upload failed.\r\n%ls", S.uploadError[0] ? S.uploadError : L"Something went wrong.");
	}
	else if (S.uploadState == CLOUD_UPLOAD_CANCELLED)
	{
		Cloud__SetWide(Progress, _countof(Progress), L"Upload cancelled. The local recording was not changed.");
	}
	SetDlgItemTextW(Dialog, ID_CLOUD_PROGRESS, Progress);

	Cloud__ShowCtl(Dialog, ID_CLOUD_UPLOAD, UploadForm);
	Cloud__ShowCtl(Dialog, ID_CLOUD_CANCEL, Busy);
	Cloud__ShowCtl(Dialog, ID_CLOUD_COPY_LINK, Ready);
	Cloud__ShowCtl(Dialog, ID_CLOUD_COPY_EMBED, Ready);
	Cloud__ShowCtl(Dialog, ID_CLOUD_OPEN, Ready);
	Cloud__ShowCtl(Dialog, ID_CLOUD_DELETE, Ready || FailedOrCancelled);
	SetDlgItemTextW(Dialog, ID_CLOUD_DELETE, (Ready || S.videoId[0] != 0) ? L"Delete from cloud" : L"Try again");
}

static INT_PTR CALLBACK Cloud__DialogProc(HWND Dialog, UINT Message, WPARAM WParam, LPARAM LParam);

static void Cloud__ShowDialog(HWND Parent)
{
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

	CLOUD_ITEM("", ID_CLOUD_STATUS, CONTROL_STATIC, SS_LEFT | SS_NOPREFIX, 8, 8, 414, 30);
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
	// Progress section
	CLOUD_ITEM("", ID_CLOUD_PROGRESS, CONTROL_STATIC, SS_LEFT | SS_NOPREFIX, 8, 116, 414, 130);
	// Bottom row
	CLOUD_ITEM("Upload", ID_CLOUD_UPLOAD, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 8, 294, 70, 14);
	CLOUD_ITEM("Cancel upload", ID_CLOUD_CANCEL, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 8, 294, 80, 14);
	CLOUD_ITEM("Copy link", ID_CLOUD_COPY_LINK, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 8, 294, 70, 14);
	CLOUD_ITEM("Copy embed", ID_CLOUD_COPY_EMBED, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 82, 294, 80, 14);
	CLOUD_ITEM("Open page", ID_CLOUD_OPEN, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 166, 294, 64, 14);
	CLOUD_ITEM("Delete from cloud", ID_CLOUD_DELETE, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 234, 294, 92, 14);
	CLOUD_ITEM("Close", IDCANCEL, CONTROL_BUTTON, WS_TABSTOP | BS_PUSHBUTTON, 332, 294, 90, 14);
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
	{
		WCHAR Title[160] = { 0 };
		Cloud__GetDefaultTitle(Title, _countof(Title));
		SetDlgItemTextW(Dialog, ID_CLOUD_TITLE, Title);
		CheckRadioButton(Dialog, ID_CLOUD_UNLISTED, ID_CLOUD_PUBLIC, ID_CLOUD_UNLISTED);
		SetTimer(Dialog, ID_CLOUD_TIMER, 250, NULL);
		Cloud__RefreshDialog(Dialog);
		return TRUE;
	}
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
			if (S.uploadState == CLOUD_UPLOAD_UPLOADING || S.uploadState == CLOUD_UPLOAD_PROCESSING)
			{
				InterlockedExchange(&gCloudCancelRequested, 1);
				EnterCriticalSection(&gCloudLock);
				Cloud__SetWide(gCloudUploadStatus, _countof(gCloudUploadStatus), L"Cancelling upload...");
				LeaveCriticalSection(&gCloudLock);
			}
			Cloud__RefreshDialog(Dialog);
			return TRUE;
		}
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
			Cloud__DiscardCurrentUpload(Dialog);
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
		if (gCloudSignInActive) InterlockedExchange(&gCloudSignInCancel, 1);
		return TRUE;
	}
	return FALSE;
}

// ---------------------------------------------------------------------------
// Hooks used by camstudio.c
// ---------------------------------------------------------------------------

static void Cloud__Init(void)
{
	if (gCloudLockReady) return;
	InitializeCriticalSection(&gCloudLock);
	gCloudLockReady = TRUE;
	WSADATA Wsa;
	gCloudWsaReady = WSAStartup(MAKEWORD(2, 2), &Wsa) == 0;
	gCloudUploadState = CLOUD_UPLOAD_IDLE;
	gCloudHasSession = FALSE;
	gCloudAccessToken[0] = 0;
	gCloudRefreshToken[0] = 0;
	gCloudAccountEmail[0] = 0;
	// Reading Credential Manager does not touch the network.
	WCHAR Email[256] = { 0 }, Refresh[512] = { 0 };
	if (Cloud__LoadCredential(Email, _countof(Email), Refresh, _countof(Refresh)))
	{
		Cloud__SetWide(gCloudAccountEmail, _countof(gCloudAccountEmail), Email);
		Cloud__SetWide(gCloudRefreshToken, _countof(gCloudRefreshToken), Refresh);
		gCloudHasSession = TRUE;
	}
	SecureZeroMemory(Refresh, sizeof(Refresh));
}

static void Cloud__Shutdown(void)
{
	if (!gCloudLockReady) return;
	InterlockedExchange(&gCloudSignInCancel, 1);
	InterlockedExchange(&gCloudCancelRequested, 1);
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
	// If a network call is still inside a worker, leave the lock/Winsock state
	// allocated and let process exit reclaim it. Deleting it under a live thread
	// would crash during shutdown.
	if (!WorkersStopped) return;
	if (gCloudWsaReady)
	{
		WSACleanup();
		gCloudWsaReady = FALSE;
	}
	SecureZeroMemory(gCloudAccessToken, sizeof(gCloudAccessToken));
	SecureZeroMemory(gCloudRefreshToken, sizeof(gCloudRefreshToken));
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
		if (SameFile) Cloud__SetWide(Out, Cap, L"Cloud: Upload failed - open Upload... for details");
		break;
	case CLOUD_UPLOAD_CANCELLED:
		if (SameFile) Cloud__SetWide(Out, Cap, L"Cloud: Upload cancelled");
		break;
	}
}

static void Cloud__OpenFromSummary(HWND Window)
{
	Cloud__ShowDialog(Window);
}

static void Cloud__RefreshSummaryWindow(HWND SummaryWindow)
{
	if (!SummaryWindow || !IsWindow(SummaryWindow)) return;
	Recording__BuildSummaryText(&gRecordingResult, gCloudSummaryManifestWritten, gSummaryText, _countof(gSummaryText));
	SetDlgItemTextW(SummaryWindow, ID_SUMMARY_TEXT, gSummaryText);
}
