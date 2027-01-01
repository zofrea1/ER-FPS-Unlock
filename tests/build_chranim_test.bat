@echo off
rem SPDX-License-Identifier: GPL-3.0-or-later
rem Builds and runs the offline test of the limits of the animations (tests\chranim_test.cpp).
rem Exit code 0 when all pass. Nothing of a game is touched.
setlocal
cd /d "%~dp0.."
set VCVARS="C:\Program Files\Microsoft Visual Studio\2022\Enterprise\VC\Auxiliary\Build\vcvarsall.bat"
if not exist build\chranim_test mkdir build\chranim_test
cmd /c "call %VCVARS% x64 >nul && cl /nologo /std:c++17 /O2 /MT /EHsc /W4 /WX /I src\er tests\chranim_test.cpp src\er\chranim_rule.cpp /Fobuild\chranim_test\ /Febuild\chranim_test\chranim_test.exe /link /INCREMENTAL:NO"
if errorlevel 1 exit /b 1
build\chranim_test\chranim_test.exe
