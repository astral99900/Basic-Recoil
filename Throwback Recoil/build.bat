@echo off
setlocal
cd /d "%~dp0"

set "VSW=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSW%" goto :novs

set "VS="
for /f "usebackq tokens=*" %%i in (`"%VSW%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VS=%%i"
if not defined VS goto :novs

call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul
if errorlevel 1 ( echo vcvars64.bat failed & pause & exit /b 1 )

if not exist build mkdir build
cl /nologo /std:c++20 /EHsc /O2 /W4 /utf-8 /MT /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN src\main.cpp /Fobuild\ /Fe:RecoilPull.exe /link /SUBSYSTEM:WINDOWS
if errorlevel 1 ( echo Build FAILED & pause & exit /b 1 )

echo.
echo Done: %~dp0RecoilPull.exe
pause
exit /b 0

:novs
echo Visual Studio C++ tools were not found.
echo Install "Build Tools for Visual Studio" (free) from https://visualstudio.microsoft.com/downloads/
echo and select the "Desktop development with C++" workload, then run this again.
pause
exit /b 1
