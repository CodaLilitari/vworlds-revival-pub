; VWorlds Revival Windows Installer (NSIS)
; Supports Win32 (win32-classic, win32-sdl3) and x64 (x64-sdl3) variants.
; Registers COM DLLs via the architecture-matched regsvr32.exe and writes
; HKCU\Software\Microsoft\V-Worlds\Paths.

!include "MUI2.nsh"
!include "FileFunc.nsh"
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

; Check the appropriate system directory before extracting files. An
; application-local runtime included by the build also satisfies this check.
!macro CheckRuntime DLL_NAME
!if /FileExists "${STAGE_DIR}\bin\${DLL_NAME}"
  !echo "Bundled runtime component ${DLL_NAME}"
!else
  ${IfNot} ${FileExists} "$SYSDIR\${DLL_NAME}"
    StrCpy $0 "${DLL_NAME}"
  ${EndIf}
!endif
!macroend

Function .onInit
!if "${ARCH}" == "x64"
  ${IfNot} ${RunningX64}
    MessageBox MB_OK|MB_ICONSTOP "This 64-bit VWorlds Revival installer requires 64-bit Windows."
    Abort
  ${EndIf}
  SetRegView 64
  ${DisableX64FSRedirection}
!else
  SetRegView 32
!endif
  StrCpy $0 ""
  !insertmacro CheckRuntime "vcruntime140.dll"
  !insertmacro CheckRuntime "msvcp140.dll"
!if "${ARCH}" == "x64"
  !insertmacro CheckRuntime "vcruntime140_1.dll"
!endif
  !insertmacro CheckRuntime "mfc140.dll"
!if "${ARCH}" == "x64"
  ${EnableX64FSRedirection}
!endif
  ${If} $0 != ""
    MessageBox MB_OK|MB_ICONSTOP "VWorlds needs the Microsoft Visual C++ Redistributable (${ARCH}). The system is missing $0.$\r$\n$\r$\nInstall or repair it, then run setup again.$\r$\nhttps://aka.ms/vc14/vc_redist.${ARCH}.exe" /SD IDOK
    SetErrorLevel 2
    Abort
  ${EndIf}
FunctionEnd

Function un.onInit
!if "${ARCH}" == "x64"
  SetRegView 64
!else
  SetRegView 32
!endif
FunctionEnd

; Build with Python 3 for Windows. The file list is compiled into the
; uninstaller, which never runs Python or reads a list from the installed tree.
!tempfile REMOVE_LIST
!system 'python -B build_uninstall.py "${REMOVE_LIST}" "${STAGE_DIR}"' = 0

!macro RunRegsvr DLL_NAME ACTION SWITCH
!if "${ARCH}" == "x64"
  ${DisableX64FSRedirection}
  nsExec::ExecToLog '"$WINDIR\System32\regsvr32.exe" /s ${SWITCH} "$INSTDIR\bin\${DLL_NAME}"'
  ${EnableX64FSRedirection}
!else
  ${If} ${RunningX64}
    nsExec::ExecToLog '"$WINDIR\SysWOW64\regsvr32.exe" /s ${SWITCH} "$INSTDIR\bin\${DLL_NAME}"'
  ${Else}
    nsExec::ExecToLog '"$SYSDIR\regsvr32.exe" /s ${SWITCH} "$INSTDIR\bin\${DLL_NAME}"'
  ${EndIf}
!endif
  Pop $1
  ${If} $1 != "0"
    MessageBox MB_OK|MB_ICONSTOP "Could not ${ACTION} ${DLL_NAME} (regsvr32 returned $1). Check the ${ARCH} Visual C++ runtime and try again." /SD IDOK
    SetErrorLevel 1
    Abort "Failed to ${ACTION} ${DLL_NAME} ($1)"
  ${EndIf}
!macroend

!macro RegComDll DLL_NAME
  !insertmacro RunRegsvr "${DLL_NAME}" register ""
!macroend

!macro UnregComDll DLL_NAME
  ${If} ${FileExists} "$INSTDIR\bin\${DLL_NAME}"
    !insertmacro RunRegsvr "${DLL_NAME}" unregister "/u"
  ${EndIf}
!macroend

Section "VWorlds Revival (${VARIANT})" SecMain
  SetOutPath "$INSTDIR"
  File /r /x "content" /x "worlds" "${STAGE_DIR}\*.*"
  ; Do not replace local edits to worlds and assets during an upgrade.
  SetOverwrite off
  SetOutPath "$INSTDIR\content"
  File /r "${STAGE_DIR}\content\*.*"
  SetOutPath "$INSTDIR\worlds"
  File /r "${STAGE_DIR}\worlds\*.*"
  SetOverwrite on
  SetOutPath "$INSTDIR"
  ; Allow cleanup even if registering a component fails partway through.
  WriteUninstaller "$INSTDIR\Uninstall.exe"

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
  ; Keep checkpoints writable for non-elevated clients. Preserve an existing
  ; installation's local worlds if this is an upgrade.
  IfFileExists "$INSTDIR\worlds\*.vwc" 0 +3
    StrCpy $0 "$INSTDIR\worlds"
    Goto +3
  StrCpy $0 "$LOCALAPPDATA\VWorlds Revival\${VARIANT}\worlds"
  CreateDirectory "$0"
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "WorldPath" "$0\"
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "ContentPath" "$INSTDIR\content\"
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "AvatarGraphicsPath" "$INSTDIR\content\Avatar Graphics\"
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "AvatarPath" "$INSTDIR\content\Avatar Graphics\"
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "HelpPath" "$INSTDIR\docs\"
  WriteRegStr HKCU "Software\Microsoft\V-Worlds\Paths" "WorldWizPath" "$INSTDIR\content\SDK\Wizards\World\"

  ; Add/Remove Programs entry
  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayName" "VWorlds Revival (${VARIANT})"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "Publisher" "VWorlds Revival (CodaLilitari fork)"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_REG_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_REG_KEY}" "NoRepair" 1

  ; Start Menu shortcuts
  CreateDirectory "$SMPROGRAMS\VWorlds Revival (${VARIANT})"
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds Tools.lnk" "$INSTDIR\VWorlds.exe"
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds WebView2 Client (Gallery).lnk" "$INSTDIR\launch_webclient_wv2.bat" "Gallery basic" "$INSTDIR\bin\webclient-wv2.exe" 0
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds RenderHost (Gallery).lnk" "$INSTDIR\launch.bat" "Gallery" "$INSTDIR\bin\renderhost.exe" 0
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds Classic IE Client (Gallery).lnk" "$INSTDIR\launch_webclient.bat" "Gallery" "$INSTDIR\bin\webclient.exe" 0
  CreateShortcut "$SMPROGRAMS\VWorlds Revival (${VARIANT})\Uninstall VWorlds Revival.lnk" "$INSTDIR\Uninstall.exe"
SectionEnd

; The build embeds each relative path and its original MSI file hash. Never
; trust a file list from the installed tree or follow a directory junction.
Function un.RemoveUnchanged
  StrCpy $2 $0
  check_path:
    System::Call "kernel32::GetFileAttributesW(w r2) i.r3"
    IntOp $3 $3 & 0x400
    StrCmp $3 0 0 keep
    StrCmp $2 "$INSTDIR" hash_file
    ${GetParent} "$2" $2
    StrCmp $2 "" keep check_path
  hash_file:
    System::Call "*(i 20, i, i, i, i) p.r2"
    StrCmp $2 0 keep
    System::Call "msi::MsiGetFileHashW(w r0, i 0, p r2) i.r3"
    ${If} $3 == 0
      System::Call "*$2(i, i.r3, i.r4, i.r5, i.r6)"
      IntFmt $3 "%08X" $3
      IntFmt $4 "%08X" $4
      IntFmt $5 "%08X" $5
      IntFmt $6 "%08X" $6
      StrCmp "$3$4$5$6" "$1" 0 +2
        Delete "$0"
    ${EndIf}
    System::Free $2
  keep:
FunctionEnd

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

  Delete "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds Tools.lnk"
  Delete "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds WebView2 Client (Gallery).lnk"
  Delete "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds RenderHost (Gallery).lnk"
  Delete "$SMPROGRAMS\VWorlds Revival (${VARIANT})\VWorlds Classic IE Client (Gallery).lnk"
  Delete "$SMPROGRAMS\VWorlds Revival (${VARIANT})\Uninstall VWorlds Revival.lnk"
  RMDir "$SMPROGRAMS\VWorlds Revival (${VARIANT})"
  DeleteRegKey HKLM "${UNINST_REG_KEY}"

  SetOutPath "$TEMP"
  !include /CHARSET=UTF8 "${REMOVE_LIST}"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
SectionEnd

!delfile "${REMOVE_LIST}"
