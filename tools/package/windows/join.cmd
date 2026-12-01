@echo off
rem Project Pixel: join a friend's game on the same network (docs\start-here.html).
setlocal
cd /d "%~dp0"
echo.
echo  Play together - join a friend
echo  =============================
echo.
echo  Your friend started "Play together - host" and sees an address like 192.168.1.23.
echo.
set "address="
set /p "address=Type that address and press Enter: "
if not defined address (
    echo No address typed.
    pause
    exit /b 1
)
echo  Which game is your friend playing?
echo    1  The platformer example
echo    2  The top-down example
echo    3  A game of theirs (you need a copy of its folder too)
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
start "" "%~dp0px-player.exe" "%game%" --connect %address%
endlocal
