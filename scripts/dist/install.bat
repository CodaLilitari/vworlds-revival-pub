@echo off
REM VWorlds Revival - Install
REM Registers COM DLLs, sets up registry paths, checks prerequisites
REM MUST BE RUN AS ADMINISTRATOR
setlocal EnableExtensions DisableDelayedExpansion

echo ============================================
echo   VWorlds Revival - Installer
echo ============================================
echo.

net session >nul 2>&1
if %errorLevel% neq 0 (
    echo ERROR: This script must be run as Administrator.
    echo Right-click and select "Run as administrator"
    pause
    exit /b 1
)

set "ROOT=%~dp0"
set "BIN=%ROOT%bin"
set "CONTENT=%ROOT%content"
set "WORLDS=%ROOT%worlds"

REM Check prerequisites
echo Checking prerequisites...
if not exist "%BIN%\vwsystem.dll" (
    echo ERROR: bin\vwsystem.dll not found. Extract the full release zip first.
    pause
    exit /b 1
)

REM Detect binary architecture (x86 vs x64) from PE header of vwsystem.dll
set "ARCH="
for /f "usebackq delims=" %%a in (`powershell -NoProfile -NonInteractive -Command "$b=[IO.File]::ReadAllBytes($env:BIN+'\vwsystem.dll');$o=[BitConverter]::ToInt32($b,60);switch([BitConverter]::ToUInt16($b,$o+4)){0x8664{'x64'} 0x14c{'x86'}}" 2^>nul`) do set "ARCH=%%a"
if not defined ARCH (
    echo ERROR: Cannot determine the architecture of bin\vwsystem.dll.
    goto failed
)
set "SYSBIN=%SystemRoot%\System32"
if /i "%ARCH%"=="x86" (
    if exist "%SystemRoot%\SysWOW64\regsvr32.exe" set "SYSBIN=%SystemRoot%\SysWOW64"
) else (
    if defined PROCESSOR_ARCHITEW6432 set "SYSBIN=%SystemRoot%\Sysnative"
)
set "VCREDIST_KEY=HKLM\SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\%ARCH%"
set "VCREDIST_URL=https://aka.ms/vc14/vc_redist.%ARCH%.exe"
set "VCREDIST_EXE=%TEMP%\vc_redist.%ARCH%.exe"
echo   Detected architecture: %ARCH%

REM Check for VC++ Redistributable using the same registry view as the DLLs.
"%SYSBIN%\reg.exe" query "%VCREDIST_KEY%" /v Version >nul 2>&1
if errorlevel 1 (
    echo Visual C++ Redistributable %ARCH% not found. Downloading...
    powershell -NoProfile -NonInteractive -Command "$ErrorActionPreference='Stop'; Invoke-WebRequest -UseBasicParsing -Uri $env:VCREDIST_URL -OutFile $env:VCREDIST_EXE"
    if errorlevel 1 goto runtime_failed
    echo Installing VC++ Redistributable...
    "%VCREDIST_EXE%" /install /quiet /norestart
    if errorlevel 1 goto runtime_failed
)

if not exist "%WORLDS%" mkdir "%WORLDS%"
if not exist "%WORLDS%" (
    echo ERROR: Could not create the worlds folder.
    goto failed
)

echo.
echo Registering COM DLLs (%ARCH%)...
for %%d in (vwsystem d2d vwmm vwfound vwprops vwstudio vwrendvw objexplr uictrl) do (
    echo   %%d.dll
    "%SYSBIN%\regsvr32.exe" /s "%BIN%\%%d.dll"
    if errorlevel 1 (
        echo ERROR: Could not register %%d.dll. Check the %ARCH% runtime and extract the complete package.
        goto failed
    )
)

REM Set Unicode paths directly in the matching registry view.
echo.
echo Setting registry paths...
"%SYSBIN%\WindowsPowerShell\v1.0\powershell.exe" -NoProfile -NonInteractive -Command "$ErrorActionPreference='Stop'; $key=[Microsoft.Win32.Registry]::CurrentUser.CreateSubKey('Software\Microsoft\V-Worlds\Paths'); $key.SetValue('WorldPath',$env:WORLDS+'\'); $key.SetValue('ContentPath',$env:CONTENT+'\'); $key.SetValue('AvatarGraphicsPath',$env:CONTENT+'\Avatar Graphics\'); $key.SetValue('AvatarPath',$env:CONTENT+'\Avatar Graphics\'); $key.SetValue('HelpPath',$env:ROOT+'docs\'); $key.SetValue('WorldWizPath',$env:CONTENT+'\SDK\Wizards\World\'); $key.Close()"
if errorlevel 1 (
    echo ERROR: Could not write the V-Worlds paths.
    goto failed
)
echo   Paths set to "%ROOT%"

echo.
echo ============================================
echo   Installation complete!
echo ============================================
echo.
echo   Run launch.bat to start a world.
echo   Run launch.bat DesktopWorld for the full lobby.
echo.
pause
exit /b 0

:runtime_failed
echo Could not finish installing the runtime. Restart Windows if prompted.
echo Install manually from %VCREDIST_URL% and then retry.
:failed
echo Installation did not finish. Some components may already be registered.
pause
exit /b 1
