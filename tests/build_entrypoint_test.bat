@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of the way to dearxan behind another mod's jump (tests\entrypoint_test.cpp).
rem Exit code 0 when all pass. Nothing of a game is touched.
setlocal
cd /d "%~dp0.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
if not exist build\entrypoint_test mkdir build\entrypoint_test
cmd /c "call %VCVARS% x64 >nul && cl /nologo /std:c++17 /O2 /MT /EHsc /W4 /WX /I src\er tests\entrypoint_test.cpp src\er\core\entrypoint.cpp /Fobuild\entrypoint_test\ /Febuild\entrypoint_test\entrypoint_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
build\entrypoint_test\entrypoint_test.exe
