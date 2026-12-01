@echo off
rem Project Pixel: play a game and let friends join it (docs\start-here.html).
setlocal
cd /d "%~dp0"
echo.
echo  Play together - you host, friends join
echo  ======================================
echo.
echo  Which game?
echo    1  The platformer example
echo    2  The top-down example
echo    3  A game of mine (I type its folder)
echo.
set "choice="
set /p "choice=Type 1, 2 or 3 and press Enter: "
set "game="
if "%choice%"=="1" set "game=examples\platformer"
if "%choice%"=="2" set "game=examples\topdown"
if "%choice%"=="3" set /p "game=The game's folder (you can drag it into this window): "
if not defined game (
    echo That was not 1, 2 or 3.
    pause
    exit /b 1
)
set "game=%game:"=%"
echo.
echo  Your friends join with "Play together - join" and this computer's address:
for /f "tokens=2 delims=:" %%a in ('ipconfig ^| findstr /c:"IPv4"') do echo     %%a
echo  (If Windows asks whether px-player may use the network, allow it.)
echo.
start "" "%~dp0px-player.exe" "%game%" --host
endlocal
