@echo off
rem Project Pixel: a website on this computer (docs\website.html): the games
rem with their pages, people's pages, communities and moderation, in your
rem web browser. Keep this window open while you use it; close it to stop.
setlocal
cd /d "%~dp0"
set "address=http://127.0.0.1:8730"
if "%~1"==":open" goto open
title Project Pixel website
if not exist "%~dp0px-platform.exe" (
    echo px-platform.exe is missing next to this file. Download Project Pixel again.
    pause
    exit /b 1
)
set "data=%LOCALAPPDATA%\Project Pixel\website"
echo.
echo  Project Pixel website
echo  =====================
echo.
echo  Everything on it (accounts, games, communities) is kept in
echo    %data%
echo.
echo  Should phones and other computers on your Wi-Fi be able to open it too?
set "share="
set /p "share=Type y and press Enter for yes, or just press Enter for only this computer: "
set "network=--bind 127.0.0.1"
set "ip="
if /i not "%share%"=="y" goto start
for /f "tokens=2 delims=:" %%a in ('ipconfig ^| findstr /c:"IPv4"') do if not defined ip set "ip=%%a"
if not defined ip (
    echo  No network address found: the website is for this computer only.
    goto start
)
set "ip=%ip: =%"
rem Each device reaches the game servers at the address it opened the website at.
set "network=--bind 0.0.0.0 --public-url http://%ip%:8730"
echo.
echo  On other devices, open  http://%ip%:8730  in the web browser,
echo  or type it under Play online in the Pixel Player app on a phone.
echo  If Windows asks whether px-platform may use the network, allow it.

:start
echo.
echo  Starting the website: it opens in your web browser in a moment.
echo  The first account you make on it is its administrator.
echo  Keep this window open while you use the website. Close it to stop the website.
echo.
start "" /b cmd /c call "%~f0" :open
"%~dp0px-platform.exe" --data "%data%" --first-account-admin --examples "%~dp0examples" %network%
echo.
echo  The website stopped. If it says the address is in use, the website is
echo  probably running already in another window: use that one.
pause
exit /b 0

:open
rem Waits until the website answers (up to a minute), then opens it.
for /l %%i in (1,1,60) do (
    "%~dp0px-platform.exe" --check-health %address% >nul 2>&1 && goto opened
    ping -n 2 127.0.0.1 >nul
)
exit /b 1
:opened
start "" "%address%/play"
exit /b 0
