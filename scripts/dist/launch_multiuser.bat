@echo off
REM VWorlds Revival - Multi-user test (two clients)
REM Usage: launch_multiuser.bat [worldname]
setlocal

set WORLD=%~1
if "%WORLD%"=="" set WORLD=Gallery

set "BIN=%~dp0bin"

echo ============================================
echo   VWorlds Revival: %WORLD% (Multi-user)
echo ============================================

REM A server that is running already goes on, with whoever is in it.
tasklist /FI "IMAGENAME eq serverV2.exe" /NH 2>nul | find /I "serverV2.exe" >nul
if errorlevel 1 (
    echo Starting server...
    start "VWorlds Server" "%BIN%\serverV2.exe"
    timeout /t 3 /nobreak >nul
)

echo Launching Alice...
start "Alice" "%BIN%\renderhost.exe" --trace --autoconnect --server localhost --world %WORLD% --user Alice --avatar alice.spr --cmdwin
timeout /t 3 /nobreak >nul

echo Launching Bob...
"%BIN%\renderhost.exe" --trace --autoconnect --server localhost --world %WORLD% --user Bob --avatar bob.spr --cmdwin

echo The server goes on running. Close its window when everybody has left.
