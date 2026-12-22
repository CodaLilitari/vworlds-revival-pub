@echo off
REM VWorlds Revival - Uninstall (Unregister COM DLLs)
REM MUST BE RUN AS ADMINISTRATOR
setlocal

net session >nul 2>&1
if %errorLevel% neq 0 (
    echo ERROR: This script must be run as Administrator.
    pause
    exit /b 1
)

set "BIN=%~dp0bin"
set ARCH=x86
set REGSVR=C:\Windows\SysWOW64\regsvr32.exe
if exist "%BIN%\vwsystem.dll" (
    for /f "usebackq delims=" %%a in (`powershell -NoProfile -Command "$b=[IO.File]::ReadAllBytes($env:BIN+'\vwsystem.dll');$o=[BitConverter]::ToInt32($b,60);if([BitConverter]::ToUInt16($b,$o+4)-eq 0x8664){'x64'}else{'x86'}" 2^>nul`) do set ARCH=%%a
)
if /i "%ARCH%"=="x64" set REGSVR=C:\Windows\System32\regsvr32.exe

echo Unregistering COM DLLs (%ARCH%)...
for %%d in (vwsystem d2d vwmm vwfound vwprops vwstudio vwrendvw objexplr uictrl) do (
    echo   %%d.dll
    %REGSVR% /s /u "%BIN%\%%d.dll"
)

echo.
echo Uninstall complete.
pause
