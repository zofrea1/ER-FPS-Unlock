@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds the Elden Ring FPS Unlock, as it lies in the game's folder, in build\out\:
rem   ER-FPS-Unlock.exe                 the launcher (src\er\launcher.cpp)
rem   ER-FPS-Unlock-Seamless.exe        the same with LAUNCHER_SEAMLESS: starts the game with Seamless Co-op as well
rem   FPSUnlock\er_fps_unlock.dll       the DLL it loads into the game
rem   FPSUnlock\ER-FPS-Unlock.ini
rem   build.bat               diagnostics build: RemoteControl built in; the game's saves and settings go to a folder of their
rem                           own (standalone\testfolder.h) and achievements are swallowed (src\er\core\testawards.h)
rem   build.bat release       without them: what players get. Never started by our own tests
rem   build.bat releasetest   the release build with the two test guards alone, in build\releasetest\: stands in for a release
rem                           in our tests. Never in a zip
rem A mod that bundles the FPS Unlock compiles sources.txt itself, with its own names in the place of standalone\.
setlocal EnableDelayedExpansion
cd /d "%~dp0"
set OUT=build\out
if /i "%~1"=="releasetest" set OUT=build\releasetest
set OBJ=%OUT%-obj
for %%d in (%OBJ%\dll %OBJ%\hook %OBJ%\launcher %OBJ%\launcher_seamless %OUT%\FPSUnlock) do (
    if not exist %%d mkdir %%d
    del /q %%d\*.obj 2>nul
)
set PYEXE=%LOCALAPPDATA%\Programs\Python\Python311\python.exe
if exist "%PYEXE%" (
    "%PYEXE%" tools\er_addresses.py fresh
    if errorlevel 1 goto :failed
    "%PYEXE%" tools\lang_er.py check
    if errorlevel 1 goto :failed
)
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
set DIAG=
set KIND=diagnostics build
if /i "%~1"=="release" set DIAG=/DFPSU_DIAGNOSTICS=0
if /i "%~1"=="release" set KIND=release build
if /i "%~1"=="releasetest" set DIAG=/DFPSU_DIAGNOSTICS=0 /DPTC_TEST_NO_AWARDS=1
if /i "%~1"=="releasetest" set KIND=release build with the tests' guards

rem dearxan's library: pinned, SHA-256 checked, fetched once (tools\fetch_dearxan.ps1).
set PSModulePath=
powershell -NoProfile -ExecutionPolicy Bypass -File tools\fetch_dearxan.ps1 -OutDir build\third_party
if errorlevel 1 exit /b 1
set DEARXAN=build\third_party\dearxan-0.5.8\dearxan.lib

set RSP=%OBJ%\dll.rsp
> %RSP% (for /f "usebackq eol=# delims=" %%f in ("sources.txt") do @echo %%f)
for %%f in (standalone\*.cpp) do >> %RSP% echo %%f

set COMMIT=unknown
for /f %%h in ('git rev-parse --short HEAD 2^>nul') do set COMMIT=%%h
git diff --quiet HEAD -- 2>nul || set COMMIT=%COMMIT%+
set BRANCH=
for /f %%b in ('git branch --show-current 2^>nul') do set BRANCH=%%b
set VERSION=
for /f "tokens=3 delims= " %%v in ('findstr /c:"#define ER_FPS_UNLOCK_VERSION" standalone\version.h') do set VERSION=%%~v
if "%VERSION%"=="" (
    echo Could not read the version from standalone\version.h
    goto :failed
)
> %OBJ%\ptc_build.h echo #define PTC_COMMIT "%COMMIT%"
>> %OBJ%\ptc_build.h echo #define PTC_BRANCH "%BRANCH%"
>> %OBJ%\ptc_build.h echo #define PTC_VERSION_NUMS %VERSION:.=,%,0

set CFLAGS=/nologo /D_CRT_SECURE_NO_WARNINGS /O2 /MT /EHsc /W3 %DIAG%
set WATCH=/DPTC_WATCH_HOOKS /FIcore\hookwatch.h
if not "%DIAG%"=="" set WATCH=
set ZDEF=/DZYDIS_STATIC_BUILD /DZYCORE_STATIC_BUILD
set INC=/Istandalone /Isrc\er /Isrc\common /I%OBJ% /Ithird_party\dearxan\include
cmd /c "call %VCVARS% x64 >nul && rc /nologo /Istandalone /I%OBJ% /fo %OBJ%\dll.res standalone\dll.rc && cl %CFLAGS% %WATCH% /MP /std:c++17 /c %INC% @%RSP% /Fo%OBJ%\dll\ && cl %CFLAGS% /MP /std:c++latest /c %ZDEF% /Isrc\er /Ithird_party\safetyhook /Ithird_party\zydis src\er\core\hook.cpp third_party\safetyhook\safetyhook.cpp /Fo%OBJ%\hook\ && cl /nologo /O2 /MT /W0 /c %ZDEF% /Ithird_party\zydis third_party\zydis\Zydis.c /Fo%OBJ%\hook\ && link /nologo /DLL /OPT:REF /INCREMENTAL:NO /OUT:%OUT%\FPSUnlock\er_fps_unlock.dll /IMPLIB:%OBJ%\er_fps_unlock.lib /MAP:%OBJ%\er_fps_unlock.map %OBJ%\dll\*.obj %OBJ%\hook\*.obj %OBJ%\dll.res %DEARXAN% kernel32.lib user32.lib gdi32.lib advapi32.lib shell32.lib ole32.lib ntdll.lib dbghelp.lib userenv.lib ws2_32.lib winhttp.lib && rc /nologo /Istandalone /I%OBJ% /fo %OBJ%\launcher.res standalone\launcher.rc && cl %CFLAGS% /std:c++17 %INC% src\er\launcher.cpp src\er\core\eac.cpp /Fo%OBJ%\launcher\ /Fe%OUT%\ER-FPS-Unlock.exe /link /SUBSYSTEM:WINDOWS /INCREMENTAL:NO %OBJ%\launcher.res kernel32.lib user32.lib advapi32.lib shell32.lib && rc /nologo /DLAUNCHER_SEAMLESS /Istandalone /I%OBJ% /fo %OBJ%\launcher_seamless.res standalone\launcher.rc && cl %CFLAGS% /DLAUNCHER_SEAMLESS /std:c++17 %INC% src\er\launcher.cpp src\er\core\eac.cpp /Fo%OBJ%\launcher_seamless\ /Fe%OUT%\ER-FPS-Unlock-Seamless.exe /link /SUBSYSTEM:WINDOWS /INCREMENTAL:NO %OBJ%\launcher_seamless.res kernel32.lib user32.lib advapi32.lib shell32.lib"
if errorlevel 1 exit /b 1
powershell -NoProfile -ExecutionPolicy Bypass -File tools\make_ini.ps1 -Out %OUT%\FPSUnlock\ER-FPS-Unlock.ini "-Kind" "%~1"
if errorlevel 1 exit /b 1
echo Built %OUT%\ER-FPS-Unlock.exe, ER-FPS-Unlock-Seamless.exe, FPSUnlock\er_fps_unlock.dll and its INI (%KIND%, commit %COMMIT%)
exit /b 0

rem (An "exit /b 1" inside a block in brackets is lost when cmd /c starts this file without "call": the caller read 0.)
:failed
exit /b 1
