; VWorlds Revival Windows Installer (NSIS)
; Supports Win32 (win32-classic, win32-sdl3) and x64 (x64-sdl3) variants.
; Gets the Visual C++ runtime if it is missing, registers the COM DLLs via the
; architecture-matched regsvr32.exe and writes Software\Microsoft\V-Worlds\Paths.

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

; The compiler's version is 14.44. The runtime has to be at least as new.
!define RUNTIME_KEY "SOFTWARE\Microsoft\VisualStudio\14.0\VC\Runtimes\${ARCH}"
!define RUNTIME_MINOR 44
!define RUNTIME_URL "https://aka.ms/vs/17/release/vc_redist.${ARCH}.exe"
!define PATHS_KEY "Software\Microsoft\V-Worlds\Paths"

Var NotRegistered
Var SafeDir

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

; Without the runtime and MFC, no DLL can be registered. A fresh Windows doesn't have them.
Function GetRuntime
  ReadRegDWORD $0 HKLM "${RUNTIME_KEY}" "Minor"
  ${If} $0 >= ${RUNTIME_MINOR}
    Return
  ${EndIf}
  DetailPrint "Getting the Visual C++ runtime from Microsoft..."
  InitPluginsDir
  nsExec::ExecToLog '"$SYSDIR\curl.exe" -fsSL -o "$PLUGINSDIR\vc_redist.exe" ${RUNTIME_URL}'
  Pop $0
  ExecWait '"$PLUGINSDIR\vc_redist.exe" /install /quiet /norestart' $0
  DetailPrint "Its setup ended with $0."
  ReadRegDWORD $0 HKLM "${RUNTIME_KEY}" "Minor"
  ${If} $0 < ${RUNTIME_MINOR}
    MessageBox MB_OK|MB_ICONSTOP "VWorlds Revival needs Microsoft's Visual C++ runtime, which couldn't be installed. \
      Please get it from$\n$\n${RUNTIME_URL}$\n$\nand then start this setup again." /SD IDOK
    SetErrorLevel 3
    Abort "The Visual C++ runtime is missing."
  ${EndIf}
FunctionEnd

; The DLLs register themselves, and find worlds and content, through Windows' own code page. If the folder's name has
; letters that aren't in it, they get its short name.
!macro FindSafeDir
  StrCpy $SafeDir $INSTDIR
  StrCpy $1 $INSTDIR
  System::Call 'kernel32::WideCharToMultiByte(i 0, i 0x400, w r1, i -1, p 0, i 0, p 0, *i 0 r0)'
  ${If} $0 <> 0
    GetFullPathName /SHORT $SafeDir $INSTDIR
  ${EndIf}
!macroend

!macro RegComDll DLL_NAME
!if "${ARCH}" == "x64"
  ${DisableX64FSRedirection}
  nsExec::ExecToLog '"$WINDIR\System32\regsvr32.exe" /s /c "$SafeDir\bin\${DLL_NAME}"'
  ${EnableX64FSRedirection}
!else
  ${If} ${RunningX64}
    nsExec::ExecToLog '"$WINDIR\SysWOW64\regsvr32.exe" /s /c "$SafeDir\bin\${DLL_NAME}"'
  ${Else}
    nsExec::ExecToLog '"$SYSDIR\regsvr32.exe" /s /c "$SafeDir\bin\${DLL_NAME}"'
  ${EndIf}
!endif
  Pop $0
  ${If} $0 != 0
    DetailPrint "${DLL_NAME} couldn't be registered (error $0)."
    StrCpy $NotRegistered "$NotRegistered ${DLL_NAME}"
  ${EndIf}
!macroend

; Where the programs find their folders: for this user, and for everybody else on the computer.
!macro WritePaths ROOT
  WriteRegStr ${ROOT} "${PATHS_KEY}" "WorldPath" "$SafeDir\worlds\"
  WriteRegStr ${ROOT} "${PATHS_KEY}" "ContentPath" "$SafeDir\content\"
  WriteRegStr ${ROOT} "${PATHS_KEY}" "AvatarGraphicsPath" "$SafeDir\content\Avatar Graphics\"
  WriteRegStr ${ROOT} "${PATHS_KEY}" "AvatarPath" "$SafeDir\avatars\"
  WriteRegStr ${ROOT} "${PATHS_KEY}" "HelpPath" "$SafeDir\docs\"
  WriteRegStr ${ROOT} "${PATHS_KEY}" "WorldWizPath" "$SafeDir\content\SDK\Wizards\World\"
!macroend

; Only if they are this installation's.
!macro DeletePaths ROOT
  ReadRegStr $0 ${ROOT} "${PATHS_KEY}" "ContentPath"
  ${If} $0 == "$SafeDir\content\"
    DeleteRegValue ${ROOT} "${PATHS_KEY}" "WorldPath"
    DeleteRegValue ${ROOT} "${PATHS_KEY}" "ContentPath"
    DeleteRegValue ${ROOT} "${PATHS_KEY}" "AvatarGraphicsPath"
    DeleteRegValue ${ROOT} "${PATHS_KEY}" "AvatarPath"
    DeleteRegValue ${ROOT} "${PATHS_KEY}" "HelpPath"
    DeleteRegValue ${ROOT} "${PATHS_KEY}" "WorldWizPath"
    DeleteRegKey /ifempty ${ROOT} "${PATHS_KEY}"
  ${EndIf}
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
  Pop $0
!macroend

Section "VWorlds Revival (${VARIANT})" SecMain
  Call GetRuntime

  SetOutPath "$INSTDIR"
  File /r "${STAGE_DIR}\*.*"

  ; Everybody makes worlds and avatars, and only administrators may write under Program Files.
  nsExec::ExecToLog '"$SYSDIR\icacls.exe" "$INSTDIR\worlds" /grant *S-1-5-32-545:(OI)(CI)M'
  Pop $0
  nsExec::ExecToLog '"$SYSDIR\icacls.exe" "$INSTDIR\avatars" /grant *S-1-5-32-545:(OI)(CI)M'
  Pop $0

  !insertmacro FindSafeDir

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

  !insertmacro WritePaths HKCU
  !insertmacro WritePaths HKLM

  ; Uninstaller & Add/Remove Programs entry
  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayName" "VWorlds Revival (${VARIANT})"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "Publisher" "VWorlds Revival (CodaLilitari fork)"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "NoRepair" 1

  ; Start Menu shortcuts, for everybody (up to v0.9.1 they were only for the user who ran the setup)
  RMDir /r "$SMPROGRAMS\VWorlds Revival (${VARIANT})"
  SetShellVarContext all
  CreateDirectory "$SMPROGRAMS\VWorlds Revival (${VARIANT})"
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds WebView2 Client (Gallery).lnk" "$INSTDIR\launch_webclient_wv2.bat" "Gallery basic" "$INSTDIR\bin\webclient-wv2.exe" 0
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds RenderHost (Gallery).lnk" "$INSTDIR\launch.bat" "Gallery" "$INSTDIR\bin\renderhost.exe" 0
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds Classic IE Client (Gallery).lnk" "$INSTDIR\launch_webclient.bat" "Gallery" "$INSTDIR\bin\webclient.exe" 0
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\Uninstall VWorlds Revival.lnk" "$INSTDIR\Uninstall.exe"

  ${If} $NotRegistered != ""
    MessageBox MB_OK|MB_ICONEXCLAMATION "VWorlds Revival won't work, because these parts of it couldn't be registered:$\n$\n$NotRegistered" /SD IDOK
    SetErrorLevel 2
  ${EndIf}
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

  SetShellVarContext all
  RMDir /r "$SMPROGRAMS\VWorlds Revival (${VARIANT})"
  DeleteRegKey HKLM "${UNINST_REG_KEY}"
  !insertmacro FindSafeDir
  !insertmacro DeletePaths HKCU
  !insertmacro DeletePaths HKLM

  ; Remove installed tree (preserving people's worlds and avatars)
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
  Delete "$INSTDIR\worlds\README.txt"
  Delete "$INSTDIR\avatars\README.txt"
  RMDir "$INSTDIR\worlds"
  RMDir "$INSTDIR\avatars"
  RMDir "$INSTDIR"
SectionEnd
