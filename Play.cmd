@echo off
rem Starts px-player from the build that Build.cmd makes (builds it first if needed).
rem Anything after the name is passed on, e.g.  Play.cmd examples\topdown
setlocal EnableExtensions
cd /d "%~dp0"
for %%c in (RelWithDebInfo Release Debug) do (
    if exist "build\windows\apps\player\%%c\px-player.exe" (
        start "" "build\windows\apps\player\%%c\px-player.exe" %*
        exit /b 0
    )
)
echo  px-player is not built yet: building it first.
call "%~dp0Build.cmd" /nopause
if errorlevel 1 (
    pause
    exit /b 1
)
start "" "build\windows\apps\player\RelWithDebInfo\px-player.exe" %*
