//
// app-audio-path-test.c
//
// Test-only harness for issue #9 Option A. It includes CamStudio's real
// camstudio_audio_capture.h and exercises AudioCapture_Start directly:
//
//   media      render a Media-category tone, target this process with window
//              process loopback; expect a non-silent capture (regression).
//   comm       render a Communications-category tone; expect process loopback
//              to be digital silence (the Windows limitation).
//   endpoint   capture the default endpoint loopback instead of process
//              loopback; expect the Media tone.
//   badhwnd    call AudioCapture_Start with an invalid HWND; expect false and
//              no crash (the old code could leak/free an uninitialized pointer).
//
// This is NOT linked into CamStudio. It exists to prove the changed start path
// before a recording is made.
//
// Build: evidence\issue-9\build-app-audio-test.cmd
//

#define UNICODE
#define _UNICODE
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_DEPRECATE

#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <math.h>

#include "../../camstudio.h"
#include "../../camstudio_audio_capture.h"

DEFINE_GUID(IID_IAudioClient2, 0x726778cd, 0xf60a, 0x4eda, 0x82, 0xde, 0xe4, 0x76, 0x10, 0xcd, 0x78, 0xaa);
DEFINE_GUID(KSDATAFORMAT_SUBTYPE_IEEE_FLOAT, 0x00000003, 0x0000, 0x0010, 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71);

typedef struct
{
    IAudioClient* Client;
    IAudioClient2* Client2;
    IAudioRenderClient* Render;
    WAVEFORMATEX* Format;
    UINT32 BufferFrames;
    double Phase;
} ToneRenderer;

static AUDIO_STREAM_CATEGORY ParseCategory(const char* Name)
{
    if (_stricmp(Name, "comm") == 0) return AudioCategory_Communications;
    if (_stricmp(Name, "gamechat") == 0) return AudioCategory_GameChat;
    return AudioCategory_Media;
}

static BOOL Tone_Start(ToneRenderer* Tone, AUDIO_STREAM_CATEGORY Category)
{
    IMMDeviceEnumerator* Enumerator = NULL;
    IMMDevice* Device = NULL;
    HRESULT Hr = CoCreateInstance(&CLSID_MMDeviceEnumerator, NULL, CLSCTX_ALL, &IID_IMMDeviceEnumerator, (void**)&Enumerator);
    if (FAILED(Hr)) return FALSE;

    Hr = IMMDeviceEnumerator_GetDefaultAudioEndpoint(Enumerator, eRender, eConsole, &Device);
    if (FAILED(Hr)) goto fail;

    Hr = IMMDevice_Activate(Device, &IID_IAudioClient, CLSCTX_ALL, NULL, (void**)&Tone->Client);
    if (FAILED(Hr)) goto fail;

    Hr = IAudioClient_QueryInterface(Tone->Client, &IID_IAudioClient2, (void**)&Tone->Client2);
    if (SUCCEEDED(Hr))
    {
        AudioClientProperties Properties =
        {
            .cbSize = sizeof(Properties),
            .bIsOffload = FALSE,
            .eCategory = Category,
            .Options = AUDCLNT_STREAMOPTIONS_NONE,
        };
        IAudioClient2_SetClientProperties(Tone->Client2, &Properties);
    }

    Hr = IAudioClient_GetMixFormat(Tone->Client, &Tone->Format);
    if (FAILED(Hr)) goto fail;

    Hr = IAudioClient_Initialize(Tone->Client, AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, Tone->Format, NULL);
    if (FAILED(Hr)) goto fail;

    Hr = IAudioClient_GetBufferSize(Tone->Client, &Tone->BufferFrames);
    if (FAILED(Hr)) goto fail;

    Hr = IAudioClient_GetService(Tone->Client, &IID_IAudioRenderClient, (void**)&Tone->Render);
    if (FAILED(Hr)) goto fail;

    Hr = IAudioClient_Start(Tone->Client);
    if (FAILED(Hr)) goto fail;

    IMMDevice_Release(Device);
    IMMDeviceEnumerator_Release(Enumerator);
    return TRUE;

fail:
    if (Device) IMMDevice_Release(Device);
    if (Enumerator) IMMDeviceEnumerator_Release(Enumerator);
    return FALSE;
}

static void Tone_Fill(ToneRenderer* Tone)
{
    UINT32 Padding = 0;
    if (FAILED(IAudioClient_GetCurrentPadding(Tone->Client, &Padding))) return;
    UINT32 Frames = Tone->BufferFrames - Padding;
    if (Frames == 0) return;

    BYTE* Buffer = NULL;
    if (FAILED(IAudioRenderClient_GetBuffer(Tone->Render, Frames, &Buffer))) return;

    UINT32 Channels = Tone->Format->nChannels;
    UINT32 BytesPerSample = Tone->Format->wBitsPerSample / 8;
    for (UINT32 Frame = 0; Frame < Frames; Frame++)
    {
        float Value = (float)(0.25 * sin(Tone->Phase));
        Tone->Phase += 2.0 * 3.141592653589793 * 440.0 / Tone->Format->nSamplesPerSec;
        BYTE* Sample = Buffer + (SIZE_T)Frame * Tone->Format->nBlockAlign;
        for (UINT32 Channel = 0; Channel < Channels; Channel++)
        {
            if (Tone->Format->wBitsPerSample == 32)
            {
                CopyMemory(Sample, &Value, sizeof(Value));
            }
            else if (Tone->Format->wBitsPerSample == 16)
            {
                short ShortValue = (short)(Value * 32767.0f);
                CopyMemory(Sample, &ShortValue, sizeof(ShortValue));
            }
            Sample += BytesPerSample;
        }
    }
    IAudioRenderClient_ReleaseBuffer(Tone->Render, Frames, 0);
}

static void Tone_Stop(ToneRenderer* Tone)
{
    if (Tone->Client) IAudioClient_Stop(Tone->Client);
    if (Tone->Render) IAudioRenderClient_Release(Tone->Render);
    if (Tone->Format) CoTaskMemFree(Tone->Format);
    if (Tone->Client2) IAudioClient2_Release(Tone->Client2);
    if (Tone->Client) IAudioClient_Release(Tone->Client);
    ZeroMemory(Tone, sizeof(*Tone));
}

static void Capture_Poll(AudioCapture* Capture, double* Peak, unsigned long long* Buffers, unsigned long long* Frames)
{
    AudioCaptureData Data;
    while (AudioCapture_GetData(Capture, &Data, 0))
    {
        (*Buffers)++;
        (*Frames) += Data.Count;
        const BYTE* Sample = Data.Samples;
        UINT32 Channels = Capture->Format->nChannels;
        UINT32 BytesPerSample = Capture->Format->wBitsPerSample / 8;
        for (UINT32 Frame = 0; Frame < Data.Count; Frame++)
        {
            for (UINT32 Channel = 0; Channel < Channels; Channel++)
            {
                double Value = 0.0;
                if (Capture->Format->wBitsPerSample == 32)
                {
                    float FloatValue;
                    CopyMemory(&FloatValue, Sample, sizeof(FloatValue));
                    Value = FloatValue;
                }
                else if (Capture->Format->wBitsPerSample == 16)
                {
                    short ShortValue;
                    CopyMemory(&ShortValue, Sample, sizeof(ShortValue));
                    Value = (double)ShortValue / 32768.0;
                }
                double Abs = fabs(Value);
                if (Abs > *Peak) *Peak = Abs;
                Sample += BytesPerSample;
            }
        }
        AudioCapture_ReleaseData(Capture, &Data);
    }
}

int main(int Argc, char** Argv)
{
    const char* Mode = Argc > 1 ? Argv[1] : "media";
    BOOL Endpoint = _stricmp(Mode, "endpoint") == 0 || _stricmp(Mode, "endpointpref") == 0;
    BOOL EndpointPreferred = _stricmp(Mode, "endpointpref") == 0;
    BOOL BadWindow = _stricmp(Mode, "badhwnd") == 0;
    BOOL Hold = _stricmp(Mode, "hold") == 0;

    HRESULT Hr = CoInitializeEx(NULL, COINIT_MULTITHREADED);
    if (FAILED(Hr))
    {
        printf("coinitialize hr=0x%08lx\n", (unsigned long)Hr);
        return 1;
    }

    if (BadWindow)
    {
        AudioCapture Capture = { 0 };
        BOOL Started = AudioCapture_Start(&Capture, (HWND)(ULONG_PTR)0x1);
        printf("badhwnd.started=%u\n", Started ? 1u : 0u);
        CoUninitialize();
        return Started ? 1 : 0;
    }

    HWND Window = CreateWindowExW(0, L"STATIC", L"issue9 audio test", WS_OVERLAPPEDWINDOW,
        0, 0, 120, 80, NULL, NULL, NULL, NULL);
    if (Window == NULL)
    {
        printf("createwindow failed=%lu\n", (unsigned long)GetLastError());
        CoUninitialize();
        return 1;
    }

    ToneRenderer Tone = { 0 };
    AUDIO_STREAM_CATEGORY Category = ParseCategory((Hold && Argc > 2) ? Argv[2] : Mode);
    if (!Tone_Start(&Tone, Category))
    {
        printf("tone start failed\n");
        DestroyWindow(Window);
        CoUninitialize();
        return 1;
    }

    if (Hold)
    {
        ShowWindow(Window, SW_SHOW);
        SetWindowTextW(Window, L"comm-tone-window");
        DWORD Seconds = Argc > 3 ? (DWORD)atoi(Argv[3]) : 30;
        DWORD HoldStart = GetTickCount();
        while (GetTickCount() - HoldStart < Seconds * 1000)
        {
            Tone_Fill(&Tone);
            Sleep(5);
        }
        Tone_Stop(&Tone);
        DestroyWindow(Window);
        CoUninitialize();
        return 0;
    }

    AudioCapture Capture = { 0 };
    WAVEFORMATEXTENSIBLE Preferred = { 0 };
    BOOL Started = FALSE;
    if (EndpointPreferred)
    {
        Preferred.Format.wFormatTag = WAVE_FORMAT_EXTENSIBLE;
        Preferred.Format.nChannels = 2;
        Preferred.Format.wBitsPerSample = 32;
        Preferred.Format.nSamplesPerSec = 48000;
        Preferred.Format.nBlockAlign = (Preferred.Format.nChannels * Preferred.Format.wBitsPerSample) / 8;
        Preferred.Format.nAvgBytesPerSec = Preferred.Format.nSamplesPerSec * Preferred.Format.nBlockAlign;
        Preferred.Format.cbSize = sizeof(Preferred) - sizeof(Preferred.Format);
        Preferred.Samples.wValidBitsPerSample = Preferred.Format.wBitsPerSample;
        Preferred.dwChannelMask = SPEAKER_FRONT_LEFT | SPEAKER_FRONT_RIGHT;
        Preferred.SubFormat = KSDATAFORMAT_SUBTYPE_IEEE_FLOAT;
        Started = AudioCapture_StartEndpoint(&Capture, &Preferred.Format);
    }
    else
    {
        Started = AudioCapture_Start(&Capture, Endpoint ? NULL : Window);
    }
    printf("mode=%s started=%u\n", Mode, Started ? 1u : 0u);
    if (!Started)
    {
        Tone_Stop(&Tone);
        DestroyWindow(Window);
        CoUninitialize();
        return 1;
    }

    double Peak = 0.0;
    unsigned long long Buffers = 0;
    unsigned long long Frames = 0;
    DWORD Start = GetTickCount();
    while (GetTickCount() - Start < 2500)
    {
        Tone_Fill(&Tone);
        Capture_Poll(&Capture, &Peak, &Buffers, &Frames);
        Sleep(5);
    }

    AudioCapture_Stop(&Capture);
    Tone_Stop(&Tone);
    DestroyWindow(Window);

    printf("buffers=%llu frames=%llu peak=%.8f\n", Buffers, Frames, Peak);

    int Result = 1;
    if (Endpoint)
    {
        Result = Peak > 0.000001 ? 0 : 2;
    }
    else if (_stricmp(Mode, "comm") == 0 || _stricmp(Mode, "gamechat") == 0)
    {
        // The Windows limitation is expected to remain; this proves the
        // process path still behaves as diagnosed and does not crash.
        Result = Peak < 0.000001 ? 0 : 2;
    }
    else
    {
        Result = Peak > 0.000001 ? 0 : 2;
    }

    printf("result=%s\n", Result == 0 ? "pass" : "fail");
    CoUninitialize();
    return Result;
}
