@echo off
REM VWorlds Revival - Multi-user test (two clients)
REM Usage: launch_multiuser.bat [worldname]
setlocal

set WORLD=%~1
if "%WORLD%"=="" set WORLD=Gallery

set BIN=%~dp0bin

echo ============================================
echo   VWorlds Revival: %WORLD% (Multi-user)
echo ============================================

REM Preserve other sessions, including unsaved work in Authoring.
tasklist /FI "IMAGENAME eq serverV2.exe" /NH | find /I "serverV2.exe" >nul
if not errorlevel 1 (
    echo A VWorlds server is running. Use VWorlds Tools to join it, or close it before starting a new server.
    pause
    exit /b 1
)

echo Starting server...
start "VWorlds Server" "%BIN%\serverV2.exe"
timeout /t 3 /nobreak >nul

echo Launching Alice...
start "Alice" "%BIN%\renderhost.exe" --trace --autoconnect --server localhost --world %WORLD% --user Alice --avatar alice.spr --cmdwin
timeout /t 3 /nobreak >nul

echo Launching Bob...
"%BIN%\renderhost.exe" --trace --autoconnect --server localhost --world %WORLD% --user Bob --avatar bob.spr --cmdwin

echo Close the server window when all clients have finished.
