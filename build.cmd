@echo off
rem SPDX-FileCopyrightText: 2026 IamFelix1111
rem SPDX-License-Identifier: LGPL-3.0-or-later
rem ---------------------------------------------------------------------------
rem FastTaskManager - build script
rem Usage: build.cmd [clean]
rem Locates the MSVC toolchain through vswhere and compiles src\ into build\
rem ---------------------------------------------------------------------------
setlocal EnableExtensions

pushd "%~dp0"
if /i "%~1"=="clean" (
    if exist build rmdir /s /q build
    echo [build] cleaned.
    popd & exit /b 0
)

rem ---- locate a Visual Studio installation that has the C++ toolset --------
set "VSPATH="
set "TMPF=%TEMP%\ftm_vswhere_%RANDOM%.txt"
"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -prerelease -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath > "%TMPF%" 2>nul
set /p VSPATH=<"%TMPF%"
del "%TMPF%" 2>nul
if not defined VSPATH (
    echo [build] ERROR: no Visual Studio installation with the "Desktop development with C++" workload was found.
    popd & exit /b 1
)

rem ---- enter the developer environment (cl, rc, Windows SDK) ---------------
call "%VSPATH%\Common7\Tools\VsDevCmd.bat" -no_logo -arch=x64 -host_arch=x64
cd /d "%~dp0"

if not exist build mkdir build

rem ---- resources ------------------------------------------------------------
rc /nologo /fo build\app.res src\app.rc
if errorlevel 1 ( echo [build] resource compilation failed. & popd & exit /b 1 )

rem ---- compile + link -------------------------------------------------------
rem   /MT  static CRT -> single self-contained .exe, no runtime DLL to load
rem   /O2 /Gy /Gw + /OPT:REF /OPT:ICF -> small image, fast cold start
cl /nologo /std:c++17 /O2 /MT /W4 /EHsc /Gy /Gw /utf-8 /Zc:__cplusplus /permissive- ^
   /DUNICODE /D_UNICODE /D_CRT_SECURE_NO_WARNINGS /DNDEBUG ^
   /Fo:build\ src\*.cpp ^
   /link /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /INCREMENTAL:NO /OUT:build\FastTaskManager.exe build\app.res ^
   user32.lib gdi32.lib comctl32.lib uxtheme.lib shell32.lib shlwapi.lib ole32.lib advapi32.lib ^
   iphlpapi.lib ws2_32.lib version.lib ntdll.lib dwmapi.lib comdlg32.lib windowscodecs.lib
if errorlevel 1 ( echo [build] compilation failed. & popd & exit /b 1 )

for %%A in (build\FastTaskManager.exe) do echo [build] OK: %%~fA (%%~zA bytes)
popd & exit /b 0
