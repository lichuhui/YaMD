; NSIS installer for YaMD (FR-SYS-001): per-user, no admin rights required,
; supports standard NSIS /S silent install and /S silent uninstall, optional
; Markdown file association and Explorer "New > Markdown File" menu via HKCU.
;
; Build (makensis):
;   makensis /DYAMD_BIN_DIR=<path to yamd.exe dir> /DYAMD_VERSION=0.3.23 yamd.nsi

!ifndef YAMD_VERSION
  !define YAMD_VERSION "0.3.23"
!endif
!ifndef YAMD_BIN_DIR
  !define YAMD_BIN_DIR "..\..\build-release\bin"
!endif

Unicode true
!ifdef YAMD_OUTFILE
  OutFile "${YAMD_OUTFILE}"
!else
  OutFile "YaMD-setup-${YAMD_VERSION}.exe"
!endif
InstallDir "$LOCALAPPDATA\Programs\YaMD"
RequestExecutionLevel user
SetCompressor lzma
SilentInstall normal

!include "MUI2.nsh"

!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "YaMD (required)" SEC_MAIN
  SectionIn RO
  SetShellVarContext current
  SetOutPath "$INSTDIR"
  File "${YAMD_BIN_DIR}\yamd.exe"
  File /nonfatal "${YAMD_BIN_DIR}\*.dll"
  ; MIT requires the copyright and license notice to ship with every copy.
  File "..\..\LICENSE"
  WriteUninstaller "$INSTDIR\uninstall.exe"

  CreateDirectory "$SMPROGRAMS\YaMD"
  CreateShortcut "$SMPROGRAMS\YaMD\YaMD.lnk" "$INSTDIR\yamd.exe" "" "$INSTDIR\yamd.exe" 0
  CreateShortcut "$DESKTOP\YaMD.lnk" "$INSTDIR\yamd.exe" "" "$INSTDIR\yamd.exe" 0

  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\YaMD" "DisplayName" "YaMD"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\YaMD" "DisplayVersion" "${YAMD_VERSION}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\YaMD" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\YaMD" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\YaMD" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
SectionEnd

Section "Markdown file association and Explorer New menu (HKCU)" SEC_ASSOC
  SetShellVarContext current
  WriteRegStr HKCU "Software\Classes\YaMD.Document" "" "Markdown File"
  WriteRegStr HKCU "Software\Classes\YaMD.Document\DefaultIcon" "" "$INSTDIR\yamd.exe,0"
  WriteRegStr HKCU "Software\Classes\YaMD.Document\shell\open\command" "" '"$INSTDIR\yamd.exe" "%1"'
  WriteRegStr HKCU "Software\Classes\YaMD.Document\shell\edit\command" "" '"$INSTDIR\yamd.exe" "%1"'
  WriteRegStr HKCU "Software\Classes\.md" "YaMD.Assoc" "YaMD.Document"
  ReadRegStr $0 HKCU "Software\Classes\.md" ""
  ${If} $0 == ""
    WriteRegStr HKCU "Software\Classes\.md" "" "YaMD.Document"
  ${EndIf}
  WriteRegStr HKCU "Software\Classes\.md\ShellNew" "NullFile" ""
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\App Paths\yamd.exe" "" "$INSTDIR\yamd.exe"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\App Paths\yamd.exe" "Path" "$INSTDIR"
SectionEnd

Section "Uninstall"
  SetShellVarContext current
  Delete "$INSTDIR\yamd.exe"
  Delete "$INSTDIR\LICENSE"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\YaMD\YaMD.lnk"
  RMDir "$SMPROGRAMS\YaMD"
  Delete "$DESKTOP\YaMD.lnk"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\YaMD"
  DeleteRegKey HKCU "Software\Classes\YaMD.Document"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\App Paths\yamd.exe"
  ReadRegStr $0 HKCU "Software\Classes\.md" ""
  ${If} $0 == "YaMD.Document"
    DeleteRegValue HKCU "Software\Classes\.md" ""
  ${EndIf}
  DeleteRegKey HKCU "Software\Classes\.md\ShellNew"
SectionEnd
