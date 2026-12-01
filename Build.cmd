@echo off
rem Builds Project Pixel's programs from this folder with Visual Studio's
rem compiler (docs\start-here.md, "Build it yourself").
rem   Build.cmd            build, then wait for a key
rem   Build.cmd /nopause   the same, without waiting (for scripts)
setlocal EnableExtensions
cd /d "%~dp0"
set "WAIT=1"
if /i "%~1"=="/nopause" set "WAIT="

rem CMake: on the PATH, or where its installer puts it.
where cmake >nul 2>nul
if errorlevel 1 if exist "%ProgramFiles%\CMake\bin\cmake.exe" set "PATH=%ProgramFiles%\CMake\bin;%PATH%"
where cmake >nul 2>nul
if errorlevel 1 goto nocmake

rem The C++ compiler: Visual Studio or its Build Tools, with C++.
set "VSWHERE=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe"
if not exist "%VSWHERE%" goto novs
set "VSPATH="
for /f "usebackq delims=" %%i in (`"%VSWHERE%" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do set "VSPATH=%%i"
if not defined VSPATH goto novs

echo.
echo  Building Project Pixel. The first time takes 10 to 20 minutes
echo  (it also downloads and builds SDL); later builds take a minute or two.
echo.
cmake --preset windows
if errorlevel 1 goto failed
cmake --build --preset windows-release --parallel --target px_studio px_player px_server px_headless px_platform
if errorlevel 1 goto failed
echo.
echo  Done. Double-click Studio.cmd to make games, or Play.cmd to play.
echo  (The programs are in build\windows\apps\...\RelWithDebInfo.)
echo.
if defined WAIT pause
exit /b 0

:nocmake
echo.
echo  CMake was not found. Install it from https://cmake.org/download/
echo  (the Windows x64 Installer) and choose "Add CMake to the system PATH".
echo  Then double-click Build.cmd again.
goto failed

:novs
echo.
echo  The C++ compiler was not found. Install Build Tools for Visual Studio from
echo  https://visualstudio.microsoft.com/visual-cpp-build-tools/ and tick
echo  "Desktop development with C++". Then double-click Build.cmd again.

:failed
echo.
echo  The build did not finish. The messages above say why.
echo.
if defined WAIT pause
exit /b 1
