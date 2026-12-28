@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of after how long a loose body is laid to rest (tests\sleep_test.cpp).
rem Exit code 0 when all pass. Nothing of a game is touched.
setlocal
cd /d "%~dp0.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
if not exist build\sleep_test mkdir build\sleep_test
cmd /c "call %VCVARS% x64 >nul && cl /nologo /std:c++17 /O2 /MT /EHsc /W4 /WX tests\sleep_test.cpp /Fobuild\sleep_test\ /Febuild\sleep_test\sleep_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
build\sleep_test\sleep_test.exe
