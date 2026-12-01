@echo off
rem Starts the website (docs\website.md) from the build that Build.cmd makes
rem (builds it first if needed): the games, people's pages, communities and
rem moderation, at http://127.0.0.1:8730/play. Keep the window open while
rem you use it; close it to stop. Its data stays in build\website-data.
rem The first account made on it is its administrator.
setlocal EnableExtensions
cd /d "%~dp0"
set "platform="
for %%c in (RelWithDebInfo Release Debug) do (
    if not defined platform if exist "build\windows\services\platform\%%c\px-platform.exe" (
        set "platform=build\windows\services\platform\%%c\px-platform.exe"
    )
)
if not defined platform (
    echo  px-platform is not built yet: building it first.
    call "%~dp0Build.cmd" /nopause
    if errorlevel 1 (
        pause
        exit /b 1
    )
    set "platform=build\windows\services\platform\RelWithDebInfo\px-platform.exe"
)
title Project Pixel website
echo.
echo  The website: http://127.0.0.1:8730/play  (it opens in your browser in a moment)
echo  The first account you make on it is its administrator.
echo  Keep this window open while you use it. Close it to stop the website.
echo.
start "" /b cmd /c "ping -n 4 127.0.0.1 >nul & start "" http://127.0.0.1:8730/play"
"%platform%" --data "build\website-data" --first-account-admin --examples examples %*
pause
