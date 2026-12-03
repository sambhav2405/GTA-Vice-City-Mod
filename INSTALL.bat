@echo off
rem Ares Mods installer. Ares ki files copy karta hai, aur ScriptHookV ko aapki
rem khud download ki hui official zip se game folder me daalta hai.
rem Ye script khud internet se kuch download nahi karta.
setlocal EnableExtensions DisableDelayedExpansion
title Ares Mods - Install
set "SRC=%~dp0"
set "FILES=AresHaptics.asi AresSpawn.asi AresWar.asi AresLock.asi AresTraffic.asi AresHaptics.ini AresWar.ini AresTraffic.ini AresSpawn.txt AresTraffic.txt ARES_README.txt"
set "SITE=http://www.dev-c.com/gtav/scripthookv/"
set "FAIL="
set "DL=%USERPROFILE%\Downloads"
if defined ARES_DL set "DL=%ARES_DL%"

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
set "LOADER=xinput1_4.dll"
set "ARGF=args.txt"
if not exist "%GAME%\GTA5_Enhanced.exe" set "LOADER=dinput8.dll"
if not exist "%GAME%\GTA5_Enhanced.exe" set "ARGF=commandline.txt"
if /i "%GAME%"=="%SRCFULL%" goto check
for %%F in (%FILES%) do if not exist "%SRCFULL%\%%F" set "FAIL=1"
if defined FAIL goto missing
for %%F in (%FILES%) do call :put %%F
if defined FAIL goto copyfail

:check
for %%F in (%FILES%) do if not exist "%GAME%\%%F" set "FAIL=1"
if defined FAIL goto missing
echo [OK] Ares mods game folder me lag gaye.

rem -- ScriptHookV + ASI loader: pehle se hain? warna downloaded official zip se
if exist "%GAME%\ScriptHookV.dll" if exist "%GAME%\%LOADER%" goto depsok
call :fromfolders
if exist "%GAME%\ScriptHookV.dll" if exist "%GAME%\%LOADER%" goto depsok
echo.
echo Ab sirf ScriptHookV chahiye. Official page khul rahi hai - wahan Download dabao.
echo %SITE%
if not defined ARES_TEST start "" "%SITE%"
set "TRIES=0"

:wait
echo.
echo Download poora hone par yahan Enter dabao.
echo Ya downloaded zip ko is window me drag karke Enter. Chhodna ho to Q.
set "ZIP="
set /p "ZIP=> "
if not defined ZIP goto auto
set "ZIP=%ZIP:"=%"
if /i "%ZIP%"=="Q" goto nodeps
call :unzip "%ZIP%"
goto recheck
:auto
call :fromfolders
:recheck
if exist "%GAME%\ScriptHookV.dll" if exist "%GAME%\%LOADER%" goto depsok
set /a TRIES+=1
if %TRIES% geq 5 goto nodeps
echo [!] Abhi nahi mila.
goto wait

:nodeps
echo.
if not exist "%GAME%\ScriptHookV.dll" echo [!] ScriptHookV.dll nahi mila.
if not exist "%GAME%\%LOADER%" echo [!] %LOADER% - ASI loader - nahi mila.
echo     Inke bina koi mod nahi chalega. Official zip download karke INSTALL.bat
echo     dobara chalao: %SITE%
set "FAIL=1"
goto end

:depsok
echo [OK] ScriptHookV aur ASI loader game folder me hain.
findstr /i /c:"-nobattleye" "%GAME%\%ARGF%" >nul 2>nul
if not errorlevel 1 goto done
echo.
echo Mods ke liye BattlEye band hona zaroori hai. Jab tak %ARGF% me -nobattleye
echo rahega, GTA Online nahi chalega.
set "ANS="
set /p "ANS=BattlEye band kar doon? Y likh kar Enter: "
if not defined ANS goto beskip
set "ANS=%ANS:"=%"
if /i not "%ANS%"=="Y" goto beskip
if not exist "%GAME%\%ARGF%" goto bewrite
if not exist "%GAME%\Ares_backup" mkdir "%GAME%\Ares_backup"
if not exist "%GAME%\Ares_backup\%ARGF%" copy /y "%GAME%\%ARGF%" "%GAME%\Ares_backup\%ARGF%" >nul
>>"%GAME%\%ARGF%" echo.
:bewrite
>>"%GAME%\%ARGF%" echo -nobattleye
findstr /i /c:"-nobattleye" "%GAME%\%ARGF%" >nul 2>nul
if errorlevel 1 goto beskip
echo [OK] BattlEye band: %ARGF%
goto done
:beskip
echo [!] BattlEye khud band karna: Rockstar Games Launcher ki game settings me.

:done
echo.
echo Ho gaya. Game chalao, Story Mode kholo, 30 second baad F7 dabao.
echo Game Settings me controller Vibration OFF kar dena.
goto end

:copyfail
echo [X] Kuch files copy nahi hui. Game band karke dobara chalao.
echo     Phir bhi na ho to INSTALL.bat par right-click karke "Run as administrator".
goto end

:missing
echo [X] Kuch files nahi mili. Zip ko poora extract karke dobara chalao.
set "FAIL=1"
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

rem -- Downloads aur is folder me padi ScriptHookV zip (sabse nayi pehle)
:fromfolders
for /f "delims=" %%Z in ('dir /b /a-d /o-d "%DL%\ScriptHookV*.zip" 2^>nul') do call :unzip "%DL%\%%Z"
for /f "delims=" %%Z in ('dir /b /a-d /o-d "%SRCFULL%\ScriptHookV*.zip" 2^>nul') do call :unzip "%SRCFULL%\%%Z"
goto :eof

rem -- zip se sirf ScriptHookV.dll aur ASI loader nikalo, jo game me abhi nahi hain
:unzip
if exist "%GAME%\ScriptHookV.dll" if exist "%GAME%\%LOADER%" goto :eof
if not exist "%~1" goto :eof
set "TMPX=%TEMP%\ares_shv_%RANDOM%%RANDOM%"
mkdir "%TMPX%" 2>nul
if errorlevel 1 goto :eof
"%SystemRoot%\System32\tar.exe" -xf "%~1" -C "%TMPX%" >nul 2>nul
call :pick ScriptHookV.dll
call :pick %LOADER%
rmdir /s /q "%TMPX%"
goto :eof

:pick
if exist "%GAME%\%~1" goto :eof
for /r "%TMPX%" %%P in (%~1) do if exist "%%P" copy /y "%%P" "%GAME%\%~1" >nul 2>nul
goto :eof
