Unicode true
RequestExecutionLevel user
ManifestSupportedOS all
!include "MUI2.nsh"
!include "WinVer.nsh"
!include "x64.nsh"

!define ARP_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\PaneFerry"
!define RUN_KEY "Software\Microsoft\Windows\CurrentVersion\Run"
!define PRODUCT_NAME "PaneFerry"
Name "${PRODUCT_NAME}"
OutFile "${SETUP_EXE}"
InstallDir "$LOCALAPPDATA\Programs\PaneFerry"
AllowSkipFiles off
VIProductVersion "${APP_VERSION}.0"
VIAddVersionKey /LANG=2052 "ProductName" "${PRODUCT_NAME}"
VIAddVersionKey /LANG=2052 "FileDescription" "${PRODUCT_NAME} 安装程序"
VIAddVersionKey /LANG=2052 "FileVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=2052 "ProductVersion" "${APP_VERSION}"
VIAddVersionKey /LANG=2052 "LegalCopyright" "PaneFerry"

!define MUI_ICON "..\resources\paneferry.ico"
!define MUI_UNICON "..\resources\paneferry.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\PaneFerry.exe"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"

Function .onInit
    ${IfNot} ${AtLeastWin11}
    ${OrIfNot} ${RunningX64}
        MessageBox MB_OK|MB_ICONSTOP "${PRODUCT_NAME} 需要 Windows 11 或更高版本的 64 位系统。" /SD IDOK
        Abort
    ${EndIf}
    SetRegView 64
    ReadRegStr $0 HKCU "${ARP_KEY}" "InstallLocation"
    ${If} $0 != ""
        StrCpy $INSTDIR $0
    ${EndIf}
FunctionEnd

Function CloseInstalledInstance
    retry:
    FindWindow $0 "PaneFerry.Host"
    ${If} $0 == 0
        Return
    ${EndIf}
    System::Call 'user32::GetWindowThreadProcessId(p r0, *i .r1)'
    ; SYNCHRONIZE | PROCESS_QUERY_LIMITED_INFORMATION
    System::Call 'kernel32::OpenProcess(i 0x101000, i 0, i r1) p .r2'
    ${If} $2 == 0
        Return
    ${EndIf}
    System::Call 'kernel32::QueryFullProcessImageNameW(p r2, i 0, w .r3, *i ${NSIS_MAX_STRLEN}) i .r1'
    GetFullPathName $4 "$INSTDIR\PaneFerry.exe"
    StrCpy $5 0
    ${If} $1 != 0
    ${AndIf} $3 == $4
        DetailPrint "正在退出已安装的 ${PRODUCT_NAME}…"
        System::Call 'user32::PostMessageW(p r0, i ${WM_CLOSE}, p 0, p 0)'
        System::Call 'kernel32::WaitForSingleObject(p r2, i 5000) i .r5'
    ${EndIf}
    System::Call 'kernel32::CloseHandle(p r2)'
    ${If} $5 != 0
        MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "${PRODUCT_NAME} 仍在运行。请从托盘退出后点击“重试”。" /SD IDCANCEL IDRETRY retry
        SetErrorLevel 2
        Abort
    ${EndIf}
FunctionEnd

Section "${PRODUCT_NAME}"
    Call CloseInstalledInstance
    ClearErrors
    SetOutPath "$INSTDIR"
    File "/oname=PaneFerry.exe" "${APP_EXE}"
    File "..\resources\使用说明.txt"
    File "..\LICENSE"
    WriteUninstaller "$INSTDIR\Uninstall-PaneFerry.exe"
    CreateShortcut "$SMPROGRAMS\PaneFerry.lnk" "$INSTDIR\PaneFerry.exe"
    WriteRegStr HKCU "${ARP_KEY}" "DisplayName" "${PRODUCT_NAME}"
    WriteRegStr HKCU "${ARP_KEY}" "DisplayVersion" "${APP_VERSION}"
    WriteRegStr HKCU "${ARP_KEY}" "DisplayIcon" "$INSTDIR\PaneFerry.exe"
    WriteRegStr HKCU "${ARP_KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${ARP_KEY}" "UninstallString" '"$INSTDIR\Uninstall-PaneFerry.exe"'
    WriteRegStr HKCU "${ARP_KEY}" "QuietUninstallString" '"$INSTDIR\Uninstall-PaneFerry.exe" /S'
    WriteRegDWORD HKCU "${ARP_KEY}" "NoModify" 1
    WriteRegDWORD HKCU "${ARP_KEY}" "NoRepair" 1
    IfErrors 0 +3
    SetErrorLevel 2
    Abort "安装未完成，请确认安装目录可写后重试。"
SectionEnd

Section "Uninstall"
    SetRegView 64
    retry:
    IfFileExists "$INSTDIR\PaneFerry.exe" 0 removed
    ClearErrors
    Delete "$INSTDIR\PaneFerry.exe"
    IfErrors 0 removed
    MessageBox MB_RETRYCANCEL|MB_ICONEXCLAMATION "无法删除主程序。请从托盘退出 ${PRODUCT_NAME}，再重试。" /SD IDCANCEL IDRETRY retry
    SetErrorLevel 2
    Abort
    removed:
    ReadRegStr $0 HKCU "${RUN_KEY}" "PaneFerry"
    ${If} $0 == '"$INSTDIR\PaneFerry.exe"'
        DeleteRegValue HKCU "${RUN_KEY}" "PaneFerry"
    ${EndIf}
    Delete "$SMPROGRAMS\PaneFerry.lnk"
    DeleteRegKey HKCU "${ARP_KEY}"
    Delete "$INSTDIR\使用说明.txt"
    Delete "$INSTDIR\LICENSE"
    Delete "$INSTDIR\Uninstall-PaneFerry.exe"
    RMDir "$INSTDIR"
SectionEnd
