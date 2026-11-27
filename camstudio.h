#pragma once

#define UNICODE
#define COBJMACROS
#define WIN32_LEAN_AND_MEAN
#define _CRT_SECURE_NO_DEPRECATE

#include <initguid.h>
#include <windows.h>

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <intrin.h>
#include <stdatomic.h>
#include <math.h>

// Simple debug logging
#define LOG(fmt, ...) do { \
    WCHAR _buf[1024]; \
    StrFormat(_buf, fmt L"\n", __VA_ARGS__); \
    OutputDebugStringW(_buf); \
} while(0)

// MSVC doesn't have fmaxf/fminf in older versions
#ifndef fmaxf
static inline float fmaxf(float a, float b) { return (a > b) ? a : b; }
#endif
#ifndef fminf
static inline float fminf(float a, float b) { return (a < b) ? a : b; }
#endif

#define CAMSTUDIO_TITLE L"CamStudio"
#define CAMSTUDIO_URL   L"https://camstudio.org/"
#define CAMSTUDIO_VERSION "3.2.4"
#define CAMSTUDIO_VERSION_W L"3.2.4"
#define CAMSTUDIO_UPDATE_METADATA_URL L"https://camstudio.org/latest.txt"

#ifndef CAMSTUDIO_ENABLE_DUAL_TRACK
#define CAMSTUDIO_ENABLE_DUAL_TRACK 0
#endif

#ifndef CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
#define CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS 1
#endif

#if CAMSTUDIO_ENABLE_CAPTURE_DIAGNOSTICS
static void AppendStopTrace(LPCWSTR Stage);
#endif

// One place for user-facing warnings and errors. A CLI one-shot has no user to
// click OK, so there the text goes to the console (when one is attached) and to
// the run trace instead of opening a modal dialog.
UINT CamStudio_ShowMessage(LPCWSTR Text, LPCWSTR Caption, UINT Type);

#if defined(CAMSTUDIO_GIT_INFO)
#	define CAMSTUDIO_CONFIG_TITLE "CamStudio " CAMSTUDIO_VERSION ", " __DATE__ " [" CAMSTUDIO_GIT_INFO "]"
#else
#	define CAMSTUDIO_CONFIG_TITLE "CamStudio " CAMSTUDIO_VERSION ", " __DATE__
#endif

#ifdef _DEBUG
#define Assert(Cond) do { if (!(Cond)) __debugbreak(); } while (0)
#else
#define Assert(Cond) (void)(Cond)
#endif
#define HR(hr) do { HRESULT _hr = (hr); Assert(SUCCEEDED(_hr)); } while (0)

// calculates ceil(X * Num / Den)
#define MUL_DIV_ROUND_UP(X, Num, Den) (((X) * (Num) - 1) / (Den) + 1)

// caclulates ceil(X / Y)
#define DIV_ROUND_UP(X, Y) ( ((X) + (Y) - 1) / (Y) )

// MF works with 100nsec units
#define MF_UNITS_PER_SECOND 10000000ULL

#include <stdio.h>
#define StrFormat(Buffer, ...) _snwprintf(Buffer, _countof(Buffer), __VA_ARGS__)

