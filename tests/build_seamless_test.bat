@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of the start with Seamless Co-op (src\er\launcher.cpp, standalone\beside.cpp,
rem tests\seamless_test.cpp) in build\seamless_test\. Exit code 0 when all pass. The eldenring.exe and the ersc.dll in it are the
rem test's own. Not while Elden Ring runs on this PC: the launchers refuse a second copy.
setlocal
cd /d "%~dp0.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
set OUT=build\seamless_test
for %%d in (%OUT%\obj %OUT%\Game\SeamlessCoop %OUT%\Game\FPSUnlock) do if not exist %%d mkdir %%d
set CL_=cl /nologo /std:c++17 /O1 /MT /EHsc /W4 /D_CRT_SECURE_NO_WARNINGS /Istandalone /Isrc\er /Isrc\common /Fo%OUT%\obj\
set LAUNCHER=%CL_% src\er\launcher.cpp src\er\core\eac.cpp
set END_=/link /INCREMENTAL:NO
set LIBS=/SUBSYSTEM:WINDOWS kernel32.lib user32.lib advapi32.lib shell32.lib
cmd /c "call %VCVARS% x64 >nul && %CL_% tests\seamless_test.cpp /LD /DERSC /Fe%OUT%\Game\SeamlessCoop\ersc.dll %END_% && %CL_% tests\seamless_test.cpp /LD /DOURS /Fe%OUT%\Game\FPSUnlock\er_fps_unlock.dll %END_% && %CL_% tests\seamless_test.cpp /DGAME /Fe%OUT%\Game\eldenring.exe %END_% /SUBSYSTEM:WINDOWS && %LAUNCHER% /Fe%OUT%\Game\ER-FPS-Unlock.exe %END_% %LIBS% && %LAUNCHER% /DLAUNCHER_SEAMLESS /Fe%OUT%\Game\ER-FPS-Unlock-Seamless.exe %END_% %LIBS% && %CL_% tests\seamless_test.cpp standalone\beside.cpp /Fe%OUT%\seamless_test.exe %END_%"
if errorlevel 1 exit /b 1
%OUT%\seamless_test.exe
