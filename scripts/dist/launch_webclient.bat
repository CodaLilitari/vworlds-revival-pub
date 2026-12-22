@echo off
REM VWorlds Revival - Launch the original 1999 HTML+VBScript+ActiveX client
REM Usage: launch_webclient.bat [worldname]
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
echo   VWorlds Revival: %WORLD% (Classic IE Client, %ARCH%)
echo ============================================
echo.
echo   This launches the original 1999 HTML client
echo   in a WebBrowser control. For modern Windows 11
echo   (or x64 without VBScript), use launch_webclient_wv2.bat.
echo.

taskkill /f /im webclient.exe 2>nul
taskkill /f /im webclient-wv2.exe 2>nul
taskkill /f /im renderhost.exe 2>nul
taskkill /f /im serverV2.exe 2>nul
timeout /t 1 /nobreak >nul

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

echo Starting server...
start "VWorlds Server" "%BIN%\serverV2.exe"
timeout /t 3 /nobreak >nul

echo Launching original HTML client...
"%BIN%\webclient.exe" --server localhost --world %WORLD%

taskkill /f /im serverV2.exe 2>nul
