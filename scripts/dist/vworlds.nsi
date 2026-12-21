; VWorlds Revival Windows Installer (NSIS)
; Supports Win32 (win32-classic, win32-sdl3) and x64 (x64-sdl3) variants.
; Registers COM DLLs via the architecture-matched regsvr32.exe and writes
; HKCU\Software\Microsoft\V-Worlds\Paths.

!include "MUI2.nsh"
!include "x64.nsh"

!ifndef VERSION
  !define VERSION "dev"
!endif
!ifndef VARIANT
  !define VARIANT "x64-sdl3"
!endif
!ifndef ARCH
  !define ARCH "x64"
!endif
!ifndef STAGE_DIR
  !error "STAGE_DIR must be defined via /DSTAGE_DIR=..."
!endif
!ifndef OUT_FILE
  !define OUT_FILE "VWorlds-Setup-${VARIANT}.exe"
!endif

Name "VWorlds Revival (${VARIANT})"
OutFile "${OUT_FILE}"
Unicode True
RequestExecutionLevel admin
SetCompressor zlib

!if "${ARCH}" == "x64"
  InstallDir "$PROGRAMFILES64\VWorlds Revival"
  !define UNINST_REG_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\VWorldsRevival-x64"
!else
  InstallDir "$PROGRAMFILES\VWorlds Revival"
  !define UNINST_REG_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\VWorldsRevival-x86"
!endif

!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${STAGE_DIR}\license.txt"
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "English"

Function .onInit
!if "${ARCH}" == "x64"
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "This 64-bit VWorlds Revival installer requires 64-bit Windows."
    Abort
  ${EndIf}
  SetRegView 64
!else
  SetRegView 32
!endif
FunctionEnd

Function un.onInit
!if "${ARCH}" == "x64"
  SetRegView 64
!else
  SetRegView 32
!endif
FunctionEnd

!macro RegComDll DLL_NAME
!if "${ARCH}" == "x64"
  ${DisableX64FSRedirection}
  nsExec::ExecToLog '"$WINDIR\System32\regsvr32.exe" /s /c "$INSTDIR\bin\${DLL_NAME}"'
  ${EnableX64FSRedirection}
!else
  ${If} ${RunningX64}
    nsExec::ExecToLog '"$WINDIR\SysWOW64\regsvr32.exe" /s /c "$INSTDIR\bin\${DLL_NAME}"'
  ${Else}
    nsExec::ExecToLog '"$SYSDIR\regsvr32.exe" /s /c "$INSTDIR\bin\${DLL_NAME}"'
  ${EndIf}
!endif
!macroend

!macro UnregComDll DLL_NAME
!if "${ARCH}" == "x64"
  ${DisableX64FSRedirection}
  nsExec::ExecToLog '"$WINDIR\System32\regsvr32.exe" /s /u "$INSTDIR\bin\${DLL_NAME}"'
  ${EnableX64FSRedirection}
!else
  ${If} ${RunningX64}
    nsExec::ExecToLog '"$WINDIR\SysWOW64\regsvr32.exe" /s /u "$INSTDIR\bin\${DLL_NAME}"'
  ${Else}
    nsExec::ExecToLog '"$SYSDIR\regsvr32.exe" /s /u "$INSTDIR\bin\${DLL_NAME}"'
  ${EndIf}
!endif
!macroend

Section "VWorlds Revival (${VARIANT})" SecMain
  SetOutPath "$INSTDIR"
  File /r "${STAGE_DIR}\*.*"

  ; Register all 9 COM DLLs (including d2d.dll)
  DetailPrint "Registering COM DLLs (${ARCH})..."
  !insertmacro RegComDll "vwsystem.dll"
  !insertmacro RegComDll "d2d.dll"
  !insertmacro RegComDll "vwmm.dll"
  !insertmacro RegComDll "vwfound.dll"
  !insertmacro RegComDll "vwprops.dll"
  !insertmacro RegComDll "vwstudio.dll"
  !insertmacro RegComDll "vwrendvw.dll"
  !insertmacro RegComDll "objexplr.dll"
  !insertmacro RegComDll "uictrl.dll"

  ; Write V-Worlds path configuration for current user
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "WorldPath" "$INSTDIR\worlds\"
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "ContentPath" "$INSTDIR\content\"
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "AvatarGraphicsPath" "$INSTDIR\content\Avatar Graphics\"
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "AvatarPath" "$INSTDIR\content\Avatar Graphics\"
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "HelpPath" "$INSTDIR\docs\"
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "WorldWizPath" "$INSTDIR\content\SDK\Wizards\World\"

  ; Uninstaller & Add/Remove Programs entry
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayName" "VWorlds Revival (${VARIANT})"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "Publisher" "VWorlds Revival (CodaLilitari fork)"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "NoRepair" 1

  ; Start Menu shortcuts
  CreateDirectory "$SMPROGRAMS\VWorlds Revival (${VARIANT})"
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds WebView2 Client (Gallery).lnk" "$INSTDIR\launch_webclient_wv2.bat" "Gallery basic" "$INSTDIR\bin\webclient-wv2.exe" 0
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds RenderHost (Gallery).lnk" "$INSTDIR\launch.bat" "Gallery" "$INSTDIR\bin\renderhost.exe" 0
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds Classic IE Client (Gallery).lnk" "$INSTDIR\launch_webclient.bat" "Gallery" "$INSTDIR\bin\webclient.exe" 0
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\Uninstall VWorlds Revival.lnk" "$INSTDIR\Uninstall.exe"
SectionEnd

Section "Uninstall"
  DetailPrint "Unregistering COM DLLs (${ARCH})..."
  !insertmacro UnregComDll "uictrl.dll"
  !insertmacro UnregComDll "objexplr.dll"
  !insertmacro UnregComDll "vwrendvw.dll"
  !insertmacro UnregComDll "vwstudio.dll"
  !insertmacro UnregComDll "vwprops.dll"
  !insertmacro UnregComDll "vwfound.dll"
  !insertmacro UnregComDll "vwmm.dll"
  !insertmacro UnregComDll "d2d.dll"
  !insertmacro UnregComDll "vwsystem.dll"

  RMDir /r "$SMPROGRAMS\VWorlds Revival (${VARIANT})"
  DeleteRegKey HKLM "${UNINST_REG_KEY}"

  ; Remove installed tree (preserving user worlds/ if user added custom .vwc files)
  ; Only if the folder is really ours: others use names such as bin and scripts too.
  IfFileExists "$INSTDIR\content\Client-WV2\shared\bridge.js" 0 +4
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\content"
  RMDir /r "$INSTDIR\scripts"
  Delete "$INSTDIR\install.bat"
  Delete "$INSTDIR\uninstall.bat"
  Delete "$INSTDIR\launch.bat"
  Delete "$INSTDIR\launch_multiuser.bat"
  Delete "$INSTDIR\launch_webclient.bat"
  Delete "$INSTDIR\launch_webclient_wv2.bat"
  Delete "$INSTDIR\THIRD-PARTY-NOTICES.txt"
  Delete "$INSTDIR\license.txt"
  Delete "$INSTDIR\readme.txt"
  Delete "$INSTDIR\FORK.md"
  Delete "$INSTDIR\README-PORTABLE.txt"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd
