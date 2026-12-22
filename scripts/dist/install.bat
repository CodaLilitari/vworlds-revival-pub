@echo off
REM VWorlds Revival - Install
REM Registers COM DLLs, sets up registry paths, checks prerequisites
REM MUST BE RUN AS ADMINISTRATOR
setlocal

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
set "WORLDS=%ROOT%worlds"

REM Check prerequisites
echo Checking prerequisites...
if not exist "%BIN%\vwsystem.dll" (
    echo ERROR: bin\vwsystem.dll not found. Extract the full release zip first.
    pause
    exit /b 1
)

REM Detect binary architecture (x86 vs x64) from PE header of vwsystem.dll
set ARCH=x86
set REGSVR=C:\Windows\SysWOW64\regsvr32.exe
set REGEXE=C:\Windows\SysWOW64\reg.exe
set VCREDIST_KEY=HKLM\SOFTWARE\WOW6432Node\Microsoft\VisualStudio\14.0\VC\Runtimes\x86
set VCREDIST_URL=https://aka.ms/vs/17/release/vc_redist.x86.exe
set VCREDIST_EXE=%TEMP%\vc_redist.x86.exe
for /f "usebackq delims=" %%a in (`powershell -NoProfile -Command "$b=[IO.File]::ReadAllBytes($env:BIN+'\vwsystem.dll');$o=[BitConverter]::ToInt32($b,60);if([BitConverter]::ToUInt16($b,$o+4)-eq 0x8664){'x64'}else{'x86'}" 2^>nul`) do set ARCH=%%a
if /i "%ARCH%"=="x64" (
    set REGSVR=C:\Windows\System32\regsvr32.exe
    set REGEXE=C:\Windows\System32\reg.exe
    set VCREDIST_KEY=HKLM\SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\x64
    set VCREDIST_URL=https://aka.ms/vs/17/release/vc_redist.x64.exe
    set VCREDIST_EXE=%TEMP%\vc_redist.x64.exe
)
echo   Detected architecture: %ARCH%

REM Check for VC++ Redistributable. It has to be at least as new as the compiler, which is 14.44.
set VCMINOR=0
for /f "tokens=3" %%v in ('reg query "%VCREDIST_KEY%" /v Minor 2^>nul') do set /a VCMINOR=%%v
if %VCMINOR% LSS 44 (
    echo VC++ 2022 Redistributable %ARCH% not found, or too old. Downloading...
    powershell -NoProfile -Command "$ProgressPreference=0; Invoke-WebRequest -UseBasicParsing -Uri $env:VCREDIST_URL -OutFile $env:VCREDIST_EXE"
    if exist "%VCREDIST_EXE%" (
        echo Installing VC++ Redistributable...
        "%VCREDIST_EXE%" /install /quiet /norestart
        echo   Done.
    ) else (
        echo   Download failed. Install manually: %VCREDIST_URL%
    )
    echo.
)

REM Create the folders for worlds and avatars if needed
if not exist "%WORLDS%" mkdir "%WORLDS%"
if not exist "%ROOT%avatars" mkdir "%ROOT%avatars"

REM The DLLs register themselves, and find worlds and content, through Windows' own code page.
REM If this folder's name has letters that aren't in it, they get its short name.
set "SAFE=%ROOT%"
for /f "usebackq delims=" %%a in (`powershell -NoProfile -Command "$e=[Text.Encoding]::Default;if($e.GetString($e.GetBytes($env:ROOT)) -cne $env:ROOT){(New-Object -ComObject Scripting.FileSystemObject).GetFolder($env:ROOT).ShortPath}" 2^>nul`) do set "SAFE=%%a\"

REM Register COM DLLs
echo.
echo Registering COM DLLs (%ARCH%)...
set FAILED=
for %%d in (vwsystem d2d vwmm vwfound vwprops vwstudio vwrendvw objexplr uictrl) do (
    echo   %%d.dll
    %REGSVR% /s /c "%SAFE%bin\%%d.dll" || set FAILED=1
)
if defined FAILED (
    echo.
    echo ERROR: Not all of them could be registered, so VWorlds won't work.
    echo Either the Visual C++ runtime is missing: %VCREDIST_URL%
    echo or VWorlds needs a folder with a plainer name, such as C:\VWorlds.
    pause
    exit /b 1
)

REM Set up registry paths, for this user and for everybody else on this computer.
REM (The last backslash is doubled so that it doesn't escape the quote.)
echo.
echo Setting registry paths...
for %%h in (HKCU HKLM) do (
    %REGEXE% add "%%h\Software\Microsoft\V-Worlds\Paths" /f /v WorldPath /d "%SAFE%worlds\\" >nul
    %REGEXE% add "%%h\Software\Microsoft\V-Worlds\Paths" /f /v ContentPath /d "%SAFE%content\\" >nul
    %REGEXE% add "%%h\Software\Microsoft\V-Worlds\Paths" /f /v AvatarGraphicsPath /d "%SAFE%content\Avatar Graphics\\" >nul
    %REGEXE% add "%%h\Software\Microsoft\V-Worlds\Paths" /f /v AvatarPath /d "%SAFE%avatars\\" >nul
    %REGEXE% add "%%h\Software\Microsoft\V-Worlds\Paths" /f /v HelpPath /d "%SAFE%docs\\" >nul
    %REGEXE% add "%%h\Software\Microsoft\V-Worlds\Paths" /f /v WorldWizPath /d "%SAFE%content\SDK\Wizards\World\\" >nul
)
echo   Paths set to: "%ROOT%"

echo.
echo ============================================
echo   Installation complete!
echo ============================================
echo.
echo   Run launch.bat to start a world.
echo   Run launch.bat DesktopWorld for the full lobby.
echo.
pause
