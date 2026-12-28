@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of how long a roll and a fall protect (tests\dodge_test.cpp).
rem Exit code 0 when all pass. Nothing of a game is touched.
setlocal
cd /d "%~dp0.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
if not exist build\dodge_test mkdir build\dodge_test
cmd /c "call %VCVARS% x64 >nul && cl /nologo /std:c++17 /O2 /MT /EHsc /W4 /WX tests\dodge_test.cpp /Fobuild\dodge_test\ /Febuild\dodge_test\dodge_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
build\dodge_test\dodge_test.exe
