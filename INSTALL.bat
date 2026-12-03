@echo off
rem Ares Mods installer: sirf Ares ki files GTA V folder me copy karta hai. Kuch download nahi karta.
setlocal EnableExtensions DisableDelayedExpansion
title Ares Mods - Install
set "SRC=%~dp0"
set "FILES=AresHaptics.asi AresSpawn.asi AresWar.asi AresLock.asi AresTraffic.asi AresHaptics.ini AresWar.ini AresTraffic.ini AresSpawn.txt AresTraffic.txt ARES_README.txt"
set "FAIL="

echo.
echo   ARES MODS  -  GTA V Story Mode
echo.

set "GAME=%~1"
if defined GAME goto clean
if exist "%SRC%GTA5_Enhanced.exe" set "GAME=%SRC%"
if exist "%SRC%GTA5.exe" set "GAME=%SRC%"
if defined GAME goto clean
if exist "%SRC%..\GTA5_Enhanced.exe" set "GAME=%SRC%.."
if exist "%SRC%..\GTA5.exe" set "GAME=%SRC%.."
if defined GAME goto clean
echo Jis folder me GTA5_Enhanced.exe hai, use is window me drag karo aur Enter dabao:
set /p "GAME=> "
if not defined GAME goto nogame

:clean
set "GAME=%GAME:"=%"
for %%I in ("%GAME%\.") do set "GAME=%%~fI"
for %%I in ("%SRC%.") do set "SRCFULL=%%~fI"
if exist "%GAME%\GTA5_Enhanced.exe" goto found
if exist "%GAME%\GTA5.exe" goto found

:nogame
echo.
echo [X] Wahan GTA5_Enhanced.exe ya GTA5.exe nahi mili. Kuch copy nahi kiya.
set "FAIL=1"
goto end

:found
echo Game folder: "%GAME%"
if /i "%GAME%"=="%SRCFULL%" goto check
for %%F in (%FILES%) do if not exist "%SRCFULL%\%%F" set "FAIL=1"
if defined FAIL goto missing
for %%F in (%FILES%) do call :put %%F
if defined FAIL goto copyfail

:check
for %%F in (%FILES%) do if not exist "%GAME%\%%F" set "FAIL=1"
if defined FAIL goto missing
echo [OK] Ares mods game folder me lag gaye.
if not exist "%GAME%\ScriptHookV.dll" goto noshv
echo [OK] ScriptHookV mil gaya.
echo.
echo Ab game chalao, Story Mode kholo, 30 second baad F7 dabao.
echo Sirf ek baar: game Settings me controller Vibration OFF, aur BattlEye OFF.
goto end

:noshv
echo.
echo [!] ScriptHookV.dll nahi mila - iske bina koi mod nahi chalega.
echo     Official page se download karo, aur uske "bin" folder se
echo     ScriptHookV.dll aur dinput8.dll game folder me daalo:
echo     http://www.dev-c.com/gtav/scripthookv/
if not defined ARES_TEST start "" "http://www.dev-c.com/gtav/scripthookv/"
goto end

:copyfail
echo [X] Kuch files copy nahi hui. Game band karke dobara chalao.
echo     Phir bhi na ho to INSTALL.bat par right-click karke "Run as administrator".
goto end

:missing
echo [X] Kuch files nahi mili. Zip ko poora extract karke dobara chalao.
goto end

:end
echo.
if not defined ARES_TEST pause
if defined FAIL exit /b 1
exit /b 0

rem -- ek file copy karo; pehle se ho to uska backup Ares_backup me (sirf pehli baar)
:put
if not exist "%GAME%\%~1" goto putcopy
if not exist "%GAME%\Ares_backup" mkdir "%GAME%\Ares_backup"
if not exist "%GAME%\Ares_backup\%~1" copy /y "%GAME%\%~1" "%GAME%\Ares_backup\%~1" >nul
:putcopy
copy /y "%SRCFULL%\%~1" "%GAME%\%~1" >nul 2>nul
if errorlevel 1 set "FAIL=1"
goto :eof
