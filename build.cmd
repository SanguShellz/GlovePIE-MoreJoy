@echo off
setlocal
rem GlovePIE MoreJoy - one-click build of PPT.dll and MSRKinectNui.dll. Double-click it, or run it from any prompt.
rem Needs Visual Studio 2026 (any edition) or "Build Tools for Visual Studio 2026" with the
rem "Desktop development with C++" workload. It finds MSBuild itself; no special prompt needed.

cd /d "%~dp0"

set "MSBUILD="
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"

rem 1) msbuild already on PATH (e.g. started from a Developer prompt)
for /f "delims=" %%i in ('where msbuild 2^>nul') do if not defined MSBUILD set "MSBUILD=%%i"
if defined MSBUILD goto :found

rem 2) ask vswhere for the newest install that has the C++ tools
if not exist "%VSWHERE%" goto :scan
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -prerelease -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do if exist "%%i\MSBuild\Current\Bin\MSBuild.exe" set "MSBUILD=%%i\MSBuild\Current\Bin\MSBuild.exe"
if defined MSBUILD goto :found

rem 3) look in the usual install folders (VS 2026 is under ...\Visual Studio\18\<edition>)
:scan
for /d %%v in ("%ProgramFiles%\Microsoft Visual Studio\*") do for /d %%e in ("%%v\*") do if exist "%%e\MSBuild\Current\Bin\MSBuild.exe" set "MSBUILD=%%e\MSBuild\Current\Bin\MSBuild.exe"
if defined MSBUILD goto :found

echo ERROR: could not find MSBuild.
echo Install Visual Studio 2026 Community or "Build Tools for Visual Studio 2026" and tick
echo "Desktop development with C++", then run this again.
goto :fail

:found
echo Using: %MSBUILD%
echo.
"%MSBUILD%" "GlovePIE_MoreJoy.sln" /p:Configuration=Release /p:Platform=x86 /m /nologo /v:m
if errorlevel 1 goto :fail

echo.
echo Build succeeded:
echo   %~dp0bin\Release\PPT.dll              (PPJoy emulation, always needed)
echo   %~dp0bin\Release\MSRKinectNui.dll     (Kinect SDK 1.8 support, only if you use the Kinect)
echo Copy them into your GlovePIE folder together with the files from redist\ (see README.md, "Quick start").
echo.
pause
exit /b 0

:fail
echo.
echo Build FAILED. See the messages above.
echo.
pause
exit /b 1
