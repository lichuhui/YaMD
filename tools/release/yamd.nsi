; YaMD Windows installer (NSIS 3.x, per-user install, no admin rights).
; Build with: makensis /INPUTCHARSET UTF8 tools\release\yamd.nsi
; Inputs come from out/release/staging (yamd.exe, vcruntime140.dll, README.md,
; THIRD_PARTY.md, LICENSE); the installer is written next to the staging
; directory.
; YaMD does not register a .md file association here: the product registers
; file associations only when the user explicitly turns that on.

Unicode true
!include "MUI2.nsh"
!include "FileFunc.nsh"

!define APP_NAME "YaMD"
!define APP_VERSION "0.3.23"
!define APP_PUBLISHER "lichuhui"
!define APP_EXE "yamd.exe"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\YaMD"
!define STAGING "..\..\out\release\staging"
!define OUTDIR "..\..\out\release"

Name "${APP_NAME} ${APP_VERSION}"
OutFile "${OUTDIR}\YaMD-${APP_VERSION}-win64-setup.exe"
InstallDir "$LOCALAPPDATA\Programs\${APP_NAME}"
InstallDirRegKey HKCU "Software\${APP_NAME}" "InstallDir"
RequestExecutionLevel user
SetCompressor /SOLID lzma

; Ask the shell to drop cached icons for an installed item (executable or
; shortcut). An in-place upgrade reuses the same path, so without this
; Explorer keeps drawing the previous logo until it is restarted.
!macro SHELL_REFRESH_ITEM PATH
    System::Call 'shell32::SHChangeNotify(i 0x00002000, i 0x0005, w "${PATH}", p 0)' ; SHCNE_UPDATEITEM | SHCNF_PATHW
!macroend
!macro SHELL_REFRESH_ALL
    System::Call 'shell32::SHChangeNotify(i 0x08000000, i 0x0, p 0, p 0)' ; SHCNE_ASSOCCHANGED | SHCNF_IDLIST
!macroend

!define MUI_ABORTWARNING
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\${APP_EXE}"
!define MUI_FINISHPAGE_RUN_TEXT "运行 ${APP_NAME}"
!insertmacro MUI_PAGE_FINISH

!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

!insertmacro MUI_LANGUAGE "SimpChinese"
!insertmacro MUI_LANGUAGE "English"

LangString SEC_MAIN_TEXT ${LANG_SIMPCHINESE} "YaMD 主程序"
LangString SEC_MAIN_TEXT ${LANG_ENGLISH} "YaMD program"
LangString DESC_MAIN ${LANG_SIMPCHINESE} "安装 YaMD 可执行文件、运行库与文档。"
LangString DESC_MAIN ${LANG_ENGLISH} "Installs the YaMD executable, runtime and documentation."
LangString SEC_DESKTOP_TEXT ${LANG_SIMPCHINESE} "桌面快捷方式"
LangString SEC_DESKTOP_TEXT ${LANG_ENGLISH} "Desktop shortcut"
LangString DESC_DESKTOP ${LANG_SIMPCHINESE} "在桌面创建 YaMD 快捷方式。"
LangString DESC_DESKTOP ${LANG_ENGLISH} "Creates a YaMD shortcut on the desktop."
LangString UNINSTALL_LINK ${LANG_SIMPCHINESE} "卸载 YaMD"
LangString UNINSTALL_LINK ${LANG_ENGLISH} "Uninstall YaMD"

Section "$(SEC_MAIN_TEXT)" SEC_MAIN
    SectionIn RO
    SetOutPath "$INSTDIR"
    File "${STAGING}\${APP_EXE}"
    File "${STAGING}\vcruntime140.dll"
    File "${STAGING}\README.md"
    File "${STAGING}\THIRD_PARTY.md"
    File "${STAGING}\LICENSE"

    WriteUninstaller "$INSTDIR\Uninstall.exe"
    WriteRegStr HKCU "Software\${APP_NAME}" "InstallDir" "$INSTDIR"

    WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "${APP_NAME}"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "Publisher" "${APP_PUBLISHER}"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\${APP_EXE}"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
    WriteRegStr HKCU "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
    WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
    WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1
    ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
    WriteRegDWORD HKCU "${UNINSTALL_KEY}" "EstimatedSize" "$0"

    CreateDirectory "$SMPROGRAMS\${APP_NAME}"
    CreateShortcut "$SMPROGRAMS\${APP_NAME}\${APP_NAME}.lnk" "$INSTDIR\${APP_EXE}"
    CreateShortcut "$SMPROGRAMS\${APP_NAME}\$(UNINSTALL_LINK).lnk" "$INSTDIR\Uninstall.exe"
    !insertmacro SHELL_REFRESH_ITEM "$INSTDIR\${APP_EXE}"
    !insertmacro SHELL_REFRESH_ITEM "$SMPROGRAMS\${APP_NAME}\${APP_NAME}.lnk"
    !insertmacro SHELL_REFRESH_ALL
SectionEnd

Section /o "$(SEC_DESKTOP_TEXT)" SEC_DESKTOP
    CreateShortcut "$DESKTOP\${APP_NAME}.lnk" "$INSTDIR\${APP_EXE}"
    !insertmacro SHELL_REFRESH_ITEM "$DESKTOP\${APP_NAME}.lnk"
    !insertmacro SHELL_REFRESH_ALL
SectionEnd

!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
    !insertmacro MUI_DESCRIPTION_TEXT ${SEC_MAIN} $(DESC_MAIN)
    !insertmacro MUI_DESCRIPTION_TEXT ${SEC_DESKTOP} $(DESC_DESKTOP)
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
    Delete "$INSTDIR\${APP_EXE}"
    Delete "$INSTDIR\vcruntime140.dll"
    Delete "$INSTDIR\README.md"
    Delete "$INSTDIR\THIRD_PARTY.md"
    Delete "$INSTDIR\LICENSE"
    Delete "$INSTDIR\Uninstall.exe"
    RMDir "$INSTDIR"

    Delete "$SMPROGRAMS\${APP_NAME}\${APP_NAME}.lnk"
    Delete "$SMPROGRAMS\${APP_NAME}\$(UNINSTALL_LINK).lnk"
    RMDir "$SMPROGRAMS\${APP_NAME}"
    Delete "$DESKTOP\${APP_NAME}.lnk"

    DeleteRegKey HKCU "${UNINSTALL_KEY}"
    DeleteRegKey HKCU "Software\${APP_NAME}"
    !insertmacro SHELL_REFRESH_ALL
SectionEnd
