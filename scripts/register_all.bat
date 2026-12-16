@echo off
REM Register all VWorlds COM DLLs (requires elevation)
REM Usage: register_all.bat [path\to\bin_dir]
REM Run as Administrator!
setlocal
set OUTDIR=%~1
if "%OUTDIR%"=="" set OUTDIR=%~dp0..\build\Debug

set ARCH=x86
set REGSVR=C:\Windows\SysWOW64\regsvr32.exe
set REGEXE=C:\Windows\SysWOW64\reg.exe
if exist "%OUTDIR%\vwsystem.dll" (
    for /f "usebackq delims=" %%a in (`powershell -NoProfile -Command "$b=[IO.File]::ReadAllBytes('%OUTDIR%\vwsystem.dll');$o=[BitConverter]::ToInt32($b,60);if([BitConverter]::ToUInt16($b,$o+4)-eq 0x8664){'x64'}else{'x86'}" 2^>nul`) do set ARCH=%%a
)
if /i "%ARCH%"=="x64" (
    set REGSVR=C:\Windows\System32\regsvr32.exe
    set REGEXE=C:\Windows\System32\reg.exe
)

echo Registering VWorlds COM servers (%ARCH%) from %OUTDIR%...
echo.

for %%d in (vwsystem d2d vwmm vwfound vwprops vwstudio vwrendvw objexplr uictrl) do (
    if exist "%OUTDIR%\%%d.dll" (
        %REGSVR% /s /c "%OUTDIR%\%%d.dll"
        if %ERRORLEVEL% EQU 0 (
            echo   %%d.dll - OK
        ) else (
            echo   %%d.dll - FAILED (error %ERRORLEVEL%)
        )
    ) else (
        echo   %%d.dll - NOT FOUND
    )
)

echo.
echo Registration complete. Use %ARCH% reg.exe to verify:
echo   %REGEXE% query HKCR\CLSID /s /f "build"
pause
