#pragma once

#include "camstudio.h"
#include <audioclient.h>

//
// interface
//

typedef struct
{
	IAudioClient* PlayClient;
	IAudioClient* RecordClient;
	IAudioCaptureClient* CaptureClient;
	WAVEFORMATEX* Format;
	uint64_t StartQpc;
	uint64_t StartPos;
	uint64_t Freq;
	bool UseDeviceTimestamp;
	bool CheckDeviceTimestamp;

	bool Stop;
	HANDLE Event;
	HANDLE Thread;

	uint8_t* Buffer;
	uint32_t BufferSize;
	_Atomic(uint32_t) BufferRead;
	_Atomic(uint32_t) BufferWrite;
	// Always maintained, not only in diagnostics builds: a release build must
	// be able to account for dropped audio (B9).
	_Atomic(uint64_t) OverflowCount;
	_Atomic(uint64_t) NearOverflowCount;
	_Atomic(uint32_t) MaxBufferedBytes;
	// Peak absolute sample in the last blocks, scaled 0..1000000. The capture
	// thread updates it as data arrives, so a meter can read it without
	// consuming the ring. Reading resets it; a recording that is never polled
	// keeps the peak for the whole session.
	_Atomic(uint32_t) PeakLevel;
}
AudioCapture;

typedef struct
{
	void* Samples;
	size_t Count;
	uint64_t Time; // compatible with QPC
}
AudioCaptureData;

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
typedef struct
{
	uint64_t OverflowCount;
	uint64_t NearOverflowCount;
	uint32_t MaxBufferedBytes;
}
AudioCaptureDiagnostics;
#endif

static bool AudioCapture_CanCaptureApplicationLocal(void);

// make sure CoInitializeEx has been called before calling Start()
static bool AudioCapture_Start(AudioCapture* Capture, HWND ApplicationWindow);
// Start endpoint loopback with an explicit capture format (PreferredFormat
// NULL = the endpoint mix format). Used by the Application Local Audio fallback
// so both streams share the encoder's format.
static bool AudioCapture_StartEndpoint(AudioCapture* Capture, const WAVEFORMATEX* PreferredFormat);
static void AudioCapture_Stop(AudioCapture* Capture);
static void AudioCapture_Flush(AudioCapture* Capture);

// Start microphone capture (DeviceId = NULL for default device, PreferredFormat = NULL for auto)
static bool AudioCapture_StartMicrophone(AudioCapture* Capture, LPCWSTR DeviceId, const WAVEFORMATEX* PreferredFormat);

// Enumerate available microphone devices
// Returns count of devices found
// Caller must free strings with CoTaskMemFree
static DWORD AudioCapture_EnumerateMicrophones(LPWSTR* OutNames, LPWSTR* OutIds, DWORD MaxCount);

// expectedTimestamp is used only first time GetData() is called to detect abnormal device timestamps
static bool AudioCapture_GetData(AudioCapture* Capture, AudioCaptureData* Data, uint64_t ExpectedTimestamp);
static void AudioCapture_ReleaseData(AudioCapture* Capture, AudioCaptureData* Data);
static uint32_t AudioCapture_GetBufferedBytes(AudioCapture* Capture);
// Returns the peak absolute sample since the last call, 0..1, and resets the
// window. Does not read or advance the ring.
static float AudioCapture_GetPeakLevel(AudioCapture* Capture);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
static void AudioCapture_GetDiagnostics(AudioCapture* Capture, AudioCaptureDiagnostics* Out);
#endif

//
// implementation
//

#include <mmdeviceapi.h>
#include <audioclientactivationparams.h>
#include <mfapi.h>
#include <avrt.h>
#include <functiondiscoverykeys_devpkey.h>

// from ntdll.dll
extern __declspec(dllimport) LONG WINAPI RtlGetVersion(RTL_OSVERSIONINFOW*);

bool AudioCapture_CanCaptureApplicationLocal(void)
{
	RTL_OSVERSIONINFOW Version = { sizeof(Version) };
	RtlGetVersion(&Version);

	// not exactly sure which version
	// available since Windows 10 version 2004, May 2020 Update (20H1), build 10.0.19041.0
	return Version.dwMajorVersion > 10 || (Version.dwMajorVersion == 10 && Version.dwBuildNumber >= 19041);
}

DEFINE_GUID(CLSID_MMDeviceEnumerator,                     0xbcde0395, 0xe52f, 0x467c, 0x8e, 0x3d, 0xc4, 0x57, 0x92, 0x91, 0x69, 0x2e);
DEFINE_GUID(IID_IMMDeviceEnumerator,                      0xa95664d2, 0x9614, 0x4f35, 0xa7, 0x46, 0xde, 0x8d, 0xb6, 0x36, 0x17, 0xe6);
DEFINE_GUID(IID_IAudioClient,                             0x1cb9ad4c, 0xdbfa, 0x4c32, 0xb1, 0x78, 0xc2, 0xf5, 0x68, 0xa7, 0x03, 0xb2);
DEFINE_GUID(IID_IAudioCaptureClient,                      0xc8adbd64, 0xe71e, 0x48a0, 0xa4, 0xde, 0x18, 0x5c, 0x39, 0x5c, 0xd3, 0x17);
DEFINE_GUID(IID_IAudioRenderClient,                       0xf294acfc, 0x3146, 0x4483, 0xa7, 0xbf, 0xad, 0xdc, 0xa7, 0xc2, 0x60, 0xe2);
DEFINE_GUID(IID_IActivateAudioInterfaceCompletionHandler, 0x41d949ab, 0x9862, 0x444a, 0x80, 0xf6, 0xc2, 0x61, 0x33, 0x4d, 0xa5, 0xeb);

typedef struct
{
	IActivateAudioInterfaceCompletionHandler Handler;
	_Atomic(uint32_t) ReadyFlag;
}
AudioCaptureActivate;

static HRESULT STDMETHODCALLTYPE AudioCaptureActivate__QueryInterface(IActivateAudioInterfaceCompletionHandler* This, REFIID Riid, void** Object)
{
	if (Object == NULL)
	{
		return E_POINTER;
	}
	if (IsEqualGUID(Riid, &IID_IActivateAudioInterfaceCompletionHandler) ||
		IsEqualGUID(Riid, &IID_IAgileObject) ||
		IsEqualGUID(Riid, &IID_IUnknown))
	{
		*Object = This;
		return S_OK;
	}
	return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE AudioCaptureActivate__AddRef(IActivateAudioInterfaceCompletionHandler* This)
{
	return 1;
}

static ULONG STDMETHODCALLTYPE AudioCaptureActivate__Release(IActivateAudioInterfaceCompletionHandler* This)
{
	return 1;
}

static HRESULT STDMETHODCALLTYPE AudioCaptureActivate__ActivateCompleted(IActivateAudioInterfaceCompletionHandler* This, IActivateAudioInterfaceAsyncOperation* ActivateOperation)
{
	AudioCaptureActivate* Activate = CONTAINING_RECORD(This, AudioCaptureActivate, Handler);

	atomic_store_explicit(&Activate->ReadyFlag, 1, memory_order_release);
	WakeByAddressSingle((PVOID)&Activate->ReadyFlag);

	return S_OK;
}

static IActivateAudioInterfaceCompletionHandlerVtbl AudioCaptureActivateVtbl =
{
	.QueryInterface    = &AudioCaptureActivate__QueryInterface,
	.AddRef            = &AudioCaptureActivate__AddRef,
	.Release           = &AudioCaptureActivate__Release,
	.ActivateCompleted = &AudioCaptureActivate__ActivateCompleted,
};

static float AudioCapture__SamplePeak(const WAVEFORMATEX* Format, const BYTE* Sample)
{
	if (Format->wBitsPerSample == 32)
	{
		BOOL IsFloat = Format->wFormatTag == WAVE_FORMAT_IEEE_FLOAT;
		if (Format->wFormatTag == WAVE_FORMAT_EXTENSIBLE && Format->cbSize >= 22)
		{
			const WAVEFORMATEXTENSIBLE* Ex = (const WAVEFORMATEXTENSIBLE*)Format;
			IsFloat = IsEqualGUID(&Ex->SubFormat, &KSDATAFORMAT_SUBTYPE_IEEE_FLOAT);
		}

		if (IsFloat)
		{
			float Value;
			CopyMemory(&Value, Sample, sizeof(Value));
			return fabsf(Value);
		}

		int32_t Value;
		CopyMemory(&Value, Sample, sizeof(Value));
		return fabsf((float)Value / 2147483648.0f);
	}
	if (Format->wBitsPerSample == 16)
	{
		int16_t Value;
		CopyMemory(&Value, Sample, sizeof(Value));
		return fabsf((float)Value / 32768.0f);
	}
	if (Format->wBitsPerSample == 8)
	{
		return fabsf(((float)*Sample - 128.0f) / 128.0f);
	}
	return 0.0f;
}

// The capture thread already has the block in hand, so the peak costs one pass
// over the samples and never touches the ring. This is the metering path the
// pre-flight panel and the 5-second test use.
static void AudioCapture__UpdatePeak(AudioCapture* Capture, const BYTE* Samples, UINT32 Frames)
{
	if (Capture->Format == NULL || Samples == NULL || Frames == 0)
	{
		return;
	}

	UINT32 Channels = Capture->Format->nChannels;
	UINT32 BytesPerSample = Capture->Format->wBitsPerSample / 8;
	float Peak = 0.0f;
	for (UINT32 Frame = 0; Frame < Frames; Frame++)
	{
		const BYTE* Sample = Samples + (SIZE_T)Frame * Capture->Format->nBlockAlign;
		for (UINT32 Channel = 0; Channel < Channels; Channel++)
		{
			float Value = AudioCapture__SamplePeak(Capture->Format, Sample);
			if (Value > Peak)
			{
				Peak = Value;
			}
			Sample += BytesPerSample;
		}
	}

	uint32_t Scaled = (uint32_t)(Peak * 1000000.0f + 0.5f);
	if (Scaled > 1000000)
	{
		Scaled = 1000000;
	}
	uint32_t Previous = atomic_load_explicit(&Capture->PeakLevel, memory_order_relaxed);
	while (Scaled > Previous &&
		!atomic_compare_exchange_weak_explicit(&Capture->PeakLevel, &Previous, Scaled, memory_order_relaxed, memory_order_relaxed))
	{
	}
}

static DWORD CALLBACK AudioCapture__Thread(LPVOID Arg)
{
	AudioCapture* Capture = Arg;

	DWORD Task = 0;
	HANDLE Handle = AvSetMmThreadCharacteristicsW(L"Pro Audio", &Task);
	Assert(Handle);

	IAudioCaptureClient* CaptureClient = Capture->CaptureClient;
	uint32_t BytesPerFrame = Capture->Format->nBlockAlign;
	uint32_t BufferSize = Capture->BufferSize;
	uint32_t BufferWrite = 0;
	HANDLE Event = Capture->Event;

	while (WaitForSingleObject(Event, INFINITE) == WAIT_OBJECT_0)
	{
		if (Capture->Stop)
		{
			break;
		}

		BYTE* Buffer = NULL;
		DWORD Flags = 0;
		UINT32 Frames = 0;
		UINT64 Position = 0; // in sample count from beginning of stream
		UINT64 Timestamp = 0; // in QPC unuts
		while (SUCCEEDED(IAudioCaptureClient_GetBuffer(CaptureClient, &Buffer, &Frames, &Flags, &Position, &Timestamp)) && Frames != 0)
		{
			uint32_t BufferedBytes = BufferWrite - atomic_load_explicit(&Capture->BufferRead, memory_order_relaxed);
			if (BufferedBytes >= BufferSize - BufferSize / 8)
			{
				atomic_fetch_add_explicit(&Capture->NearOverflowCount, 1, memory_order_relaxed);
			}
			uint32_t PrevMax = atomic_load_explicit(&Capture->MaxBufferedBytes, memory_order_relaxed);
			while (BufferedBytes > PrevMax &&
				!atomic_compare_exchange_weak_explicit(&Capture->MaxBufferedBytes, &PrevMax, BufferedBytes, memory_order_relaxed, memory_order_relaxed))
			{
			}
			uint32_t BufferAvailable = BufferSize - BufferedBytes;

			uint32_t WriteSize = sizeof(Frames) + sizeof(Position) + sizeof(Timestamp) + Frames * BytesPerFrame;
			if (WriteSize <= BufferAvailable)
			{
				uint8_t* BufferPtr = Capture->Buffer + (BufferWrite & (BufferSize - 1));
				CopyMemory(BufferPtr, &Frames, sizeof(Frames)); BufferPtr += sizeof(Frames);
				CopyMemory(BufferPtr, &Position, sizeof(Position)); BufferPtr += sizeof(Position);
				CopyMemory(BufferPtr, &Timestamp, sizeof(Timestamp)); BufferPtr += sizeof(Timestamp);
				if (Flags & AUDCLNT_BUFFERFLAGS_SILENT)
				{
					ZeroMemory(BufferPtr, Frames * BytesPerFrame);
				}
				else
				{
					CopyMemory(BufferPtr, Buffer, Frames * BytesPerFrame);
				}

				BufferWrite += WriteSize;
				atomic_store_explicit(&Capture->BufferWrite, BufferWrite, memory_order_release);
			}
			else
			{
				atomic_fetch_add_explicit(&Capture->OverflowCount, 1, memory_order_relaxed);
			}

			if (!(Flags & AUDCLNT_BUFFERFLAGS_SILENT))
			{
				AudioCapture__UpdatePeak(Capture, Buffer, Frames);
			}

			HR(IAudioCaptureClient_ReleaseBuffer(CaptureClient, Frames));
			Buffer = NULL;
			Frames = 0;
			Position = 0;
			Timestamp = 0;
		}
	}
	
	AvRevertMmThreadCharacteristics(Handle);

	return 0;
}

static bool AudioCapture__StartEndpointLoopback(AudioCapture* Capture, const WAVEFORMATEX* PreferredFormat)
{
	IMMDeviceEnumerator* Enumerator = NULL;
	IMMDevice* Device = NULL;
	IAudioClient* PlayClient = NULL;
	IAudioClient* RecordClient = NULL;
	IAudioCaptureClient* CaptureClient = NULL;
	WAVEFORMATEX* Format = NULL;
	bool PlayStarted = false;
	bool Result = false;

	HRESULT Hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void**)&Enumerator);
	if (FAILED(Hr))
	{
		goto done;
	}

	Hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Device);
	if (FAILED(Hr))
	{
		// no playback device found
		goto done;
	}

	// setup playback for silence, otherwise loopback recording does not provide any data if nothing is playing
	Hr = IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&PlayClient);
	if (FAILED(Hr))
	{
		goto done;
	}
	{
		WAVEFORMATEX* PlayFormat = NULL;
		Hr = IAudioClient_GetMixFormat(PlayClient, &PlayFormat);
		if (FAILED(Hr))
		{
			goto done;
		}

		Hr = IAudioClient_Initialize(PlayClient, AUDCLNT_SHAREMODE_SHARED, 0, MF_UNITS_PER_SECOND, 0, PlayFormat, NULL);
		if (FAILED(Hr))
		{
			CoTaskMemFree(PlayFormat);
			goto done;
		}

		IAudioRenderClient* Render = NULL;
		Hr = IAudioClient_GetService(PlayClient, &IID_IAudioRenderClient, (void**)&Render);
		if (FAILED(Hr))
		{
			CoTaskMemFree(PlayFormat);
			goto done;
		}

		BYTE* Buffer = NULL;
		Hr = IAudioRenderClient_GetBuffer(Render, PlayFormat->nSamplesPerSec, &Buffer);
		if (SUCCEEDED(Hr))
		{
			Hr = IAudioRenderClient_ReleaseBuffer(Render, PlayFormat->nSamplesPerSec, AUDCLNT_BUFFERFLAGS_SILENT);
		}
		IAudioRenderClient_Release(Render);
		CoTaskMemFree(PlayFormat);
		if (FAILED(Hr))
		{
			goto done;
		}

		Hr = IAudioClient_Start(PlayClient);
		if (FAILED(Hr))
		{
			goto done;
		}
		PlayStarted = true;
	}

	// loopback recording
	Hr = IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&RecordClient);
	if (FAILED(Hr))
	{
		goto done;
	}

	DWORD Flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
	if (PreferredFormat != NULL)
	{
		UINT32 Size = sizeof(*PreferredFormat) + PreferredFormat->cbSize;
		Format = CoTaskMemAlloc(Size);
		if (Format == NULL)
		{
			goto done;
		}
		CopyMemory(Format, PreferredFormat, Size);
		Flags |= AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
	}
	else
	{
		Hr = IAudioClient_GetMixFormat(RecordClient, &Format);
		if (FAILED(Hr))
		{
			goto done;
		}
	}

	REFERENCE_TIME DefaultPeriod = 0;
	REFERENCE_TIME MinimumPeriod = 0;
	Hr = IAudioClient_GetDevicePeriod(RecordClient, &DefaultPeriod, &MinimumPeriod);
	if (FAILED(Hr))
	{
		goto done;
	}

	Hr = IAudioClient_Initialize(RecordClient, AUDCLNT_SHAREMODE_SHARED, Flags, DefaultPeriod, 0, Format, NULL);
	if (FAILED(Hr))
	{
		goto done;
	}

	Hr = IAudioClient_GetService(RecordClient, &IID_IAudioCaptureClient, (void**)&CaptureClient);
	if (FAILED(Hr) || CaptureClient == NULL)
	{
		goto done;
	}

	Capture->PlayClient = PlayClient;
	PlayClient = NULL;
	Capture->RecordClient = RecordClient;
	RecordClient = NULL;
	Capture->CaptureClient = CaptureClient;
	CaptureClient = NULL;
	Capture->Format = Format;
	Format = NULL;

	Capture->StartPos = 0;
	Capture->UseDeviceTimestamp = true;
	Capture->CheckDeviceTimestamp = true;
	Result = true;

done:
	if (PlayStarted && PlayClient)
	{
		IAudioClient_Stop(PlayClient);
	}
	if (CaptureClient)
	{
		IAudioCaptureClient_Release(CaptureClient);
	}
	if (Format)
	{
		CoTaskMemFree(Format);
	}
	if (RecordClient)
	{
		IAudioClient_Release(RecordClient);
	}
	if (PlayClient)
	{
		IAudioClient_Release(PlayClient);
	}
	if (Device)
	{
		IMMDevice_Release(Device);
	}
	if (Enumerator)
	{
		IMMDeviceEnumerator_Release(Enumerator);
	}
	return Result;
}

static bool AudioCapture__StartThread(AudioCapture* Capture)
{
	// it seems process local loopback device does not use any buffering, even when we asked for 1 second of buffer
	// so we must implement our own ringbuffer to be able to dequeue incoming data as fast as possible

	DWORD BufferSizeIndex;
	_BitScanReverse(&BufferSizeIndex, max(65535u, 2u * Capture->Format->nAvgBytesPerSec - 1u));
	uint32_t BufferSize = 1 << (BufferSizeIndex + 1);
	Assert(BufferSize % 65536 == 0);

	// allocate ringbuffer for 1 second of data, rounded up to next pow2, at least 64KB
	uint8_t* Placeholder1 = (uint8_t*)VirtualAlloc2(NULL, NULL, 2 * BufferSize, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, NULL, 0);
	uint8_t* Placeholder2 = (uint8_t*)Placeholder1 + BufferSize;
	Assert(Placeholder1);

	BOOL Ok = VirtualFree(Placeholder1, BufferSize, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER);
	Assert(Ok);

	HANDLE Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, BufferSize, NULL);
	Assert(Section);

	void* View1 = MapViewOfFile3(Section, NULL, Placeholder1, 0, BufferSize, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, NULL, 0);
	Assert(View1);

	void* View2 = MapViewOfFile3(Section, NULL, Placeholder2, 0, BufferSize, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, NULL, 0);
	Assert(View2);

	CloseHandle(Section);
	VirtualFree(Placeholder1, 0, MEM_RELEASE);
	VirtualFree(Placeholder2, 0, MEM_RELEASE);

	Capture->Buffer = View1;
	Capture->BufferSize = BufferSize;
	atomic_init(&Capture->BufferRead, 0);
	atomic_init(&Capture->BufferWrite, 0);
	atomic_init(&Capture->OverflowCount, 0);
	atomic_init(&Capture->NearOverflowCount, 0);
	atomic_init(&Capture->MaxBufferedBytes, 0);
	atomic_init(&Capture->PeakLevel, 0);

	Capture->Stop = false;

	Capture->Event = CreateEventW(NULL, FALSE, FALSE, NULL);
	Assert(Capture->Event);

	Capture->Thread = CreateThread(NULL, 0, &AudioCapture__Thread, Capture, 0, NULL);
	Assert(Capture->Thread);

	HR(IAudioClient_SetEventHandle(Capture->RecordClient, Capture->Event));
	HR(IAudioClient_Start(Capture->RecordClient));

	LARGE_INTEGER Start;
	QueryPerformanceCounter(&Start);
	Capture->StartQpc = Start.QuadPart;

	LARGE_INTEGER Freq;
	QueryPerformanceFrequency(&Freq);
	Capture->Freq = Freq.QuadPart;

	return true;
}

bool AudioCapture_Start(AudioCapture* Capture, HWND ApplicationWindow)
{
	bool Result = false;

	if (ApplicationWindow)
	{
		DWORD ProcessId;
		DWORD ThreadId = GetWindowThreadProcessId(ApplicationWindow, &ProcessId);
		if (!ThreadId || ProcessId == 0)
		{
			return false;
		}

		AUDIOCLIENT_ACTIVATION_PARAMS Activation =
		{
			.ActivationType = AUDIOCLIENT_ACTIVATION_TYPE_PROCESS_LOOPBACK,
			.ProcessLoopbackParams.ProcessLoopbackMode = PROCESS_LOOPBACK_MODE_INCLUDE_TARGET_PROCESS_TREE,
			.ProcessLoopbackParams.TargetProcessId = ProcessId,
		};

		PROPVARIANT Params =
		{
			.vt = VT_BLOB,
			.blob.cbSize = sizeof(Activation),
			.blob.pBlobData = (BYTE*)&Activation,
		};

		AudioCaptureActivate ActivateCompletion =
		{
			.Handler.lpVtbl = &AudioCaptureActivateVtbl,
		};
		atomic_init(&ActivateCompletion.ReadyFlag, 0);

		IActivateAudioInterfaceAsyncOperation* AsyncOperation = NULL;
		HRESULT AsyncResult = ActivateAudioInterfaceAsync(VIRTUAL_AUDIO_DEVICE_PROCESS_LOOPBACK, &IID_IAudioClient, &Params, &ActivateCompletion.Handler, &AsyncOperation);
		if (FAILED(AsyncResult) || AsyncOperation == NULL)
		{
			return false;
		}

		while (!atomic_load_explicit(&ActivateCompletion.ReadyFlag, memory_order_acquire))
		{
			uint32_t ReadyFlag = 0;
			WaitOnAddress((PVOID)&ActivateCompletion.ReadyFlag, &ReadyFlag, sizeof(ReadyFlag), INFINITE);
		}

		HRESULT ActivateResult = E_FAIL;
		IUnknown* ActivateUnknown = NULL;
		HRESULT GetResult = IActivateAudioInterfaceAsyncOperation_GetActivateResult(AsyncOperation, &ActivateResult, &ActivateUnknown);
		IActivateAudioInterfaceAsyncOperation_Release(AsyncOperation);
		if (FAILED(GetResult) || FAILED(ActivateResult) || ActivateUnknown == NULL)
		{
			if (ActivateUnknown)
			{
				IUnknown_Release(ActivateUnknown);
			}
			return false;
		}

		IAudioClient* Client = NULL;
		HRESULT QueryResult = IUnknown_QueryInterface(ActivateUnknown, &IID_IAudioClient, (void**)&Client);
		IUnknown_Release(ActivateUnknown);
		if (FAILED(QueryResult) || Client == NULL)
		{
			return false;
		}

		// The process-loopback device does not implement GetMixFormat
		// (E_NOTIMPL), and its result was never used: the format below is
		// forced. Do not call it.

		// Force float32, 48 kHz, stereo to match system audio.
		WAVEFORMATEXTENSIBLE* FormatEx = CoTaskMemAlloc(sizeof(*FormatEx));
		if (FormatEx == NULL)
		{
			IAudioClient_Release(Client);
			return false;
		}

		FormatEx->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
		FormatEx->Format.nChannels = 2;  // Force stereo to match system
		FormatEx->Format.wBitsPerSample = 32;  // Force float32
		FormatEx->Format.nSamplesPerSec = 48000;  // Force 48kHz
		FormatEx->Format.nBlockAlign = (FormatEx->Format.nChannels * FormatEx->Format.wBitsPerSample) / 8;
		FormatEx->Format.nAvgBytesPerSec = FormatEx->Format.nSamplesPerSec * FormatEx->Format.nBlockAlign;
		FormatEx->Format.cbSize = sizeof(*FormatEx) - sizeof(FormatEx->Format);
		FormatEx->Samples.wValidBitsPerSample = FormatEx->Format.wBitsPerSample;
		FormatEx->dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
		FormatEx->SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;

		DWORD Flags = AUDCLNT_STREAMFLAGS_LOOPBACK | AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY | AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
		HRESULT InitResult = IAudioClient_Initialize(Client, AUDCLNT_SHAREMODE_SHARED, Flags, MF_UNITS_PER_SECOND, 0, &FormatEx->Format, NULL);
		if (FAILED(InitResult))
		{
			CoTaskMemFree(FormatEx);
			IAudioClient_Release(Client);
			return false;
		}

		IAudioCaptureClient* CaptureClient = NULL;
		HRESULT ServiceResult = IAudioClient_GetService(Client, &IID_IAudioCaptureClient, (void**)&CaptureClient);
		if (FAILED(ServiceResult) || CaptureClient == NULL)
		{
			CoTaskMemFree(FormatEx);
			IAudioClient_Release(Client);
			return false;
		}

		Capture->PlayClient = NULL;
		Capture->RecordClient = Client;
		Capture->CaptureClient = CaptureClient;
		Capture->Format = &FormatEx->Format;

		Capture->StartPos = 0;
		Capture->UseDeviceTimestamp = true;
		Capture->CheckDeviceTimestamp = false;

		Result = true;
	}
	else
	{
		Result = AudioCapture__StartEndpointLoopback(Capture, NULL);
	}

	if (!Result)
	{
		return false;
	}

	return AudioCapture__StartThread(Capture);
}

bool AudioCapture_StartEndpoint(AudioCapture* Capture, const WAVEFORMATEX* PreferredFormat)
{
	if (!AudioCapture__StartEndpointLoopback(Capture, PreferredFormat))
	{
		return false;
	}
	return AudioCapture__StartThread(Capture);
}

bool AudioCapture_StartMicrophone(AudioCapture* Capture, LPCWSTR DeviceId, const WAVEFORMATEX* PreferredFormat)
{
    IMMDeviceEnumerator* Enumerator;
    HR(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void**)&Enumerator));

    IMMDevice* Device;
    if (DeviceId && DeviceId[0])
    {
        if (FAILED(IMMDeviceEnumerator_GetDevice(Enumerator, DeviceId, &Device)))
        {
            IMMDeviceEnumerator_Release(Enumerator);
            return false;
        }
    }
    else
    {
        if (FAILED(IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eCapture, eConsole, &Device)))
        {
            IMMDeviceEnumerator_Release(Enumerator);
            return false;
        }
    }

    bool Result = false;

    {
        IAudioClient* Client;
        HR(IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&Client));

        WAVEFORMATEX* Format = NULL;
        if (PreferredFormat)
        {
            UINT32 Size = sizeof(*PreferredFormat) + PreferredFormat->cbSize;
            Format = CoTaskMemAlloc(Size);
            if (Format)
            {
                CopyMemory(Format, PreferredFormat, Size);
            }
        }

        if (Format == NULL)
        {
            WAVEFORMATEXTENSIBLE* FormatEx = CoTaskMemAlloc(sizeof(*FormatEx));
            Assert(FormatEx);

            FormatEx->Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
            FormatEx->Format.nChannels = 2;
            FormatEx->Format.wBitsPerSample = 32;
            FormatEx->Format.nSamplesPerSec = 48000;
            FormatEx->Format.nBlockAlign = (FormatEx->Format.nChannels * FormatEx->Format.wBitsPerSample) / 8;
            FormatEx->Format.nAvgBytesPerSec = FormatEx->Format.nSamplesPerSec * FormatEx->Format.nBlockAlign;
            FormatEx->Format.cbSize = sizeof(*FormatEx) - sizeof(FormatEx->Format);
            FormatEx->Samples.wValidBitsPerSample = FormatEx->Format.wBitsPerSample;
            FormatEx->dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
            FormatEx->SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
            Format = &FormatEx->Format;
        }

        // Allow WASAPI to convert mic stream to preferred format.
        DWORD Flags = AUDCLNT_STREAMFLAGS_EVENTCALLBACK |
                      AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                      AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;

        HRESULT hr = IAudioClient_Initialize(Client, AUDCLNT_SHAREMODE_SHARED, Flags, MF_UNITS_PER_SECOND, 0, Format, NULL);
        if (SUCCEEDED(hr))
        {
            HR(IAudioClient_GetService(Client, &IID_IAudioCaptureClient, (void**)&Capture->CaptureClient));

            Capture->PlayClient = NULL;
            Capture->RecordClient = Client;
            Capture->Format = Format;

            Capture->StartPos = 0;
            Capture->UseDeviceTimestamp = true;
            Capture->CheckDeviceTimestamp = true;

            Result = true;
        }
        else
        {
            CoTaskMemFree(Format);
            IAudioClient_Release(Client);
        }
    }

    IMMDevice_Release(Device);
    IMMDeviceEnumerator_Release(Enumerator);

	if (Result)
	{
		DWORD BufferSizeIndex;
		_BitScanReverse(&BufferSizeIndex, max(65535u, 2u * Capture->Format->nAvgBytesPerSec - 1u));
		uint32_t BufferSize = 1 << (BufferSizeIndex + 1);
		Assert(BufferSize % 65536 == 0);

		// allocate ringbuffer for 1 second of data, rounded up to next pow2, at least 64KB
		uint8_t* Placeholder1 = (uint8_t*)VirtualAlloc2(NULL, NULL, 2 * BufferSize, MEM_RESERVE | MEM_RESERVE_PLACEHOLDER, PAGE_NOACCESS, NULL, 0);
		uint8_t* Placeholder2 = (uint8_t*)Placeholder1 + BufferSize;
		Assert(Placeholder1);

		BOOL Ok = VirtualFree(Placeholder1, BufferSize, MEM_RELEASE | MEM_PRESERVE_PLACEHOLDER);
		Assert(Ok);

		HANDLE Section = CreateFileMappingW(INVALID_HANDLE_VALUE, NULL, PAGE_READWRITE, 0, BufferSize, NULL);
		Assert(Section);

		void* View1 = MapViewOfFile3(Section, NULL, Placeholder1, 0, BufferSize, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, NULL, 0);
		Assert(View1);

		void* View2 = MapViewOfFile3(Section, NULL, Placeholder2, 0, BufferSize, MEM_REPLACE_PLACEHOLDER, PAGE_READWRITE, NULL, 0);
		Assert(View2);

		CloseHandle(Section);
		VirtualFree(Placeholder1, 0, MEM_RELEASE);
		VirtualFree(Placeholder2, 0, MEM_RELEASE);

		Capture->Buffer = View1;
		Capture->BufferSize = BufferSize;
		atomic_init(&Capture->BufferRead, 0);
		atomic_init(&Capture->BufferWrite, 0);
		atomic_init(&Capture->OverflowCount, 0);
		atomic_init(&Capture->NearOverflowCount, 0);
		atomic_init(&Capture->MaxBufferedBytes, 0);
		atomic_init(&Capture->PeakLevel, 0);

		Capture->Stop = false;

		Capture->Event = CreateEventW(NULL, FALSE, FALSE, NULL);
		Assert(Capture->Event);

		Capture->Thread = CreateThread(NULL, 0, &AudioCapture__Thread, Capture, 0, NULL);
		Assert(Capture->Thread);

		HR(IAudioClient_SetEventHandle(Capture->RecordClient, Capture->Event));
		HR(IAudioClient_Start(Capture->RecordClient));

		LARGE_INTEGER Start;
		QueryPerformanceCounter(&Start);
		Capture->StartQpc = Start.QuadPart;

		LARGE_INTEGER Freq;
		QueryPerformanceFrequency(&Freq);
		Capture->Freq = Freq.QuadPart;
	}

	return Result;
}

DWORD AudioCapture_EnumerateMicrophones(LPWSTR* OutNames, LPWSTR* OutIds, DWORD MaxCount)
{
	IMMDeviceEnumerator* Enumerator;
	HR(CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void**)&Enumerator));

	IMMDeviceCollection* Collection;
	if (FAILED(IMMDeviceEnumerator_EnumAudioEndpoints(Enumerator, eCapture, DEVICE_STATE_ACTIVE, &Collection)))
	{
		IMMDeviceEnumerator_Release(Enumerator);
		return 0;
	}

	UINT Count;
	HR(IMMDeviceCollection_GetCount(Collection, &Count));

	DWORD Result = 0;
	for (UINT i = 0; i < Count && Result < MaxCount; i++)
	{
		IMMDevice* Device;
		if (SUCCEEDED(IMMDeviceCollection_Item(Collection, i, &Device)))
		{
			// Get device ID
			LPWSTR DeviceId;
			if (SUCCEEDED(IMMDevice_GetId(Device, &DeviceId)))
			{
				// Get device friendly name
				IPropertyStore* Props;
				if (SUCCEEDED(IMMDevice_OpenPropertyStore(Device, STGM_READ, &Props)))
				{
					PROPVARIANT VarName;
					PropVariantInit(&VarName);
					if (SUCCEEDED(IPropertyStore_GetValue(Props, &PKEY_Device_FriendlyName, &VarName)))
					{
						if (OutNames)
						{
							SIZE_T NameLen = (wcslen(VarName.pwszVal) + 1) * sizeof(WCHAR);
							OutNames[Result] = CoTaskMemAlloc(NameLen);
							if (OutNames[Result])
							{
								wcscpy_s(OutNames[Result], NameLen / sizeof(WCHAR), VarName.pwszVal);
							}
						}

						if (OutIds)
						{
							SIZE_T IdLen = (wcslen(DeviceId) + 1) * sizeof(WCHAR);
							OutIds[Result] = CoTaskMemAlloc(IdLen);
							if (OutIds[Result])
							{
								wcscpy_s(OutIds[Result], IdLen / sizeof(WCHAR), DeviceId);
							}
						}

						Result++;
						PropVariantClear(&VarName);
					}
					IPropertyStore_Release(Props);
				}
				CoTaskMemFree(DeviceId);
			}
			IMMDevice_Release(Device);
		}
	}

	IMMDeviceCollection_Release(Collection);
	IMMDeviceEnumerator_Release(Enumerator);

	return Result;
}

void AudioCapture_Stop(AudioCapture* Capture)
{
	Capture->Stop = true;
	SetEvent(Capture->Event);
	WaitForSingleObject(Capture->Thread, INFINITE);

	CloseHandle(Capture->Thread);
	CloseHandle(Capture->Event);

	UnmapViewOfFileEx(Capture->Buffer, 0);
	UnmapViewOfFileEx(Capture->Buffer + Capture->BufferSize, 0);

	CoTaskMemFree(Capture->Format);
	if (Capture->PlayClient)
	{
		IAudioClient_Release(Capture->PlayClient);
		Capture->PlayClient = NULL;
	}
	IAudioCaptureClient_Release(Capture->CaptureClient);
	IAudioClient_Release(Capture->RecordClient);
}

void AudioCapture_Flush(AudioCapture* Capture)
{
	if (Capture->PlayClient)
	{
		HR(IAudioClient_Stop(Capture->PlayClient));
	}
	HR(IAudioClient_Stop(Capture->RecordClient));
}

bool AudioCapture_GetData(AudioCapture* Capture, AudioCaptureData* Data, uint64_t ExpectedTimestamp)
{
	uint32_t Frames;
	uint64_t Position;
	uint64_t Timestamp;

	uint32_t BufferRead = atomic_load_explicit(&Capture->BufferRead, memory_order_relaxed);
	uint32_t AvailableSize = atomic_load_explicit(&Capture->BufferWrite, memory_order_acquire) - BufferRead;
	if (AvailableSize < sizeof(Frames) + sizeof(Position) + sizeof(Timestamp))
	{
		return false;
	}

	uint8_t* BufferPtr = Capture->Buffer + (BufferRead & (Capture->BufferSize - 1));
	CopyMemory(&Frames, BufferPtr, sizeof(Frames)); BufferPtr += sizeof(Frames);
	CopyMemory(&Position, BufferPtr, sizeof(Position)); BufferPtr += sizeof(Position);
	CopyMemory(&Timestamp, BufferPtr, sizeof(Timestamp)); BufferPtr += sizeof(Timestamp);

	uint32_t ReadSize = sizeof(Frames) + sizeof(Position) + sizeof(Timestamp) + Frames * Capture->Format->nBlockAlign;
	if (AvailableSize < ReadSize)
	{
		return false;
	}

	if (Capture->CheckDeviceTimestamp)
	{
		// first time we check if device timestamp is resonable - not more than 500 msec away from expected
		if (ExpectedTimestamp)
		{
			const int64_t MaxDelta = MF_UNITS_PER_SECOND / 2;
			int64_t ExpectedTime = MFllMulDiv(ExpectedTimestamp, MF_UNITS_PER_SECOND, Capture->Freq, 0);
			int64_t Delta = ExpectedTime - (int64_t)Timestamp;

			if (Delta < -MaxDelta || Delta > +MaxDelta)
			{
				Capture->UseDeviceTimestamp = false;
			}
			Capture->StartPos = Position;
		}
		Capture->CheckDeviceTimestamp = false;
	}

	if (Capture->UseDeviceTimestamp)
	{
		Data->Time = MFllMulDiv(Timestamp, Capture->Freq, MF_UNITS_PER_SECOND, 0);
	}
	else
	{
		Data->Time = Capture->StartQpc + MFllMulDiv(Position - Capture->StartPos, Capture->Freq, Capture->Format->nSamplesPerSec, 0);
	}

	Data->Samples = BufferPtr;
	Data->Count = Frames;

	return true;
}

void AudioCapture_ReleaseData(AudioCapture* Capture, AudioCaptureData* Data)
{
	uint32_t ReadSize = (uint32_t)(sizeof(uint32_t) + sizeof(uint64_t) + sizeof(uint64_t) + Data->Count * Capture->Format->nBlockAlign);
	Assert(ReadSize <= atomic_load_explicit(&Capture->BufferWrite, memory_order_relaxed) - atomic_load_explicit(&Capture->BufferRead, memory_order_relaxed));
	atomic_fetch_add_explicit(&Capture->BufferRead, ReadSize, memory_order_release);
}

uint32_t AudioCapture_GetBufferedBytes(AudioCapture* Capture)
{
	if (Capture == NULL || Capture->BufferSize == 0)
	{
		return 0;
	}

	uint32_t Read = atomic_load_explicit(&Capture->BufferRead, memory_order_relaxed);
	uint32_t Write = atomic_load_explicit(&Capture->BufferWrite, memory_order_acquire);
	return Write - Read;
}

float AudioCapture_GetPeakLevel(AudioCapture* Capture)
{
	if (Capture == NULL)
	{
		return 0.0f;
	}
	uint32_t Scaled = atomic_exchange_explicit(&Capture->PeakLevel, 0, memory_order_relaxed);
	if (Scaled > 1000000)
	{
		Scaled = 1000000;
	}
	return (float)Scaled / 1000000.0f;
}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
void AudioCapture_GetDiagnostics(AudioCapture* Capture, AudioCaptureDiagnostics* Out)
{
	if (Out == NULL)
	{
		return;
	}
	Out->OverflowCount = atomic_load_explicit(&Capture->OverflowCount, memory_order_relaxed);
	Out->NearOverflowCount = atomic_load_explicit(&Capture->NearOverflowCount, memory_order_relaxed);
	Out->MaxBufferedBytes = atomic_load_explicit(&Capture->MaxBufferedBytes, memory_order_relaxed);
}
#endif


