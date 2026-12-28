@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of the mends in frames that are not all alike (tests\uneven_frames_test.cpp).
rem Exit code 0 when all pass. Nothing of a game is touched.
setlocal
cd /d "%~dp0.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
if not exist build\uneven_frames_test mkdir build\uneven_frames_test
cmd /c "call %VCVARS% x64 >nul && cl /nologo /std:c++17 /O2 /MT /EHsc /W4 /WX tests\uneven_frames_test.cpp /Fobuild\uneven_frames_test\ /Febuild\uneven_frames_test\uneven_frames_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
build\uneven_frames_test\uneven_frames_test.exe
