#pragma once

#include "camstudio.h"
#include "camstudio_config.h"
#include "camstudio_tex_resize.h"
#include "camstudio_yuv_convert.h"

#include <d3d11_4.h>
#include <mfidl.h>
#include <mfreadwrite.h>
#include <stdlib.h>

//
// interface
//

#define ENCODER_VIDEO_BUFFER_COUNT 8
#define ENCODER_AUDIO_BUFFER_COUNT 16
#define ENCODER_VIDEO_MAX_DUPLICATE_FILL_PER_UPDATE 16
#define ENCODER_VIDEO_MAX_TIMESTAMP_STEP_FRAMES 4
#define ENCODER_AUDIO_BACKPRESSURE_RETRY_LIMIT 2
#define ENCODER_AUDIO_RETRY_WAIT_MS 25
#define ENCODER_AUDIO_DRAIN_WAIT_MS 250

// Every IMFSinkWriter / IMFTransform call happens on one encoder thread. The
// producers (capture, video update, audio) only enqueue work, so a call that
// stops making progress can no longer block capture, audio or the UI thread.
#define ENCODER_WORK_QUEUE_CAPACITY 128
#define ENCODER_AUDIO_QUEUE_CAPACITY 128
#define ENCODER_STOP_JOIN_MS 4000
#define ENCODER_STALL_TIMEOUT_MS 8000

enum
{
	ENCODER_WORK_NONE = 0,
	ENCODER_WORK_VIDEO_FRAME,
	ENCODER_WORK_VIDEO_TICK,
	ENCODER_WORK_AUDIO_SYSTEM,
	ENCODER_WORK_AUDIO_MIC,
};

enum
{
	ENCODER_STAGE_IDLE = 0,
	ENCODER_STAGE_VIDEO_WRITE,
	ENCODER_STAGE_VIDEO_TICK,
	ENCODER_STAGE_AUDIO_INPUT,
	ENCODER_STAGE_AUDIO_OUTPUT,
	ENCODER_STAGE_AUDIO_WRITE,
	ENCODER_STAGE_MIC_INPUT,
	ENCODER_STAGE_MIC_OUTPUT,
	ENCODER_STAGE_MIC_WRITE,
	ENCODER_STAGE_FLUSH_AUDIO,
	ENCODER_STAGE_FLUSH_MIC,
	ENCODER_STAGE_FINALIZE,
};

typedef struct
{
	int Kind;
	DWORD SampleIndex;
	UINT64 Time;
	UINT64 TimePeriod;
	void* AudioData;
	UINT32 FrameCount;
}
EncoderWorkItem;

typedef struct
{
	DWORD InputWidth;   // width to what input will be cropped
	DWORD InputHeight;  // height to what input will be cropped
	DWORD OutputWidth;  // width of video output
	DWORD OutputHeight; // height of video output
	DWORD FramerateNum; // video output framerate numerator
	DWORD FramerateDen; // video output framerate denumerator
	UINT64 StartTime;   // time in QPC ticks since first call of NewFrame

	IMFAsyncCallback VideoSampleCallback;
	IMFAsyncCallback AudioSampleCallback;
	IMFAsyncCallback MicSampleCallback;
	ID3D11DeviceContext* Context;
	ID3D11Multithread* Multithread;
	IMFSinkWriter* Writer;
	int VideoStreamIndex;
	int AudioStreamIndex;

	int MicStreamIndex;
	ID3D11RenderTargetView* InputView;

	TexResize Resize;
	YuvConvert Convert;

	YuvConvertOutput  ConvertOutput[ENCODER_VIDEO_BUFFER_COUNT];
	IMFSample*        VideoSample[ENCODER_VIDEO_BUFFER_COUNT];
	_Atomic(uint64_t) VideoSampleAvailable;

	volatile LONG VideoDiscontinuity;
	UINT64 VideoLastTime;
	// Last timestamp the sink writer processed, in MF 100ns units. Read from
	// the writer during finalize; this is the file timeline, not the capture
	// clock, so dropped audio and stream ticks cannot inflate it.
	LONGLONG FinalEndTime;
	BOOL   VideoHaveLastFrame;
	volatile LONG WriteFailed; // a sink writer call failed; the recording cannot continue
	DWORD  VideoLastFrameSampleIndex;
	LONGLONG AudioNextSampleTime;
	LONGLONG MicNextSampleTime;

	// Encoder-owner thread and its queues. Audio and video have separate rings
	// so a congested audio MFT cannot fill the queue and starve video: that
	// froze the video timeline after the first governor rate drop. The queue
	// lock is never held across a writer call.
	HANDLE           WorkerThread;
	HANDLE           WorkerEvent;
	CRITICAL_SECTION QueueLock;
	EncoderWorkItem  Queue[ENCODER_WORK_QUEUE_CAPACITY]; // video frames and ticks
	int              QueueHead;
	int              QueueTail;
	int              QueueCount;
	EncoderWorkItem  AudioQueue[ENCODER_AUDIO_QUEUE_CAPACITY];
	int              AudioQueueHead;
	int              AudioQueueTail;
	int              AudioQueueCount;
	volatile LONG    QueueAccepting;
	volatile LONG    DrainRequested;
	volatile LONG    FinalizeOk;
	volatile LONG    WorkerExited;
	volatile LONG    WorkerStage;
	_Atomic(uint64_t) WorkerProgressTick;
	_Atomic(uint64_t) WorkerStageTick;
	_Atomic(uint64_t) StatsFileSize;
	_Atomic(uint64_t) StatsLengthMsec;
	_Atomic(uint32_t) StatsBitrate;
	UINT64           LastStatsTick;
	volatile LONG    StatsValid;
	BOOL             StopTimedOut;
	BOOL             Abandoned;
	UINT64           TimePeriod;

	IMFTransform*     Resampler;
	IMFSample*        AudioSample[ENCODER_AUDIO_BUFFER_COUNT];
	_Atomic(uint64_t) AudioSampleAvailable;

	IMFSample*      AudioInputSample;
	DWORD           AudioFrameSize;
	DWORD           AudioSampleRate;

	IMFTransform*     MicResampler;
	IMFSample*        MicSample[ENCODER_AUDIO_BUFFER_COUNT];
	_Atomic(uint64_t) MicSampleAvailable;


	IMFSample*      MicInputSample;
	DWORD           MicFrameSize;
	DWORD           MicSampleRate;
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	_Atomic(uint64_t) DiagVideoSampleWaitFailures;
	_Atomic(uint64_t) DiagVideoDuplicateFrames;
	_Atomic(uint64_t) DiagVideoStreamTicks;
#endif
	// Audio counters stay in release builds as well: silent audio drops must be
	// reportable even when capture diagnostics are compiled out (B9/N6).
	_Atomic(uint64_t) DiagAudioBackpressure;
	_Atomic(uint64_t) DiagMicBackpressure;
	_Atomic(uint64_t) DiagAudioDropped;
	_Atomic(uint64_t) DiagMicDropped;
	// Video samples actually written. The manifest reports this as the frame
	// count instead of guessing it from duration * fps.
	_Atomic(uint64_t) VideoFramesWritten;
}
Encoder;

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
typedef struct
{
	uint64_t VideoSampleWaitFailures;
	uint64_t VideoDuplicateFrames;
	uint64_t VideoStreamTicks;
	uint64_t AudioBackpressure;
	uint64_t MicBackpressure;
	uint64_t AudioDropped;
	uint64_t MicDropped;
}
EncoderDiagnostics;
#endif

typedef struct
{
	DWORD Width;
	DWORD Height;
	DWORD FramerateNum;
	DWORD FramerateDen;
	WAVEFORMATEX* AudioFormat;
	BOOL CaptureMicrophone;
	WAVEFORMATEX* MicFormat;
	Config* Config;
}
EncoderConfig;

// The one output-size calculation used by both Encoder_Start and the
// pre-flight panel. It never upscales beyond the input and rounds the output
// dimensions up to even pixels, exactly as the encoder does.
static void Encoder_ComputeOutputSize(DWORD InputWidth, DWORD InputHeight,
	DWORD MaxWidth, DWORD MaxHeight, DWORD* OutputWidth, DWORD* OutputHeight);

static void Encoder_Init(Encoder* Encoder);
static BOOL Encoder_Start(Encoder* Encoder, ID3D11Device* Device, LPWSTR FileName, const EncoderConfig* Config);
static BOOL Encoder_Stop(Encoder* Encoder);
static void Encoder_Abandon(Encoder* Encoder);
static BOOL Encoder_IsStalled(Encoder* Encoder);
static void Encoder_GetStatsSnapshot(Encoder* Encoder, DWORD* Bitrate, DWORD* LengthMsec, UINT64* FileSize);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
static LPCWSTR Encoder_StageName(int Stage);
#endif

static BOOL Encoder_NewFrame(Encoder* Encoder, ID3D11Texture2D* Texture, RECT Rect, UINT64 Time, UINT64 TimePeriod);
static BOOL Encoder_NewSamples(Encoder* Encoder, LPCVOID Samples, DWORD FrameCount, UINT64 Time, UINT64 TimePeriod);
static BOOL Encoder_NewMicSamples(Encoder* Encoder, LPCVOID Samples, DWORD FrameCount, UINT64 Time, UINT64 TimePeriod);
static void Encoder_Update(Encoder* Encoder, UINT64 Time, UINT64 TimePeriod);
static void Encoder_GetStats(Encoder* Encoder, DWORD* Bitrate, DWORD* LengthMsec, UINT64* FileSize);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
static void Encoder_GetDiagnostics(Encoder* Encoder, EncoderDiagnostics* Out);
#endif

//
// implementation
//

#include <evr.h>
#include <cguid.h>
#include <mfapi.h>
#include <mferror.h>
#include <codecapi.h>
#include <wmcodecdsp.h>

#define MFT64(high, low) (((UINT64)high << 32) | (low))

//
// Encoder work queue. Producers never call the sink writer; they hand work to
// the encoder thread. Enqueue never blocks: a full queue is a dropped frame or
// a deferred audio block.
//

static UINT64 Encoder__Now(void)
{
	LARGE_INTEGER Time;
	QueryPerformanceCounter(&Time);
	return (UINT64)Time.QuadPart;
}

static void Encoder__SetStage(Encoder* Encoder, int Stage)
{
	atomic_store_explicit(&Encoder->WorkerStageTick, Encoder__Now(), memory_order_relaxed);
	InterlockedExchange(&Encoder->WorkerStage, Stage);
}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
static LPCWSTR Encoder_StageName(int Stage)
{
	switch (Stage)
	{
		case ENCODER_STAGE_VIDEO_WRITE:  return L"video.write_sample";
		case ENCODER_STAGE_VIDEO_TICK:   return L"video.stream_tick";
		case ENCODER_STAGE_AUDIO_INPUT:  return L"audio.process_input";
		case ENCODER_STAGE_AUDIO_OUTPUT: return L"audio.process_output";
		case ENCODER_STAGE_AUDIO_WRITE:  return L"audio.write_sample";
		case ENCODER_STAGE_MIC_INPUT:    return L"mic.process_input";
		case ENCODER_STAGE_MIC_OUTPUT:   return L"mic.process_output";
		case ENCODER_STAGE_MIC_WRITE:    return L"mic.write_sample";
		case ENCODER_STAGE_FLUSH_AUDIO:  return L"audio.flush";
		case ENCODER_STAGE_FLUSH_MIC:    return L"mic.flush";
		case ENCODER_STAGE_FINALIZE:     return L"finalize";
		default:                         return L"idle";
	}
}
#endif

static BOOL Encoder__Enqueue(Encoder* Encoder, const EncoderWorkItem* Item)
{
	BOOL Queued = FALSE;
	BOOL Audio = Item->Kind == ENCODER_WORK_AUDIO_SYSTEM || Item->Kind == ENCODER_WORK_AUDIO_MIC;

	EnterCriticalSection(&Encoder->QueueLock);
	if (InterlockedCompareExchange(&Encoder->QueueAccepting, 0, 0))
	{
		if (Audio)
		{
			if (Encoder->AudioQueueCount < ENCODER_AUDIO_QUEUE_CAPACITY)
			{
				Encoder->AudioQueue[Encoder->AudioQueueTail] = *Item;
				Encoder->AudioQueueTail = (Encoder->AudioQueueTail + 1) % ENCODER_AUDIO_QUEUE_CAPACITY;
				Encoder->AudioQueueCount++;
				Queued = TRUE;
			}
		}
		else if (Encoder->QueueCount < ENCODER_WORK_QUEUE_CAPACITY)
		{
			Encoder->Queue[Encoder->QueueTail] = *Item;
			Encoder->QueueTail = (Encoder->QueueTail + 1) % ENCODER_WORK_QUEUE_CAPACITY;
			Encoder->QueueCount++;
			Queued = TRUE;
		}
	}
	LeaveCriticalSection(&Encoder->QueueLock);

	if (Queued)
	{
		SetEvent(Encoder->WorkerEvent);
	}
	return Queued;
}

static BOOL Encoder__DequeueVideo(Encoder* Encoder, EncoderWorkItem* Item)
{
	BOOL Taken = FALSE;

	EnterCriticalSection(&Encoder->QueueLock);
	if (Encoder->QueueCount > 0)
	{
		*Item = Encoder->Queue[Encoder->QueueHead];
		Encoder->QueueHead = (Encoder->QueueHead + 1) % ENCODER_WORK_QUEUE_CAPACITY;
		Encoder->QueueCount--;
		Taken = TRUE;
	}
	LeaveCriticalSection(&Encoder->QueueLock);

	return Taken;
}

static BOOL Encoder__DequeueAudio(Encoder* Encoder, EncoderWorkItem* Item)
{
	BOOL Taken = FALSE;

	EnterCriticalSection(&Encoder->QueueLock);
	if (Encoder->AudioQueueCount > 0)
	{
		*Item = Encoder->AudioQueue[Encoder->AudioQueueHead];
		Encoder->AudioQueueHead = (Encoder->AudioQueueHead + 1) % ENCODER_AUDIO_QUEUE_CAPACITY;
		Encoder->AudioQueueCount--;
		Taken = TRUE;
	}
	LeaveCriticalSection(&Encoder->QueueLock);

	return Taken;
}

static int Encoder__QueueDepth(Encoder* Encoder)
{
	EnterCriticalSection(&Encoder->QueueLock);
	int Depth = Encoder->QueueCount + Encoder->AudioQueueCount;
	LeaveCriticalSection(&Encoder->QueueLock);
	return Depth;
}

static void Encoder__ReleaseVideoSample(Encoder* Encoder, DWORD Index)
{
	atomic_fetch_or(&Encoder->VideoSampleAvailable, 1ULL << Index);
	WakeByAddressSingle((PVOID)&Encoder->VideoSampleAvailable);
}

static void Encoder__QueueInit(Encoder* Encoder)
{
	Encoder->QueueHead = 0;
	Encoder->QueueTail = 0;
	Encoder->QueueCount = 0;
	Encoder->AudioQueueHead = 0;
	Encoder->AudioQueueTail = 0;
	Encoder->AudioQueueCount = 0;
	InterlockedExchange(&Encoder->QueueAccepting, 0);
	InterlockedExchange(&Encoder->DrainRequested, 0);
	InterlockedExchange(&Encoder->FinalizeOk, 0);
	InterlockedExchange(&Encoder->WorkerExited, 0);
	InterlockedExchange(&Encoder->StatsValid, 0);
	InterlockedExchange(&Encoder->WorkerStage, ENCODER_STAGE_IDLE);
	atomic_store(&Encoder->WorkerProgressTick, Encoder__Now());
	atomic_store(&Encoder->WorkerStageTick, Encoder__Now());
	atomic_store(&Encoder->StatsFileSize, 0);
	atomic_store(&Encoder->StatsLengthMsec, 0);
	Encoder->StopTimedOut = FALSE;
	Encoder->Abandoned = FALSE;
}

static DWORD WINAPI Encoder__WorkerProc(LPVOID Arg);

static HRESULT STDMETHODCALLTYPE Encoder__QueryInterface(IMFAsyncCallback* this, REFIID riid, void** Object)
{
	if (Object == NULL)
	{
		return E_POINTER;
	}
	if (IsEqualGUID(&IID_IUnknown, riid) || IsEqualGUID(&IID_IMFAsyncCallback, riid))
	{
		*Object = this;
		return S_OK;
	}
	return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE Encoder__AddRef(IMFAsyncCallback* this)
{
	return 1;
}

static ULONG STDMETHODCALLTYPE Encoder__Release(IMFAsyncCallback* this)
{
	return 1;
}

static HRESULT STDMETHODCALLTYPE Encoder__GetParameters(IMFAsyncCallback* this, DWORD* Flags, DWORD* Queue)
{
	*Flags = 0;
	*Queue = MFASYNC_CALLBACK_QUEUE_MULTITHREADED;
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE Encoder__VideoInvoke(IMFAsyncCallback* this, IMFAsyncResult* Result)
{
	Encoder* Enc = CONTAINING_RECORD(this, Encoder, VideoSampleCallback);

	IUnknown* Object;
	IMFSample* Sample;

	HR(IMFAsyncResult_GetObject(Result, &Object));
	HR(IUnknown_QueryInterface(Object, &IID_IMFSample, (LPVOID*)&Sample));
	IUnknown_Release(Object);
	// keep Sample object reference count incremented to reuse for new frame submission

	for (size_t Index = 0; Index < ARRAYSIZE(Enc->VideoSample); Index++)
	{
		if (Sample == Enc->VideoSample[Index])
		{
			atomic_fetch_or(&Enc->VideoSampleAvailable, 1ULL << Index);
			WakeByAddressSingle((PVOID)&Enc->VideoSampleAvailable);
			break;
		}
	}

	return S_OK;
}

static HRESULT STDMETHODCALLTYPE Encoder__AudioInvoke(IMFAsyncCallback* this, IMFAsyncResult* Result)
{
	Encoder* Enc = CONTAINING_RECORD(this, Encoder, AudioSampleCallback);

	IUnknown* Object;
	IMFSample* Sample;

	HR(IMFAsyncResult_GetObject(Result, &Object));
	HR(IUnknown_QueryInterface(Object, &IID_IMFSample, (LPVOID*)&Sample));
	IUnknown_Release(Object);
	// keep Sample object reference count incremented to reuse for new sample submission

	for (size_t Index = 0; Index < ARRAYSIZE(Enc->AudioSample); Index++)
	{
		if (Sample == Enc->AudioSample[Index])
		{
			atomic_fetch_or(&Enc->AudioSampleAvailable, 1ULL << Index);
			WakeByAddressSingle((PVOID)&Enc->AudioSampleAvailable);
			break;
		}
	}

	return S_OK;
}
static HRESULT STDMETHODCALLTYPE Encoder__MicInvoke(IMFAsyncCallback* this, IMFAsyncResult* Result)
{
	Encoder* Enc = CONTAINING_RECORD(this, Encoder, MicSampleCallback);

	IUnknown* Object;
	IMFSample* Sample;

	HR(IMFAsyncResult_GetObject(Result, &Object));
	HR(IUnknown_QueryInterface(Object, &IID_IMFSample, (LPVOID*)&Sample));
	IUnknown_Release(Object);
	// keep Sample object reference count incremented to reuse for new sample submission

	for (size_t Index = 0; Index < ARRAYSIZE(Enc->MicSample); Index++)
	{
		if (Sample == Enc->MicSample[Index])
		{
			atomic_fetch_or(&Enc->MicSampleAvailable, 1ULL << Index);
			WakeByAddressSingle((PVOID)&Enc->MicSampleAvailable);
			break;
		}
	}

	return S_OK;
}


static IMFAsyncCallbackVtbl Encoder__VideoSampleCallbackVtbl =
{
	.QueryInterface = &Encoder__QueryInterface,
	.AddRef         = &Encoder__AddRef,
	.Release        = &Encoder__Release,
	.GetParameters  = &Encoder__GetParameters,
	.Invoke         = &Encoder__VideoInvoke,
};

static IMFAsyncCallbackVtbl Encoder__AudioSampleCallbackVtbl =
{
	.QueryInterface = &Encoder__QueryInterface,
	.AddRef         = &Encoder__AddRef,
	.Release        = &Encoder__Release,
	.GetParameters  = &Encoder__GetParameters,
	.Invoke         = &Encoder__AudioInvoke,
};
static IMFAsyncCallbackVtbl Encoder__MicSampleCallbackVtbl =
{
	.QueryInterface = &Encoder__QueryInterface,
	.AddRef         = &Encoder__AddRef,
	.Release        = &Encoder__Release,
	.GetParameters  = &Encoder__GetParameters,
	.Invoke         = &Encoder__MicInvoke,
};


static void Encoder__OutputAudioSamples(Encoder* Encoder, DWORD WaitTimeoutMs)
{
	for (;;)
	{
		// During live recording this should stay bounded so stop/finalize paths cannot hang forever.
		uint64_t Available = atomic_load(&Encoder->AudioSampleAvailable);
		while (Available == 0)
		{
			if (WaitTimeoutMs == 0)
			{
				return;
			}

			uint64_t Zero = 0;
			if (!WaitOnAddress((PVOID)&Encoder->AudioSampleAvailable, &Zero, sizeof(Zero), WaitTimeoutMs))
			{
				return;
			}
			Available = atomic_load(&Encoder->AudioSampleAvailable);
		}

		DWORD Index;
		_BitScanForward64(&Index, Available);

		IMFSample* Sample = Encoder->AudioSample[Index];

		DWORD Status;
		MFT_OUTPUT_DATA_BUFFER Output = { .dwStreamID = 0, .pSample = Sample };
		HRESULT hr = IMFTransform_ProcessOutput(Encoder->Resampler, 0, 1, &Output, &Status);
		if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT)
		{
			// no output is available
			break;
		}
		Assert(SUCCEEDED(hr));

		atomic_fetch_and(&Encoder->AudioSampleAvailable, ~(1ULL << Index));

		IMFTrackedSample* Tracked;
		HR(IMFSample_QueryInterface(Sample, &IID_IMFTrackedSample, (LPVOID*)&Tracked));
		HR(IMFTrackedSample_SetAllocator(Tracked, &Encoder->AudioSampleCallback, (IUnknown*)Tracked));

		// In release builds HR() does not stop on failure, so keep sample availability coherent.
		HRESULT WriteHr = IMFSinkWriter_WriteSample(Encoder->Writer, Encoder->AudioStreamIndex, Sample);
		if (FAILED(WriteHr))
		{
			// The writer did not take the sample, so the pool still owns it.
			// Releasing it here would free the object while the pool keeps the
			// pointer and marks it available again, and the next submission
			// would hand freed memory back to the resampler.
			IMFTrackedSample_Release(Tracked);
			atomic_fetch_or(&Encoder->AudioSampleAvailable, 1ULL << Index);
			Assert(SUCCEEDED(WriteHr));
			break;
		}

		IMFSample_Release(Sample);
		IMFTrackedSample_Release(Tracked);
	}
}
static void Encoder__OutputMicSamples(Encoder* Encoder, DWORD WaitTimeoutMs)
{
	for (;;)
	{
		// During live recording this should stay bounded so stop/finalize paths cannot hang forever.
		uint64_t Available = atomic_load(&Encoder->MicSampleAvailable);
		while (Available == 0)
		{
			if (WaitTimeoutMs == 0)
			{
				return;
			}

			uint64_t Zero = 0;
			if (!WaitOnAddress((PVOID)&Encoder->MicSampleAvailable, &Zero, sizeof(Zero), WaitTimeoutMs))
			{
				return;
			}
			Available = atomic_load(&Encoder->MicSampleAvailable);
		}

		DWORD Index;
		_BitScanForward64(&Index, Available);

		IMFSample* Sample = Encoder->MicSample[Index];

		DWORD Status;
		MFT_OUTPUT_DATA_BUFFER Output = { .dwStreamID = 0, .pSample = Sample };
		HRESULT hr = IMFTransform_ProcessOutput(Encoder->MicResampler, 0, 1, &Output, &Status);
		if (hr == MF_E_TRANSFORM_NEED_MORE_INPUT)
		{
			// no output is available
			break;
		}
		Assert(SUCCEEDED(hr));

		atomic_fetch_and(&Encoder->MicSampleAvailable, ~(1ULL << Index));

		IMFTrackedSample* Tracked;
		HR(IMFSample_QueryInterface(Sample, &IID_IMFTrackedSample, (LPVOID*)&Tracked));
		HR(IMFTrackedSample_SetAllocator(Tracked, &Encoder->MicSampleCallback, (IUnknown*)Tracked));

		// In release builds HR() does not stop on failure, so keep sample availability coherent.
		HRESULT WriteHr = IMFSinkWriter_WriteSample(Encoder->Writer, Encoder->MicStreamIndex, Sample);
		if (FAILED(WriteHr))
		{
			// Same as the audio pool above: the writer refused the sample, so
			// the pool's reference must be kept or the pointer goes stale.
			IMFTrackedSample_Release(Tracked);
			atomic_fetch_or(&Encoder->MicSampleAvailable, 1ULL << Index);
			Assert(SUCCEEDED(WriteHr));
			break;
		}

		IMFSample_Release(Sample);
		IMFTrackedSample_Release(Tracked);
	}
}

static BOOL Encoder__SubmitAudioInput(Encoder* Encoder, IMFTransform* Transform, IMFSample* Sample, BOOL MicStream)
{
	DWORD Attempts = 0;
	for (;;)
	{
		HRESULT HrInput = IMFTransform_ProcessInput(Transform, 0, Sample, 0);
		if (HrInput != MF_E_NOTACCEPTING)
		{
			HR(HrInput);
			if (MicStream)
			{
				Encoder__OutputMicSamples(Encoder, Attempts != 0 ? ENCODER_AUDIO_RETRY_WAIT_MS : 0);
			}
			else
			{
				Encoder__OutputAudioSamples(Encoder, Attempts != 0 ? ENCODER_AUDIO_RETRY_WAIT_MS : 0);
			}
			return TRUE;
		}

		if (MicStream)
		{
			atomic_fetch_add_explicit(&Encoder->DiagMicBackpressure, 1, memory_order_relaxed);
		}
		else
		{
			atomic_fetch_add_explicit(&Encoder->DiagAudioBackpressure, 1, memory_order_relaxed);
		}

		if (MicStream)
		{
			Encoder__OutputMicSamples(Encoder, ENCODER_AUDIO_RETRY_WAIT_MS);
		}
		else
		{
			Encoder__OutputAudioSamples(Encoder, ENCODER_AUDIO_RETRY_WAIT_MS);
		}

		if (++Attempts >= ENCODER_AUDIO_BACKPRESSURE_RETRY_LIMIT)
		{
			SwitchToThread();
			return FALSE;
		}

		SwitchToThread();
	}
}


void Encoder_Init(Encoder* Encoder)
{
	HR(MFStartup(MF_VERSION, MFSTARTUP_LITE));
	Encoder->VideoSampleCallback.lpVtbl = &Encoder__VideoSampleCallbackVtbl;
	Encoder->AudioSampleCallback.lpVtbl = &Encoder__AudioSampleCallbackVtbl;
	Encoder->MicSampleCallback.lpVtbl = &Encoder__MicSampleCallbackVtbl;

	// Owned for the life of the process: the queue lock and the worker wake
	// event outlive individual recordings so a late producer can never race
	// teardown of either.
	InitializeCriticalSection(&Encoder->QueueLock);
	Encoder->WorkerEvent = CreateEventW(NULL, FALSE, FALSE, NULL);
	Encoder->WorkerThread = NULL;
	Encoder->Abandoned = FALSE;
	Encoder->StopTimedOut = FALSE;
}

void Encoder_ComputeOutputSize(DWORD InputWidth, DWORD InputHeight,
	DWORD MaxWidth, DWORD MaxHeight, DWORD* OutputWidth, DWORD* OutputHeight)
{
	DWORD W = InputWidth;
	DWORD H = InputHeight;
	DWORD OW = MaxWidth;
	DWORD OH = MaxHeight;

	if (OW != 0 && OH == 0)
	{
		// limit max width
		if (OW < W)
		{
			OH = H * OW / W;
		}
		else
		{
			OW = W;
			OH = H;
		}
	}
	else if (OW == 0 && OH != 0)
	{
		// limit max height
		if (OH < H)
		{
			OW = W * OH / H;
		}
		else
		{
			OW = W;
			OH = H;
		}
	}
	else if (OW != 0 && OH != 0)
	{
		// limit max width and max height
		if (OW * H < OH * W)
		{
			if (OW < W)
			{
				OH = H * OW / W;
			}
			else
			{
				OW = W;
				OH = H;
			}
		}
		else
		{
			if (OH < H)
			{
				OW = W * OH / H;
			}
			else
			{
				OW = W;
				OH = H;
			}
		}
	}
	else
	{
		// use original size
		OW = W;
		OH = H;
	}

	// must be multiple of 2, round upwards
	*OutputWidth = (OW + 1) & ~1;
	*OutputHeight = (OH + 1) & ~1;
}

BOOL Encoder_Start(Encoder* Encoder, ID3D11Device* Device, LPWSTR FileName, const EncoderConfig* Config)
{
	if (Encoder->Abandoned || Encoder->WorkerThread != NULL)
	{
		return FALSE;
	}

	ID3D11DeviceContext* Context;
	ID3D11Device_GetImmediateContext(Device, &Context);

	ID3D11Multithread* Multithread;

	// it is very unclear if this is needed or not, it used to be that D3D11 debug runtime
	// was complaining if this is not done, but nowadays it doesn't complain anymore? very confusing
	HR(ID3D11DeviceContext_QueryInterface(Context, &IID_ID3D11Multithread, &Multithread));
	ID3D11Multithread_SetMultithreadProtected(Multithread, TRUE);

	DWORD InputWidth = Config->Width;
	DWORD InputHeight = Config->Height;
	DWORD OutputWidth;
	DWORD OutputHeight;
	Encoder_ComputeOutputSize(InputWidth, InputHeight,
		Config->Config->VideoMaxWidth, Config->Config->VideoMaxHeight,
		&OutputWidth, &OutputHeight);

	// must be multiple of 2, round upwards
	InputWidth = (InputWidth + 1) & ~1;
	InputHeight = (InputHeight + 1) & ~1;

	BOOL Result = FALSE;
	IMFSinkWriter* Writer = NULL;
	IMFTransform* Resampler = NULL;
	HRESULT hr;

	Encoder->VideoStreamIndex = -1;
	Encoder->AudioStreamIndex = -1;
	Encoder->MicStreamIndex = -1;

	const GUID* Container;
	const GUID* Codec;
	UINT32 Profile;
	const GUID* VideoInputFormat;
	if (Config->Config->VideoCodec == CONFIG_VIDEO_H264)
	{
		VideoInputFormat = &MFVideoFormat_NV12;
		Container = Config->Config->FragmentedOutput ? &MFTranscodeContainerType_FMPEG4 : &MFTranscodeContainerType_MPEG4;
		Codec = &MFVideoFormat_H264;
		Profile = ((UINT32[]) { eAVEncH264VProfile_Base, eAVEncH264VProfile_Main, eAVEncH264VProfile_High })[Config->Config->VideoProfile];
	}
	else if (Config->Config->VideoCodec == CONFIG_VIDEO_H265 && Config->Config->VideoProfile == CONFIG_VIDEO_MAIN)
	{
		VideoInputFormat = &MFVideoFormat_NV12;
		Container = &MFTranscodeContainerType_MPEG4;
		Codec = &MFVideoFormat_HEVC;
		Profile = eAVEncH265VProfile_Main_420_8;
	}
	else if (Config->Config->VideoCodec == CONFIG_VIDEO_H265 && Config->Config->VideoProfile == CONFIG_VIDEO_MAIN_10)
	{
		VideoInputFormat = &MFVideoFormat_P010;
		Container = &MFTranscodeContainerType_MPEG4;
		Codec = &MFVideoFormat_HEVC;
		Profile = eAVEncH265VProfile_Main_420_10;
	}
	else if (Config->Config->VideoCodec == CONFIG_VIDEO_AV1 && Config->Config->VideoProfile == CONFIG_VIDEO_MAIN)
	{
		VideoInputFormat = &MFVideoFormat_NV12;
		Container = &MFTranscodeContainerType_MPEG4;
		Codec = &MFVideoFormat_AV1;
		Profile = eAVEncAV1VProfile_Main_420_8;
	}
	else if (Config->Config->VideoCodec == CONFIG_VIDEO_AV1 && Config->Config->VideoProfile == CONFIG_VIDEO_MAIN_10)
	{
		VideoInputFormat = &MFVideoFormat_P010;
		Container = &MFTranscodeContainerType_MPEG4;
		Codec = &MFVideoFormat_AV1;
		Profile = eAVEncAV1VProfile_Main_420_10;
	}
	else
	{
		Assert(0);
	}

	// make sure MFT video encoder exists, some vendors wrongly allow SinkWriter to be created for invalid configuration
	{
		bool Ok = false;

		MFT_REGISTER_TYPE_INFO InputType = { MFMediaType_Video, *VideoInputFormat };
		MFT_REGISTER_TYPE_INFO OutputType = { MFMediaType_Video, *Codec };

		IMFAttributes* EnumAttributes;
		HR(MFCreateAttributes(&EnumAttributes, 1));

		UINT32 Flags = MFT_ENUM_FLAG_SORTANDFILTER;

		if (Config->Config->HardwareEncoder)
		{
			IDXGIDevice* DxgiDevice;
			HR(ID3D11Device_QueryInterface(Device, &IID_IDXGIDevice, (void**)&DxgiDevice));

			IDXGIAdapter* DxgiAdapter;
			HR(IDXGIDevice_GetAdapter(DxgiDevice, &DxgiAdapter));
			IDXGIDevice_Release(DxgiDevice);

			DXGI_ADAPTER_DESC AdapterDesc;
			IDXGIAdapter_GetDesc(DxgiAdapter, &AdapterDesc);
			IDXGIAdapter_Release(DxgiAdapter);

			HR(IMFAttributes_SetBlob(EnumAttributes, &MFT_ENUM_ADAPTER_LUID, (UINT8*)&AdapterDesc.AdapterLuid, sizeof(AdapterDesc.AdapterLuid)));

			Flags |= MFT_ENUM_FLAG_ASYNCMFT | MFT_ENUM_FLAG_HARDWARE;
		}
		else
		{
			Flags |= MFT_ENUM_FLAG_SYNCMFT;
		}

		UINT32 ActivateCount = 0;
		IMFActivate** Activate = NULL;
		if (SUCCEEDED(MFTEnum2(MFT_CATEGORY_VIDEO_ENCODER, Flags, &InputType, &OutputType, EnumAttributes, &Activate, &ActivateCount)) && ActivateCount != 0)
		{
			Ok = true;
		}

		if (Activate)
		{
			for (size_t ActivateIndex = 0; ActivateIndex != ActivateCount; ActivateIndex++)
			{
				IMFActivate_Release(Activate[ActivateIndex]);
			}
			CoTaskMemFree(Activate);
		}
		IMFAttributes_Release(EnumAttributes);

		if (!Ok)
		{
			CamStudio_ShowMessage(L"Cannot find video encoder!", CAMSTUDIO_TITLE, MB_ICONERROR);
			goto bail;
		}
	}

	// https://github.com/mpv-player/mpv/blob/release/0.38/video/csputils.c#L150-L153
	bool IsHD = (OutputWidth >= 1280) || (OutputHeight > 576)
		|| Config->Config->VideoCodec == CONFIG_VIDEO_H265
		|| Config->Config->VideoCodec == CONFIG_VIDEO_AV1;

	// output file
	{
		IMFAttributes* Attributes;
		HR(MFCreateAttributes(&Attributes, 4));
		if (Config->Config->HardwareEncoder)
		{
			HR(IMFAttributes_SetUINT32(Attributes, &MF_READWRITE_ENABLE_HARDWARE_TRANSFORMS, TRUE));

			UINT Token;
			IMFDXGIDeviceManager* Manager;
			HR(MFCreateDXGIDeviceManager(&Token, &Manager));
			HR(IMFDXGIDeviceManager_ResetDevice(Manager, (IUnknown*)Device, Token));
			HR(IMFAttributes_SetUnknown(Attributes, &MF_SINK_WRITER_D3D_MANAGER, (IUnknown*)Manager));

			IMFDXGIDeviceManager_Release(Manager);
		}
		HR(IMFAttributes_SetUINT32(Attributes, &MF_SINK_WRITER_DISABLE_THROTTLING, TRUE));
		HR(IMFAttributes_SetGUID(Attributes, &MF_TRANSCODE_CONTAINERTYPE, Container));
		
		LOG(L"Attempting to create file: %ls", FileName);
		hr = MFCreateSinkWriterFromURL(FileName, NULL, Attributes, &Writer);
		LOG(L"MFCreateSinkWriterFromURL returned: 0x%08X", hr);
		IMFAttributes_Release(Attributes);

		if (FAILED(hr))
		{
			WCHAR Msg[512];
			StrFormat(Msg, L"Cannot create output mp4 file!\n\nError: 0x%08X\nPath: %ls", hr, FileName);
			CamStudio_ShowMessage(Msg, CAMSTUDIO_TITLE, MB_ICONERROR);
			goto bail;
		}
	}

	// video output type
	{
		IMFMediaType* Type;
		HR(MFCreateMediaType(&Type));

		HR(IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video));
		HR(IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Codec));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_MPEG2_PROFILE, Profile));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_VIDEO_CHROMA_SITING, MFVideoChromaSubsampling_MPEG2));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_VIDEO_NOMINAL_RANGE, MFNominalRange_Wide));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_VIDEO_PRIMARIES, IsHD ? MFVideoPrimaries_BT709 : MFVideoPrimaries_SMPTE170M));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_YUV_MATRIX, IsHD ? MFVideoTransferMatrix_BT709 : MFVideoTransferMatrix_BT601));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_TRANSFER_FUNCTION, MFVideoPrimaries_BT709));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
		HR(IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_RATE, MFT64(Config->FramerateNum, Config->FramerateDen)));
		HR(IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_SIZE, MFT64(OutputWidth, OutputHeight)));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_AVG_BITRATE, Config->Config->VideoBitrate * 1000));

		hr = IMFSinkWriter_AddStream(Writer, Type, &Encoder->VideoStreamIndex);
		IMFMediaType_Release(Type);

		if (FAILED(hr))
		{
			CamStudio_ShowMessage(L"Cannot configure video encoder!", CAMSTUDIO_TITLE, MB_ICONERROR);
			goto bail;
		}
	}

	// video input type, NV12 or P010 format
	{
		IMFMediaType* Type;
		HR(MFCreateMediaType(&Type));
		HR(IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Video));
		HR(IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, VideoInputFormat));
		HR(IMFMediaType_SetUINT32(Type, &MF_MT_INTERLACE_MODE, MFVideoInterlace_Progressive));
		HR(IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_RATE, MFT64(Config->FramerateNum, Config->FramerateDen)));
		HR(IMFMediaType_SetUINT64(Type, &MF_MT_FRAME_SIZE, MFT64(OutputWidth, OutputHeight)));

		hr = IMFSinkWriter_SetInputMediaType(Writer, Encoder->VideoStreamIndex, Type, NULL);
		IMFMediaType_Release(Type);

		if (FAILED(hr))
		{
			CamStudio_ShowMessage(L"Cannot configure video encoder input!", CAMSTUDIO_TITLE, MB_ICONERROR);
			goto bail;
		}
	}

	// video encoder parameters
	{
		ICodecAPI* Codec;
		HR(IMFSinkWriter_GetServiceForStream(Writer, 0, &GUID_NULL, &IID_ICodecAPI, (LPVOID*)&Codec));

		// VBR rate control
		VARIANT RateControl = { .vt = VT_UI4, .ulVal = eAVEncCommonRateControlMode_UnconstrainedVBR };
		ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonRateControlMode, &RateControl);

		// VBR bitrate to use, some MFT encoders override MF_MT_AVG_BITRATE setting with this one
		VARIANT Bitrate = { .vt = VT_UI4, .ulVal = Config->Config->VideoBitrate * 1000 };
		ICodecAPI_SetValue(Codec, &CODECAPI_AVEncCommonMeanBitRate, &Bitrate);

		// set GOP size to 4 seconds
		VARIANT GopSize = { .vt = VT_UI4, .ulVal = MUL_DIV_ROUND_UP(4, Config->FramerateNum, Config->FramerateDen) };
		ICodecAPI_SetValue(Codec, &CODECAPI_AVEncMPVGOPSize, &GopSize);

		// disable low latency, for higher quality & better performance
		VARIANT LowLatency = { .vt = VT_BOOL, .boolVal = VARIANT_FALSE };
		ICodecAPI_SetValue(Codec, &CODECAPI_AVLowLatencyMode, &LowLatency);

		// enable 2 B-frames, for better compression
		VARIANT Bframes = { .vt = VT_UI4, .ulVal = 2 };
		ICodecAPI_SetValue(Codec, &CODECAPI_AVEncMPVDefaultBPictureCount, &Bframes);

		ICodecAPI_Release(Codec);
	}

	if (Config->AudioFormat)
	{
		HR(CoCreateInstance(&CLSID_CResamplerMediaObject, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (LPVOID*)&Resampler));

		// audio resampler input
		{
			IMFMediaType* Type;
			HR(MFCreateMediaType(&Type));
			HR(MFInitMediaTypeFromWaveFormatEx(Type, Config->AudioFormat, sizeof(*Config->AudioFormat) + Config->AudioFormat->cbSize));
			HR(IMFTransform_SetInputType(Resampler, 0, Type, 0));
			IMFMediaType_Release(Type);
		}

		// audio resampler output
		{
			WAVEFORMATEX Format =
			{
				.wFormatTag = WAVE_FORMAT_PCM,
				.nChannels = (WORD)Config->Config->AudioChannels,
				.nSamplesPerSec = Config->Config->AudioSamplerate,
				.wBitsPerSample = sizeof(short) * 8,
			};
			Format.nBlockAlign = Format.nChannels * Format.wBitsPerSample / 8;
			Format.nAvgBytesPerSec = Format.nSamplesPerSec * Format.nBlockAlign;

			IMFMediaType* Type;
			HR(MFCreateMediaType(&Type));
			HR(MFInitMediaTypeFromWaveFormatEx(Type, &Format, sizeof(Format)));
			HR(IMFTransform_SetOutputType(Resampler, 0, Type, 0));
			IMFMediaType_Release(Type);
		}

		HR(IMFTransform_ProcessMessage(Resampler, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0));

		// audio output type
		{
			const GUID* Codec = &((GUID[]){ MFAudioFormat_AAC, MFAudioFormat_FLAC })[Config->Config->AudioCodec];

			IMFMediaType* Type;
			HR(MFCreateMediaType(&Type));
			HR(IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio));
			HR(IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Codec));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Config->Config->AudioSamplerate));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Config->Config->AudioChannels));
			if (Config->Config->AudioCodec == CONFIG_AUDIO_AAC)
			{
				HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Config->Config->AudioBitrate * 1000 / 8));
			}

			hr = IMFSinkWriter_AddStream(Writer, Type, &Encoder->AudioStreamIndex);
			IMFMediaType_Release(Type);

			if (FAILED(hr))
			{
				CamStudio_ShowMessage(L"Cannot configure audio encoder output!", CAMSTUDIO_TITLE, MB_ICONERROR);
				goto bail;
			}
		}

		// audio input type
		{
			IMFMediaType* Type;
			HR(MFCreateMediaType(&Type));
			HR(IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio));
			HR(IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFAudioFormat_PCM));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Config->Config->AudioSamplerate));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Config->Config->AudioChannels));

			hr = IMFSinkWriter_SetInputMediaType(Writer, Encoder->AudioStreamIndex, Type, NULL);
			IMFMediaType_Release(Type);

			if (FAILED(hr))
			{
				CamStudio_ShowMessage(L"Cannot configure audio encoder input!", CAMSTUDIO_TITLE, MB_ICONERROR);
				goto bail;
			}
		}

	// Microphone stream (if enabled)
	if (Config->CaptureMicrophone && Config->MicFormat)
	{
		IMFTransform* MicResampler;
		HR(CoCreateInstance(&CLSID_CResamplerMediaObject, NULL, CLSCTX_INPROC_SERVER, &IID_IMFTransform, (LPVOID*)&MicResampler));

		// mic resampler input
		{
			IMFMediaType* Type;
			HR(MFCreateMediaType(&Type));
			HR(MFInitMediaTypeFromWaveFormatEx(Type, Config->MicFormat, sizeof(*Config->MicFormat) + Config->MicFormat->cbSize));
			HR(IMFTransform_SetInputType(MicResampler, 0, Type, 0));
			IMFMediaType_Release(Type);
		}

		// mic resampler output (same format as audio)
		{
			WAVEFORMATEX Format =
			{
				.wFormatTag = WAVE_FORMAT_PCM,
				.nChannels = (WORD)Config->Config->AudioChannels,
				.nSamplesPerSec = Config->Config->AudioSamplerate,
				.wBitsPerSample = sizeof(short) * 8,
			};
			Format.nBlockAlign = Format.nChannels * Format.wBitsPerSample / 8;
			Format.nAvgBytesPerSec = Format.nSamplesPerSec * Format.nBlockAlign;

			IMFMediaType* Type;
			HR(MFCreateMediaType(&Type));
			HR(MFInitMediaTypeFromWaveFormatEx(Type, &Format, sizeof(Format)));
			HR(IMFTransform_SetOutputType(MicResampler, 0, Type, 0));
			IMFMediaType_Release(Type);
		}

		HR(IMFTransform_ProcessMessage(MicResampler, MFT_MESSAGE_NOTIFY_BEGIN_STREAMING, 0));

		// mic output type (same codec as audio)
		{
			const GUID* Codec = &((GUID[]){ MFAudioFormat_AAC, MFAudioFormat_FLAC })[Config->Config->AudioCodec];

			IMFMediaType* Type;
			HR(MFCreateMediaType(&Type));
			HR(IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio));
			HR(IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, Codec));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Config->Config->AudioSamplerate));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Config->Config->AudioChannels));
			if (Config->Config->AudioCodec == CONFIG_AUDIO_AAC)
			{
				HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_AVG_BYTES_PER_SECOND, Config->Config->AudioBitrate * 1000 / 8));
			}

			hr = IMFSinkWriter_AddStream(Writer, Type, &Encoder->MicStreamIndex);
			IMFMediaType_Release(Type);

			if (FAILED(hr))
			{
				CamStudio_ShowMessage(L"Cannot configure microphone encoder output!", CAMSTUDIO_TITLE, MB_ICONERROR);
				goto bail;
			}
		}

		// mic input type
		{
			IMFMediaType* Type;
			HR(MFCreateMediaType(&Type));
			HR(IMFMediaType_SetGUID(Type, &MF_MT_MAJOR_TYPE, &MFMediaType_Audio));
			HR(IMFMediaType_SetGUID(Type, &MF_MT_SUBTYPE, &MFAudioFormat_PCM));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_BITS_PER_SAMPLE, 16));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_SAMPLES_PER_SECOND, Config->Config->AudioSamplerate));
			HR(IMFMediaType_SetUINT32(Type, &MF_MT_AUDIO_NUM_CHANNELS, Config->Config->AudioChannels));

			hr = IMFSinkWriter_SetInputMediaType(Writer, Encoder->MicStreamIndex, Type, NULL);
			IMFMediaType_Release(Type);

			if (FAILED(hr))
			{
				CamStudio_ShowMessage(L"Cannot configure microphone encoder input!", CAMSTUDIO_TITLE, MB_ICONERROR);
				goto bail;
			}
		}

		Encoder->MicResampler = MicResampler;
	}
	}

	hr = IMFSinkWriter_BeginWriting(Writer);
	if (FAILED(hr))
	{
		CamStudio_ShowMessage(L"Cannot start writing to mp4 file!", CAMSTUDIO_TITLE, MB_ICONERROR);
		goto bail;
	}

	// input texture
	{
		TexResize_Create(&Encoder->Resize, Device, InputWidth, InputHeight, OutputWidth, OutputHeight, Config->Config->GammaCorrectResize, D3D11_BIND_RENDER_TARGET);

		D3D11_RENDER_TARGET_VIEW_DESC InputViewDesc =
		{
			.Format = DXGI_FORMAT_B8G8R8A8_UNORM,
			.ViewDimension = D3D11_RTV_DIMENSION_TEXTURE2D,
		};
		ID3D11Device_CreateRenderTargetView(Device, (ID3D11Resource*)Encoder->Resize.InputTexture, &InputViewDesc, &Encoder->InputView);

		FLOAT Black[] = { 0, 0, 0, 0 };
		ID3D11DeviceContext_ClearRenderTargetView(Context, Encoder->InputView, Black);
	}

	// yuv converter
	{
		YuvColorSpace ColorSpace = IsHD ? YuvColorSpace_BT709 : YuvColorSpace_BT601;
		YuvConvert_Create(&Encoder->Convert, Device, Encoder->Resize.OutputTexture, OutputWidth, OutputHeight, ColorSpace, Config->Config->ImprovedColorConversion);

		DXGI_FORMAT ConvertFormat = IsEqualGUID(VideoInputFormat, &MFVideoFormat_NV12) ? DXGI_FORMAT_NV12 : DXGI_FORMAT_P010;

		for (size_t OutputIndex = 0; OutputIndex < ENCODER_VIDEO_BUFFER_COUNT; OutputIndex++)
		{
			YuvConvertOutput_Create(&Encoder->ConvertOutput[OutputIndex], Device, OutputWidth, OutputHeight, ConvertFormat);
			ID3D11Texture2D* ConvertOutputTexture = Encoder->ConvertOutput[OutputIndex].Texture;

			IMFSample* VideoSample;
			HR(MFCreateVideoSampleFromSurface(NULL, &VideoSample));

			IMFMediaBuffer* Buffer;
			HR(MFCreateDXGISurfaceBuffer(&IID_ID3D11Texture2D, (IUnknown*)ConvertOutputTexture, 0, FALSE, &Buffer));

			UINT32 MaxLength;
			HR(IMFMediaBuffer_GetMaxLength(Buffer, &MaxLength));
			HR(IMFMediaBuffer_SetCurrentLength(Buffer, MaxLength));

			HR(IMFSample_AddBuffer(VideoSample, Buffer));
			IMFMediaBuffer_Release(Buffer);

			Encoder->VideoSample[OutputIndex] = VideoSample;
		}
	}

	Encoder->InputWidth = Config->Width;
	Encoder->InputHeight = Config->Height;
	Encoder->OutputWidth = OutputWidth;
	Encoder->OutputHeight = OutputHeight;
	Encoder->FramerateNum = Config->FramerateNum;
	Encoder->FramerateDen = Config->FramerateDen;
	Encoder->VideoDiscontinuity = 0;
	Encoder->LastStatsTick = 0;
	Encoder->VideoHaveLastFrame = FALSE;
	InterlockedExchange(&Encoder->WriteFailed, 0);
	Encoder->VideoLastFrameSampleIndex = 0;
	Encoder->VideoLastTime = 0x8000000000000000ULL; // some large time in future

	Assert(ENCODER_VIDEO_BUFFER_COUNT <= 64);
	atomic_init(&Encoder->VideoSampleAvailable, (1ULL << ENCODER_VIDEO_BUFFER_COUNT) - 1);

	if (Encoder->AudioStreamIndex >= 0)
	{
		// resampler input sample
		HR(MFCreateSample(&Encoder->AudioInputSample));

		// resampler output & audio encoding input buffer/samples
		for (int i = 0; i < ENCODER_AUDIO_BUFFER_COUNT; i++)
		{
			IMFSample* Sample;
			IMFMediaBuffer* Buffer;
			IMFTrackedSample* Tracked;

			HR(MFCreateTrackedSample(&Tracked));
			HR(IMFTrackedSample_QueryInterface(Tracked, &IID_IMFSample, (LPVOID*)&Sample));
			HR(MFCreateMemoryBuffer(Config->Config->AudioSamplerate * Config->Config->AudioChannels * sizeof(short), &Buffer));
			HR(IMFSample_AddBuffer(Sample, Buffer));
			IMFMediaBuffer_Release(Buffer);
			IMFTrackedSample_Release(Tracked);

			Encoder->AudioSample[i] = Sample;
		}

		Encoder->AudioFrameSize = Config->AudioFormat->nBlockAlign;
		Encoder->AudioSampleRate = Config->AudioFormat->nSamplesPerSec;
		Encoder->Resampler = Resampler;

		Assert(ENCODER_AUDIO_BUFFER_COUNT <= 64);
		atomic_init(&Encoder->AudioSampleAvailable, (1ULL << ENCODER_AUDIO_BUFFER_COUNT) - 1);
	}

	if (Encoder->MicStreamIndex >= 0)
	{
		// mic resampler input sample
		HR(MFCreateSample(&Encoder->MicInputSample));

		// mic resampler output & encoding input buffer/samples
		for (int i = 0; i < ENCODER_AUDIO_BUFFER_COUNT; i++)
		{
			IMFSample* Sample;
			IMFMediaBuffer* Buffer;
			IMFTrackedSample* Tracked;

			HR(MFCreateTrackedSample(&Tracked));
			HR(IMFTrackedSample_QueryInterface(Tracked, &IID_IMFSample, (LPVOID*)&Sample));
			HR(MFCreateMemoryBuffer(Config->Config->AudioSamplerate * Config->Config->AudioChannels * sizeof(short), &Buffer));
			HR(IMFSample_AddBuffer(Sample, Buffer));
			IMFMediaBuffer_Release(Buffer);
			IMFTrackedSample_Release(Tracked);

			Encoder->MicSample[i] = Sample;
		}

		Encoder->MicFrameSize = Config->MicFormat->nBlockAlign;
		Encoder->MicSampleRate = Config->MicFormat->nSamplesPerSec;

		Assert(ENCODER_AUDIO_BUFFER_COUNT <= 64);
		atomic_init(&Encoder->MicSampleAvailable, (1ULL << ENCODER_AUDIO_BUFFER_COUNT) - 1);
	}

	ID3D11DeviceContext_AddRef(Context);
	ID3D11Multithread_AddRef(Multithread);
	Encoder->Context = Context;
	Encoder->Multithread = Multithread;

	Encoder->StartTime = 0;
	Encoder->AudioNextSampleTime = 0;
	Encoder->MicNextSampleTime = 0;
	Encoder->FinalEndTime = 0;
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	atomic_store_explicit(&Encoder->DiagVideoSampleWaitFailures, 0, memory_order_relaxed);
	atomic_store_explicit(&Encoder->DiagVideoDuplicateFrames, 0, memory_order_relaxed);
	atomic_store_explicit(&Encoder->DiagVideoStreamTicks, 0, memory_order_relaxed);
#endif
	atomic_store_explicit(&Encoder->DiagAudioBackpressure, 0, memory_order_relaxed);
	atomic_store_explicit(&Encoder->DiagMicBackpressure, 0, memory_order_relaxed);
	atomic_store_explicit(&Encoder->DiagAudioDropped, 0, memory_order_relaxed);
	atomic_store_explicit(&Encoder->DiagMicDropped, 0, memory_order_relaxed);
	atomic_store_explicit(&Encoder->VideoFramesWritten, 0, memory_order_relaxed);
	Encoder->Writer = Writer;
	Writer = NULL;
	Resampler = NULL;
	Result = TRUE;

	// Last step: start the thread that owns every writer/MFT call. From here
	// on, the capture, update and audio paths only enqueue work.
	Encoder->TimePeriod = 0;
	Encoder__QueueInit(Encoder);
	if (Encoder->WorkerEvent == NULL)
	{
		Result = FALSE;
	}
	else
	{
		Encoder->WorkerThread = CreateThread(NULL, 0, &Encoder__WorkerProc, Encoder, 0, NULL);
		if (Encoder->WorkerThread == NULL)
		{
			Result = FALSE;
		}
		else
		{
			InterlockedExchange(&Encoder->QueueAccepting, 1);
		}
	}

bail:
	if (!Result && Encoder->Writer != NULL)
	{
		IMFSinkWriter_Release(Encoder->Writer);
		Encoder->Writer = NULL;
		DeleteFileW(FileName);
	}
	if (Resampler)
	{
		IMFTransform_Release(Resampler);
	}
	if (Writer)
	{
		IMFSinkWriter_Release(Writer);
		DeleteFileW(FileName);
	}

	ID3D11Multithread_Release(Multithread);
	ID3D11DeviceContext_Release(Context);

	return Result;
}

static BOOL Encoder__Finalize(Encoder* Encoder)
{
	if (Encoder->AudioStreamIndex >= 0)
	{
		Encoder__SetStage(Encoder, ENCODER_STAGE_FLUSH_AUDIO);
		HR(IMFTransform_ProcessMessage(Encoder->Resampler, MFT_MESSAGE_COMMAND_DRAIN, 0));
		Encoder__OutputAudioSamples(Encoder, ENCODER_AUDIO_DRAIN_WAIT_MS);
		IMFTransform_Release(Encoder->Resampler);

	}

	if (Encoder->MicStreamIndex >= 0)
	{
		Encoder__SetStage(Encoder, ENCODER_STAGE_FLUSH_MIC);
		HR(IMFTransform_ProcessMessage(Encoder->MicResampler, MFT_MESSAGE_COMMAND_DRAIN, 0));
		Encoder__OutputMicSamples(Encoder, ENCODER_AUDIO_DRAIN_WAIT_MS);
		IMFTransform_Release(Encoder->MicResampler);
	}

	// The caller renames the temporary file on success and keeps it on failure,
	// so a file that cannot be finished is never presented as a normal save.
	Encoder__SetStage(Encoder, ENCODER_STAGE_FINALIZE);
	HRESULT FinalizeResult = E_FAIL;
	if (Encoder->Writer)
	{
		// The last timestamp the writer processed is the best source for the
		// container duration. Capture it before Finalize releases the writer.
		MF_SINK_WRITER_STATISTICS Stats = { .cb = sizeof(Stats) };
		LONGLONG EndTime = 0;
		if (SUCCEEDED(IMFSinkWriter_GetStatistics(Encoder->Writer, Encoder->VideoStreamIndex, &Stats)))
		{
			EndTime = Stats.llLastTimestampProcessed;
		}
		if (Encoder->AudioStreamIndex >= 0 &&
			SUCCEEDED(IMFSinkWriter_GetStatistics(Encoder->Writer, Encoder->AudioStreamIndex, &Stats)) &&
			Stats.llLastTimestampProcessed > EndTime)
		{
			EndTime = Stats.llLastTimestampProcessed;
		}
		Encoder->FinalEndTime = EndTime;

		FinalizeResult = IMFSinkWriter_Finalize(Encoder->Writer);
		IMFSinkWriter_Release(Encoder->Writer);
		Encoder->Writer = NULL;
	}

	if (Encoder->AudioStreamIndex >= 0)
	{
		for (int i = 0; i < ENCODER_AUDIO_BUFFER_COUNT; i++)
		{
			IMFSample_Release(Encoder->AudioSample[i]);
		}
		IMFSample_Release(Encoder->AudioInputSample);

	}

	if (Encoder->MicStreamIndex >= 0)
	{
		for (int i = 0; i < ENCODER_AUDIO_BUFFER_COUNT; i++)
		{
			IMFSample_Release(Encoder->MicSample[i]);
		}
		IMFSample_Release(Encoder->MicInputSample);
	}

	for (size_t OutputIndex = 0; OutputIndex < ENCODER_VIDEO_BUFFER_COUNT; OutputIndex++)
	{
		YuvConvertOutput_Release(&Encoder->ConvertOutput[OutputIndex]);
		IMFSample_Release(Encoder->VideoSample[OutputIndex]);
	}
	YuvConvert_Release(&Encoder->Convert);
	TexResize_Release(&Encoder->Resize);
	ID3D11RenderTargetView_Release(Encoder->InputView);

	ID3D11Multithread_Release(Encoder->Multithread);
	ID3D11DeviceContext_Release(Encoder->Context);

	Encoder__SetStage(Encoder, ENCODER_STAGE_IDLE);
	return SUCCEEDED(FinalizeResult);
}

BOOL Encoder_Stop(Encoder* Encoder)
{
	if (Encoder->Abandoned || Encoder->WorkerThread == NULL)
	{
		return FALSE;
	}

	// Stop accepting new work, then let the worker empty the queue and
	// finalize, with a deadline. A writer call that never returns must not turn
	// stop into an unkillable state again.
	//
	// No lock here on purpose: the queue lock is only ever held for a few
	// instructions, but taking it would be another unbounded wait if the worker
	// wedged at exactly that point. The flags are atomic, and any item that
	// races in is still processed by the drain loop.
	InterlockedExchange(&Encoder->QueueAccepting, 0);
	InterlockedExchange(&Encoder->DrainRequested, 1);
	SetEvent(Encoder->WorkerEvent);

	if (WaitForSingleObject(Encoder->WorkerThread, ENCODER_STOP_JOIN_MS) != WAIT_OBJECT_0)
	{
		// The worker is stuck inside a writer call. Leave it, and everything it
		// references, alone: the process exits with the encoder abandoned.
		Encoder->StopTimedOut = TRUE;
		Encoder->Abandoned = TRUE;
		return FALSE;
	}

	CloseHandle(Encoder->WorkerThread);
	Encoder->WorkerThread = NULL;

	return InterlockedCompareExchange(&Encoder->FinalizeOk, 0, 0) != 0;
}

static BOOL Encoder__WriteVideoSample(Encoder* Encoder, DWORD Index, LONGLONG Timestamp)
{
	IMFSample* Sample = Encoder->VideoSample[Index];
	LONGLONG Duration = MFllMulDiv(Encoder->FramerateDen, MF_UNITS_PER_SECOND, Encoder->FramerateNum, 0);
	HR(IMFSample_SetSampleDuration(Sample, Duration));
	HR(IMFSample_SetSampleTime(Sample, Timestamp));

	if (InterlockedExchange(&Encoder->VideoDiscontinuity, 0))
	{
		HR(IMFSample_SetUINT32(Sample, &MFSampleExtension_Discontinuity, TRUE));
	}
	else
	{
		IMFSample_DeleteItem(Sample, &MFSampleExtension_Discontinuity);
	}

	IMFTrackedSample* Tracked;
	HR(IMFSample_QueryInterface(Sample, &IID_IMFTrackedSample, (LPVOID*)&Tracked));
	IMFTrackedSample_SetAllocator(Tracked, &Encoder->VideoSampleCallback, NULL);
	IMFTrackedSample_Release(Tracked);

	HRESULT Hr = IMFSinkWriter_WriteSample(Encoder->Writer, Encoder->VideoStreamIndex, Sample);
	if (FAILED(Hr))
	{
		// A refused write means the file is no longer being written; the capture
		// side stops the recording so disk-full cannot masquerade as dropped frames.
		InterlockedExchange(&Encoder->WriteFailed, 1);
		atomic_fetch_or(&Encoder->VideoSampleAvailable, 1ULL << Index);
		Assert(SUCCEEDED(Hr));
		return FALSE;
	}

	IMFSample_Release(Sample);
	atomic_fetch_add_explicit(&Encoder->VideoFramesWritten, 1, memory_order_relaxed);
	Encoder->VideoHaveLastFrame = TRUE;
	Encoder->VideoLastFrameSampleIndex = Index;
	return TRUE;
}

static BOOL Encoder__TryTakeVideoSample(Encoder* Encoder, DWORD WaitTimeoutMs, DWORD* OutIndex)
{
	uint64_t Available = atomic_load(&Encoder->VideoSampleAvailable);
	if (Available == 0 && WaitTimeoutMs > 0)
	{
		uint64_t Zero = 0;
		WaitOnAddress((PVOID)&Encoder->VideoSampleAvailable, &Zero, sizeof(Zero), WaitTimeoutMs);
		Available = atomic_load(&Encoder->VideoSampleAvailable);
	}

	if (Available == 0)
	{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		atomic_fetch_add_explicit(&Encoder->DiagVideoSampleWaitFailures, 1, memory_order_relaxed);
#endif
		return FALSE;
	}

	DWORD Index;
	_BitScanForward64(&Index, Available);
	atomic_fetch_and(&Encoder->VideoSampleAvailable, ~(1ULL << Index));
	*OutIndex = Index;
	return TRUE;
}

BOOL Encoder_NewFrame(Encoder* Encoder, ID3D11Texture2D* Texture, RECT Rect, UINT64 Time, UINT64 TimePeriod)
{
	Encoder->TimePeriod = TimePeriod;

	DWORD Index;
	if (!Encoder__TryTakeVideoSample(Encoder, 2, &Index))
	{
		// Dropped frame: no sample was free. No stream tick here any more - the
		// writer belongs to the encoder thread. The gap is marked for the next
		// written frame, or filled by Encoder_Update if capture itself stalls.
		InterlockedExchange(&Encoder->VideoDiscontinuity, 1);
		return FALSE;
	}

	ID3D11DeviceContext* Context = Encoder->Context;
	ID3D11Multithread_Enter(Encoder->Multithread);

	// copy to input texture
	{
		D3D11_BOX Box =
		{
			.left = Rect.left,
			.top = Rect.top,
			.right = Rect.right,
			.bottom = Rect.bottom,
			.front = 0,
			.back = 1,
		};

		DWORD Width = Box.right - Box.left;
		DWORD Height = Box.bottom - Box.top;
		if (Width < Encoder->InputWidth || Height < Encoder->InputHeight)
		{
			FLOAT Black[] = { 0, 0, 0, 0 };
			ID3D11DeviceContext_ClearRenderTargetView(Context, Encoder->InputView, Black);

			Box.right = Box.left + min(Encoder->InputWidth, Box.right);
			Box.bottom = Box.top + min(Encoder->InputHeight, Box.bottom);
		}
		ID3D11DeviceContext_CopySubresourceRegion(Context, (ID3D11Resource*)Encoder->Resize.InputTexture, 0, 0, 0, 0, (ID3D11Resource*)Texture, 0, &Box);
	}

	// resize if needed
	TexResize_Dispatch(&Encoder->Resize, Context);

	// convert to YUV
	YuvConvert_Dispatch(&Encoder->Convert, Context, &Encoder->ConvertOutput[Index]);

	ID3D11DeviceContext_Flush(Context);
	ID3D11Multithread_Leave(Encoder->Multithread);

	EncoderWorkItem Item = { 0 };
	Item.Kind = ENCODER_WORK_VIDEO_FRAME;
	Item.SampleIndex = Index;
	Item.Time = Time;
	Item.TimePeriod = TimePeriod;
	if (!Encoder__Enqueue(Encoder, &Item))
	{
		// The encoder thread is behind. Drop this frame instead of blocking the
		// capture callback on the writer, which is what used to wedge stop.
		Encoder__ReleaseVideoSample(Encoder, Index);
		InterlockedExchange(&Encoder->VideoDiscontinuity, 1);
		return FALSE;
	}

	return TRUE;
}

typedef struct
{
	IMFMediaBuffer Buffer;
	uint8_t* SampleData;
	uint32_t SampleByteCount;
	uint32_t References;
}
EncoderAudioBuffer;

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__QueryInterface(IMFMediaBuffer* This, REFIID Riid, void** Object)
{
	if (Object == NULL)
	{
		return E_POINTER;
	}
	if (IsEqualGUID(Riid, &IID_IMFMediaBuffer) || IsEqualGUID(Riid, &IID_IUnknown))
	{
		*Object = This;
		return S_OK;
	}
	return E_NOINTERFACE;
}

static ULONG STDMETHODCALLTYPE EncoderAudioBuffer__AddRef(IMFMediaBuffer* This)
{
	EncoderAudioBuffer* Buffer = CONTAINING_RECORD(This, EncoderAudioBuffer, Buffer);
	return Buffer->References += 1;
}

static ULONG STDMETHODCALLTYPE EncoderAudioBuffer__Release(IMFMediaBuffer* This)
{
	EncoderAudioBuffer* Buffer = CONTAINING_RECORD(This, EncoderAudioBuffer, Buffer);
	return Buffer->References -= 1;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__Lock(IMFMediaBuffer* This, BYTE** OutBuffer, DWORD* OutMaxLength, DWORD* OutCurrentLength)
{
	EncoderAudioBuffer* Buffer = CONTAINING_RECORD(This, EncoderAudioBuffer, Buffer);
	*OutBuffer = Buffer->SampleData;
	if (OutMaxLength)
	{
		*OutMaxLength = Buffer->SampleByteCount;
	}
	if (OutCurrentLength)
	{
		*OutCurrentLength = Buffer->SampleByteCount;
	}
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__Unlock(IMFMediaBuffer* This)
{
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__GetCurrentLength(IMFMediaBuffer* This, DWORD* OutCurrentLength)
{
	EncoderAudioBuffer* Buffer = CONTAINING_RECORD(This, EncoderAudioBuffer, Buffer);
	*OutCurrentLength = Buffer->SampleByteCount;
	return S_OK;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__SetCurrentLength(IMFMediaBuffer* This, DWORD InCurrentLength)
{
	return E_NOTIMPL;
}

static HRESULT STDMETHODCALLTYPE EncoderAudioBuffer__GetMaxLength(IMFMediaBuffer* This, DWORD* OutMaxLength)
{
	EncoderAudioBuffer* Buffer = CONTAINING_RECORD(This, EncoderAudioBuffer, Buffer);
	*OutMaxLength = Buffer->SampleByteCount;
	return S_OK;
}

static IMFMediaBufferVtbl EncoderAudioBufferVtbl =
{
	.QueryInterface   = &EncoderAudioBuffer__QueryInterface,
	.AddRef           = &EncoderAudioBuffer__AddRef,
	.Release          = &EncoderAudioBuffer__Release,
	.Lock             = &EncoderAudioBuffer__Lock,
	.Unlock           = &EncoderAudioBuffer__Unlock,
	.GetCurrentLength = &EncoderAudioBuffer__GetCurrentLength,
	.SetCurrentLength = &EncoderAudioBuffer__SetCurrentLength,
	.GetMaxLength     = &EncoderAudioBuffer__GetMaxLength,
};

// Producer side: copy the block and hand it to the encoder thread. FALSE means
// the queue is full, which the caller treats exactly like MFT backpressure:
// keep the block pending and retry on the next tick.
static BOOL Encoder__EnqueueAudio(Encoder* Encoder, int Kind, LPCVOID Samples, DWORD FrameCount, UINT64 Time, UINT64 TimePeriod, DWORD FrameSize)
{
	if (FrameCount == 0)
	{
		return TRUE;
	}

	DWORD ByteCount = FrameCount * FrameSize;
	void* Copy = malloc(ByteCount);
	if (Copy == NULL)
	{
		return FALSE;
	}
	CopyMemory(Copy, Samples, ByteCount);

	EncoderWorkItem Item = { 0 };
	Item.Kind = Kind;
	Item.Time = Time;
	Item.TimePeriod = TimePeriod;
	Item.AudioData = Copy;
	Item.FrameCount = FrameCount;
	if (!Encoder__Enqueue(Encoder, &Item))
	{
		free(Copy);
		return FALSE;
	}
	return TRUE;
}

BOOL Encoder_NewSamples(Encoder* Encoder, LPCVOID Samples, DWORD FrameCount, UINT64 Time, UINT64 TimePeriod)
{
	Encoder->TimePeriod = TimePeriod;
	return Encoder__EnqueueAudio(Encoder, ENCODER_WORK_AUDIO_SYSTEM, Samples, FrameCount, Time, TimePeriod, Encoder->AudioFrameSize);
}

BOOL Encoder_NewMicSamples(Encoder* Encoder, LPCVOID Samples, DWORD FrameCount, UINT64 Time, UINT64 TimePeriod)
{
	Encoder->TimePeriod = TimePeriod;
	return Encoder__EnqueueAudio(Encoder, ENCODER_WORK_AUDIO_MIC, Samples, FrameCount, Time, TimePeriod, Encoder->MicFrameSize);
}

static BOOL Encoder__WriteAudioSamples(Encoder* Encoder, LPCVOID Samples, DWORD FrameCount, UINT64 Time, UINT64 TimePeriod)
{
	DWORD ByteCount = FrameCount * Encoder->AudioFrameSize;
	IMFSample* AudioSample = Encoder->AudioInputSample;
	IMFMediaBuffer* InputBuffer;
	HR(MFCreateMemoryBuffer(ByteCount, &InputBuffer));
	BYTE* Data = NULL;
	DWORD MaxLen = 0;
	DWORD CurLen = 0;
	HR(IMFMediaBuffer_Lock(InputBuffer, &Data, &MaxLen, &CurLen));
	CopyMemory(Data, Samples, ByteCount);
	HR(IMFMediaBuffer_Unlock(InputBuffer));
	HR(IMFMediaBuffer_SetCurrentLength(InputBuffer, ByteCount));
	HR(IMFSample_AddBuffer(AudioSample, InputBuffer));
	IMFMediaBuffer_Release(InputBuffer);

	// setup input time & duration
	Assert(Encoder->StartTime != 0);
	LONGLONG Duration = MFllMulDiv(FrameCount, MF_UNITS_PER_SECOND, Encoder->AudioSampleRate, 0);
	LONGLONG Timestamp = MFllMulDiv(Time - Encoder->StartTime, MF_UNITS_PER_SECOND, TimePeriod, 0);
	if (Timestamp < Encoder->AudioNextSampleTime)
	{
		Timestamp = Encoder->AudioNextSampleTime;
	}
	HR(IMFSample_SetSampleDuration(AudioSample, Duration));
	HR(IMFSample_SetSampleTime(AudioSample, Timestamp));
	Encoder->AudioNextSampleTime = Timestamp + Duration;

	if (!Encoder__SubmitAudioInput(Encoder, Encoder->Resampler, AudioSample, FALSE))
	{
		HR(IMFSample_RemoveAllBuffers(AudioSample));
		atomic_fetch_add_explicit(&Encoder->DiagAudioDropped, 1, memory_order_relaxed);
		return FALSE;
	}

	HR(IMFSample_RemoveAllBuffers(AudioSample));
	return TRUE;
}

static BOOL Encoder__WriteMicSamples(Encoder* Encoder, LPCVOID Samples, DWORD FrameCount, UINT64 Time, UINT64 TimePeriod)
{
	DWORD ByteCount = FrameCount * Encoder->MicFrameSize;
	IMFSample* MicSample = Encoder->MicInputSample;
	IMFMediaBuffer* InputBuffer;
	HR(MFCreateMemoryBuffer(ByteCount, &InputBuffer));
	BYTE* Data = NULL;
	DWORD MaxLen = 0;
	DWORD CurLen = 0;
	HR(IMFMediaBuffer_Lock(InputBuffer, &Data, &MaxLen, &CurLen));
	CopyMemory(Data, Samples, ByteCount);
	HR(IMFMediaBuffer_Unlock(InputBuffer));
	HR(IMFMediaBuffer_SetCurrentLength(InputBuffer, ByteCount));
	HR(IMFSample_AddBuffer(MicSample, InputBuffer));
	IMFMediaBuffer_Release(InputBuffer);

	// setup input time & duration
	Assert(Encoder->StartTime != 0);
	LONGLONG Duration = MFllMulDiv(FrameCount, MF_UNITS_PER_SECOND, Encoder->MicSampleRate, 0);
	LONGLONG Timestamp = MFllMulDiv(Time - Encoder->StartTime, MF_UNITS_PER_SECOND, TimePeriod, 0);
	if (Timestamp < Encoder->MicNextSampleTime)
	{
		Timestamp = Encoder->MicNextSampleTime;
	}
	HR(IMFSample_SetSampleDuration(MicSample, Duration));
	HR(IMFSample_SetSampleTime(MicSample, Timestamp));
	Encoder->MicNextSampleTime = Timestamp + Duration;

	if (!Encoder__SubmitAudioInput(Encoder, Encoder->MicResampler, MicSample, TRUE))
	{
		HR(IMFSample_RemoveAllBuffers(MicSample));
		atomic_fetch_add_explicit(&Encoder->DiagMicDropped, 1, memory_order_relaxed);
		return FALSE;
	}

	HR(IMFSample_RemoveAllBuffers(MicSample));
	return TRUE;
}


void Encoder_Update(Encoder* Encoder, UINT64 Time, UINT64 TimePeriod)
{
	Encoder->TimePeriod = TimePeriod;

	EncoderWorkItem Item = { 0 };
	Item.Kind = ENCODER_WORK_VIDEO_TICK;
	Item.Time = Time;
	Item.TimePeriod = TimePeriod;
	// A full queue means the encoder is already saturated; the next update or
	// the next frame carries the timeline forward.
	Encoder__Enqueue(Encoder, &Item);
}

static void Encoder__UpdateOnWorker(Encoder* Encoder, UINT64 Time, UINT64 TimePeriod)
{
	Encoder__SetStage(Encoder, ENCODER_STAGE_VIDEO_TICK);

	if (Encoder->StartTime == 0)
	{
		return;
	}

	UINT64 FramePeriod = DIV_ROUND_UP((UINT64)TimePeriod * Encoder->FramerateDen, Encoder->FramerateNum);
	FramePeriod = max(1, FramePeriod);

	// Fill capture stalls by advancing the timeline, not by copying the last
	// frame on the GPU. A stream tick tells the player to hold the previous
	// picture, which is what the duplicate frame did, but without a graphics
	// call that can block inside a driver while the display is changing.
	if (Encoder->VideoHaveLastFrame)
	{
		UINT64 MaxFill = FramePeriod * ENCODER_VIDEO_MAX_DUPLICATE_FILL_PER_UPDATE;
		UINT64 Target = min(Time, Encoder->VideoLastTime + MaxFill);
		if ((int64_t)(Target - Encoder->VideoLastTime) >= (int64_t)FramePeriod)
		{
			LONGLONG Timestamp = MFllMulDiv(Target - Encoder->StartTime, MF_UNITS_PER_SECOND, TimePeriod, 0);
			HR(IMFSinkWriter_SendStreamTick(Encoder->Writer, Encoder->VideoStreamIndex, Timestamp));
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
			atomic_fetch_add_explicit(&Encoder->DiagVideoDuplicateFrames, 1, memory_order_relaxed);
#endif
			Encoder->VideoLastTime = Target;
		}
	}

	// if there was no frame during last second, add discontinuity
	if ((int64_t)(Time - Encoder->VideoLastTime) >= (int64_t)TimePeriod)
	{
		UINT64 MaxStep = FramePeriod * ENCODER_VIDEO_MAX_TIMESTAMP_STEP_FRAMES;
		UINT64 Delta = Time - Encoder->VideoLastTime;
		UINT64 TickTime = Encoder->VideoLastTime + min(Delta, MaxStep);
		Encoder->VideoLastTime = TickTime;
		LONGLONG Timestamp = MFllMulDiv(TickTime - Encoder->StartTime, MF_UNITS_PER_SECOND, TimePeriod, 0);
		HR(IMFSinkWriter_SendStreamTick(Encoder->Writer, Encoder->VideoStreamIndex, Timestamp));
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
		atomic_fetch_add_explicit(&Encoder->DiagVideoStreamTicks, 1, memory_order_relaxed);
#endif
		Encoder->VideoDiscontinuity = 1;
	}
}

static DWORD Encoder_StatsBitrate(const MF_SINK_WRITER_STATISTICS* Stats)
{
	// llLastTimestampProcessed is the divisor and is 0 on the very first frame.
	if (Stats->llLastTimestampProcessed <= 0)
	{
		return 0;
	}

	return (DWORD)MFllMulDiv(8 * Stats->qwByteCountProcessed, MF_UNITS_PER_SECOND, 1000 * Stats->llLastTimestampProcessed, 0);
}

void Encoder_GetStats(Encoder* Encoder, DWORD* Bitrate, DWORD* LengthMsec, UINT64* FileSize)
{
	MF_SINK_WRITER_STATISTICS Stats = { .cb = sizeof(Stats) };
	HR(IMFSinkWriter_GetStatistics(Encoder->Writer, Encoder->VideoStreamIndex, &Stats));

	*Bitrate = Encoder_StatsBitrate(&Stats);
	*LengthMsec = (DWORD)(Stats.llLastTimestampProcessed / 10000);
	*FileSize = Stats.qwByteCountProcessed;

	if (Encoder->AudioStreamIndex >= 0)
	{
		HR(IMFSinkWriter_GetStatistics(Encoder->Writer, Encoder->AudioStreamIndex, &Stats));
		*Bitrate += Encoder_StatsBitrate(&Stats);
		*FileSize += Stats.qwByteCountProcessed;
	}

}

void Encoder_GetStatsSnapshot(Encoder* Encoder, DWORD* Bitrate, DWORD* LengthMsec, UINT64* FileSize)
{
	if (InterlockedCompareExchange(&Encoder->StatsValid, 0, 0) == 0)
	{
		*Bitrate = 0;
		*LengthMsec = 0;
		*FileSize = 0;
		return;
	}
	*Bitrate = (DWORD)atomic_load_explicit(&Encoder->StatsBitrate, memory_order_relaxed);
	*LengthMsec = (DWORD)atomic_load_explicit(&Encoder->StatsLengthMsec, memory_order_relaxed);
	*FileSize = atomic_load_explicit(&Encoder->StatsFileSize, memory_order_relaxed);
}

static void Encoder__UpdateStatsSnapshot(Encoder* Encoder)
{
	UINT64 TimePeriod = Encoder->TimePeriod;
	UINT64 Now = Encoder__Now();
	if (TimePeriod == 0 || Now - Encoder->LastStatsTick < TimePeriod / 2)
	{
		return;
	}

	DWORD Bitrate, LengthMsec;
	UINT64 FileSize;
	Encoder_GetStats(Encoder, &Bitrate, &LengthMsec, &FileSize);
	atomic_store_explicit(&Encoder->StatsBitrate, (uint32_t)Bitrate, memory_order_relaxed);
	atomic_store_explicit(&Encoder->StatsLengthMsec, LengthMsec, memory_order_relaxed);
	atomic_store_explicit(&Encoder->StatsFileSize, FileSize, memory_order_relaxed);
	InterlockedExchange(&Encoder->StatsValid, 1);
	Encoder->LastStatsTick = Now;
}

static void Encoder__WriteVideoFrame(Encoder* Encoder, DWORD Index, UINT64 Time, UINT64 TimePeriod)
{
	UINT64 FramePeriod = DIV_ROUND_UP((UINT64)TimePeriod * Encoder->FramerateDen, Encoder->FramerateNum);
	FramePeriod = max(1, FramePeriod);

	if (Encoder->StartTime == 0)
	{
		Encoder->StartTime = Time;
	}

	// Keep timeline progression bounded after long stalls/backpressure so
	// timestamp jumps cannot cause multi-second freezes.
	if (Encoder->VideoHaveLastFrame)
	{
		UINT64 MaxTime = Encoder->VideoLastTime + FramePeriod * ENCODER_VIDEO_MAX_TIMESTAMP_STEP_FRAMES;
		if ((int64_t)(Time - MaxTime) > 0)
		{
			Time = MaxTime;
		}
	}

	Encoder__SetStage(Encoder, ENCODER_STAGE_VIDEO_WRITE);
	LONGLONG Timestamp = MFllMulDiv(Time - Encoder->StartTime, MF_UNITS_PER_SECOND, TimePeriod, 0);
	if (!Encoder__WriteVideoSample(Encoder, Index, Timestamp))
	{
		return;
	}
	Encoder->VideoLastTime = Time;
	Encoder__UpdateStatsSnapshot(Encoder);
}

static void Encoder__ProcessItem(Encoder* Encoder, const EncoderWorkItem* Item)
{
	switch (Item->Kind)
	{
		case ENCODER_WORK_VIDEO_FRAME:
		{
			Encoder__WriteVideoFrame(Encoder, Item->SampleIndex, Item->Time, Item->TimePeriod);
			break;
		}
		case ENCODER_WORK_VIDEO_TICK:
		{
			Encoder__UpdateOnWorker(Encoder, Item->Time, Item->TimePeriod);
			break;
		}
		case ENCODER_WORK_AUDIO_SYSTEM:
		{
			Encoder__SetStage(Encoder, ENCODER_STAGE_AUDIO_INPUT);
			Encoder__WriteAudioSamples(Encoder, Item->AudioData, Item->FrameCount, Item->Time, Item->TimePeriod);
			free(Item->AudioData);
			break;
		}
		case ENCODER_WORK_AUDIO_MIC:
		{
			Encoder__SetStage(Encoder, ENCODER_STAGE_MIC_INPUT);
			Encoder__WriteMicSamples(Encoder, Item->AudioData, Item->FrameCount, Item->Time, Item->TimePeriod);
			free(Item->AudioData);
			break;
		}
		default:
		{
			break;
		}
	}
}

static DWORD WINAPI Encoder__WorkerProc(LPVOID Arg)
{
	Encoder* Encoder = Arg;

	// The sink writer and MFTs are called only from this thread, so give it an
	// MTA like the MF work queues rather than leaving it with no apartment.
	HRESULT ComResult = CoInitializeEx(NULL, COINIT_MULTITHREADED);
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	{
		WCHAR Text[96];
		StrFormat(Text, L"encoder.worker_started tid=%lu", (unsigned long)GetCurrentThreadId());
		AppendStopTrace(Text);
	}
#endif

	BOOL Finalized = FALSE;
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	unsigned long DroppedAtStop = 0;
#endif
	for (;;)
	{
		WaitForSingleObject(Encoder->WorkerEvent, INFINITE);

		for (;;)
		{
			EncoderWorkItem Item;
			BOOL DidWork = FALSE;

			// Drain all queued video first. The old loop took one video and then
			// one audio item; an audio retry can block for 50 ms, during which
			// video samples stay checked out and capture drops frames. Under
			// sustained audio backpressure that starves the picture, so give
			// video strict priority and accept more audio drops instead.
			while (Encoder__DequeueVideo(Encoder, &Item))
			{
				Encoder__ProcessItem(Encoder, &Item);
				atomic_store_explicit(&Encoder->WorkerProgressTick, Encoder__Now(), memory_order_relaxed);
				DidWork = TRUE;
			}

			if (Encoder__DequeueAudio(Encoder, &Item))
			{
				if (InterlockedCompareExchange(&Encoder->DrainRequested, 0, 0))
				{
#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
					DroppedAtStop++;
#endif
					free(Item.AudioData);
				}
				else
				{
					Encoder__ProcessItem(Encoder, &Item);
				}
				atomic_store_explicit(&Encoder->WorkerProgressTick, Encoder__Now(), memory_order_relaxed);
				DidWork = TRUE;
			}

			if (!DidWork)
			{
				break;
			}
		}

		if (InterlockedCompareExchange(&Encoder->DrainRequested, 0, 0) && Encoder__QueueDepth(Encoder) == 0)
		{
			break;
		}
	}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
	if (DroppedAtStop != 0)
	{
		WCHAR Text[96];
		StrFormat(Text, L"stop.audio_dropped_to_finalize=%lu", DroppedAtStop);
		AppendStopTrace(Text);
	}
#endif

	Finalized = Encoder__Finalize(Encoder);
	InterlockedExchange(&Encoder->FinalizeOk, Finalized ? 1 : 0);
	InterlockedExchange(&Encoder->WorkerExited, 1);
	if (SUCCEEDED(ComResult))
	{
		CoUninitialize();
	}
	return 0;
}

static void Encoder_Abandon(Encoder* Encoder)
{
	// A producer or the worker is still using the encoder. Stop accepting work
	// and never touch any of its resources again; the process exits with the
	// thread abandoned and the unfinished .tmp on disk.
	InterlockedExchange(&Encoder->QueueAccepting, 0);
	Encoder->Abandoned = TRUE;
	Encoder->StopTimedOut = TRUE;
}

BOOL Encoder_IsStalled(Encoder* Encoder)
{
	if (Encoder->WorkerThread == NULL || InterlockedCompareExchange(&Encoder->WorkerExited, 0, 0))
	{
		return FALSE;
	}
	if (Encoder->Abandoned || Encoder->TimePeriod == 0)
	{
		return FALSE;
	}
	if (Encoder__QueueDepth(Encoder) == 0)
	{
		return FALSE;
	}

	UINT64 Progress = atomic_load_explicit(&Encoder->WorkerProgressTick, memory_order_relaxed);
	UINT64 Now = Encoder__Now();
	return Now > Progress && (Now - Progress) * 1000 / Encoder->TimePeriod >= ENCODER_STALL_TIMEOUT_MS;
}

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
void Encoder_GetDiagnostics(Encoder* Encoder, EncoderDiagnostics* Out)
{
	if (Out == NULL)
	{
		return;
	}
	Out->VideoSampleWaitFailures = atomic_load_explicit(&Encoder->DiagVideoSampleWaitFailures, memory_order_relaxed);
	Out->VideoDuplicateFrames = atomic_load_explicit(&Encoder->DiagVideoDuplicateFrames, memory_order_relaxed);
	Out->VideoStreamTicks = atomic_load_explicit(&Encoder->DiagVideoStreamTicks, memory_order_relaxed);
	Out->AudioBackpressure = atomic_load_explicit(&Encoder->DiagAudioBackpressure, memory_order_relaxed);
	Out->MicBackpressure = atomic_load_explicit(&Encoder->DiagMicBackpressure, memory_order_relaxed);
	Out->AudioDropped = atomic_load_explicit(&Encoder->DiagAudioDropped, memory_order_relaxed);
	Out->MicDropped = atomic_load_explicit(&Encoder->DiagMicDropped, memory_order_relaxed);
}
#endif


