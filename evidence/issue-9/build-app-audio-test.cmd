@echo off
setlocal enabledelayedexpansion

rem Build the test-only issue #9 harness that includes CamStudio's real
rem camstudio_audio_capture.h. Not part of the CamStudio build.

if "%PROCESSOR_ARCHITECTURE%" equ "AMD64" (
  set HOST_ARCH=x64
) else if "%PROCESSOR_ARCHITECTURE%" equ "ARM64" (
  set HOST_ARCH=arm64
) else (
  set HOST_ARCH=x86
)

where /Q cl.exe || (
  set __VSCMD_ARG_NO_LOGO=1
  for /f "tokens=*" %%i in ('"C:\Program Files (x86)\Microsoft Visual Studio\Installer\vswhere.exe" -latest -requires Microsoft.VisualStudio.Workload.NativeDesktop -property installationPath') do set VS=%%i
  if "!VS!" equ "" (
    echo ERROR: Visual Studio installation not found
    exit /b 1
  )
  call "!VS!\Common7\Tools\VsDevCmd.bat" -arch=%HOST_ARCH% -host_arch=%HOST_ARCH% -startdir=none -no_logo || exit /b 1
)

cl.exe /nologo /W3 /WX /std:c11 /experimental:c11atomics /D_CRT_SECURE_NO_WARNINGS app-audio-path-test.c /Fe:app-audio-path-test.exe /link ole32.lib mmdevapi.lib uuid.lib avrt.lib ntdll.lib kernel32.lib user32.lib gdi32.lib mfplat.lib synchronization.lib mincore.lib || exit /b 1
del *.obj >nul 2>nul
echo Built %CD%\app-audio-path-test.exe
