@echo off
REM VWorlds Revival - Launch a world (renderhost.exe)
REM Usage: launch.bat [worldname]
REM Available: Gallery, Home, Landscape, Office, Spuck, DesktopWorld
setlocal

set WORLD=%~1
if "%WORLD%"=="" set WORLD=Gallery

set "ROOT=%~dp0"
set "BIN=%ROOT%bin"
set "WORLDS=%ROOT%worlds"
set "SCRIPTS=%ROOT%scripts"

REM Detect x86 vs x64 from PE header of vwsystem.dll
set ARCH=x86
set CSCRIPT=C:\Windows\SysWOW64\cscript.exe
for /f "usebackq delims=" %%a in (`powershell -NoProfile -Command "$b=[IO.File]::ReadAllBytes($env:BIN+'\vwsystem.dll');$o=[BitConverter]::ToInt32($b,60);if([BitConverter]::ToUInt16($b,$o+4)-eq 0x8664){'x64'}else{'x86'}" 2^>nul`) do set ARCH=%%a
if /i "%ARCH%"=="x64" set CSCRIPT=C:\Windows\System32\cscript.exe

echo ============================================
echo   VWorlds Revival: %WORLD% (%ARCH%)
echo ============================================
echo.

REM Create world if .vwc doesn't exist
if not exist "%WORLDS%\%WORLD%.vwc" (
    echo Creating %WORLD%...
    cd /d "%BIN%"
    if /i "%WORLD%"=="DesktopWorld" (
        "%CSCRIPT%" /nologo "%SCRIPTS%\create_desktopworld.vbs"
    ) else (
        "%CSCRIPT%" /nologo "%SCRIPTS%\create_allworlds.vbs" %WORLD%
        if not exist "%WORLDS%\%WORLD%.vwc" (
            if exist "%SCRIPTS%\py\create_allworlds.py" (
                echo Falling back to Python world creator...
                python "%SCRIPTS%\py\create_allworlds.py" %WORLD% --save
            )
        )
    )
    if not exist "%WORLDS%\%WORLD%.vwc" (
        echo ERROR: Failed to create world %WORLD%
        echo Make sure install.bat was run as Administrator.
        pause
        exit /b 1
    )
)

REM A server that is running already goes on, with whoever is in it.
tasklist /FI "IMAGENAME eq serverV2.exe" /NH 2>nul | find /I "serverV2.exe" >nul
if errorlevel 1 (
    echo Starting server...
    start "VWorlds Server" "%BIN%\serverV2.exe"
    timeout /t 3 /nobreak >nul
)

echo Launching renderer...
echo.
echo   Controls:
echo     Arrow keys / mouse drag - Navigate
echo     Right-click objects - Context menu
echo     Ctrl+S - Save world
echo     Command Window - Type VBScript or JavaScript commands
echo.
"%BIN%\renderhost.exe" --autoconnect --server localhost --world %WORLD% --user Explorer --avatar alice.spr --cmdwin

echo The server goes on running. Close its window when everybody has left.
