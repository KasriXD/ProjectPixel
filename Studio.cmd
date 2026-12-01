@echo off
rem Starts px-studio from the build that Build.cmd makes (builds it first if needed).
rem Anything after the name is passed on, e.g.  Studio.cmd "C:\path\to\My Game"
setlocal EnableExtensions
cd /d "%~dp0"
for %%c in (RelWithDebInfo Release Debug) do (
    if exist "build\windows\apps\studio\%%c\px-studio.exe" (
        start "" "build\windows\apps\studio\%%c\px-studio.exe" %*
        exit /b 0
    )
)
echo  px-studio is not built yet: building it first.
call "%~dp0Build.cmd" /nopause
if errorlevel 1 (
    pause
    exit /b 1
)
start "" "build\windows\apps\studio\RelWithDebInfo\px-studio.exe" %*
