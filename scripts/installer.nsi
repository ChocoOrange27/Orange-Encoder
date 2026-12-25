# SPDX-License-Identifier: GPL-3.0-only
# Generated payload manifests are supplied by package.py.
Unicode true
Target amd64-unicode
RequestExecutionLevel user
ManifestDPIAware true
SetCompressor /SOLID lzma
SetCompressorDictSize 32
CRCCheck on
AllowSkipFiles off

!include "MUI2.nsh"
!include "LogicLib.nsh"
!define PRODUCT "Orange Encoder"
!define KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\OrangeEncoder"
!define LINK "$SMPROGRAMS\Orange Encoder.lnk"
!define REMOVE "Uninstall Orange Encoder.exe"
!define REPO "https://github.com/ChocoOrange27/Orange-Encoder"
Name "${PRODUCT}"
OutFile "${DEST}"
InstallDir "$LOCALAPPDATA\Programs\Orange Encoder"
InstallDirRegKey HKCU "${KEY}" "InstallLocation"
BrandingText "Orange Encoder   v${VERSION}"
VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "${PRODUCT}"
VIAddVersionKey "FileDescription" "Orange Encoder 安装程序"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "FileVersion" "${VERSION}.0"
VIAddVersionKey "LegalCopyright" "Orange Encoder contributors · GPL-3.0-only"
!define MUI_ICON "${ICON}"
!define MUI_UNICON "${ICON}"
!define MUI_ABORTWARNING
!define MUI_DIRECTORYPAGE_TEXT_TOP "将为当前用户安装 Orange Encoder 和内置的 FFmpeg，并在开始菜单中添加快捷方式。请选择一个空目录，或使用原安装目录进行更新。"
!define MUI_PAGE_CUSTOMFUNCTION_LEAVE CheckTarget
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!define MUI_FINISHPAGE_RUN "$INSTDIR\OrangeEncoder.exe"
!define MUI_FINISHPAGE_RUN_TEXT "启动 Orange Encoder"
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "SimpChinese"

Function .onInit
    SetRegView 64
    SetShellVarContext current
FunctionEnd

# Never treat an arbitrary existing folder as a previous installation.
Function CheckTarget
    ReadRegStr $0 HKCU "${KEY}" "InstallLocation"
    ${If} $0 != ""
    ${AndIf} ${FileExists} "$0\${REMOVE}"
        ${If} $0 != $INSTDIR
            MessageBox MB_ICONEXCLAMATION|MB_OK "请更新原安装目录，或先卸载旧版后再更改安装位置。" /SD IDOK
            Abort
        ${EndIf}
        Return
    ${EndIf}
    ${If} ${FileExists} "${LINK}"
        MessageBox MB_ICONEXCLAMATION|MB_OK "开始菜单中已有同名快捷方式，请先将它改名。" /SD IDOK
        Abort
    ${EndIf}
    FindFirst $1 $2 "$INSTDIR\*"
    ${DoWhile} $2 != ""
        ${If} $2 != "."
        ${AndIf} $2 != ".."
            FindClose $1
            MessageBox MB_ICONEXCLAMATION|MB_OK "此目录已有其他文件，请另选空目录。" /SD IDOK
            Abort
        ${EndIf}
        FindNext $1 $2
    ${Loop}
    FindClose $1
    ClearErrors
FunctionEnd

Section "Orange Encoder"
    Call CheckTarget
    SetOverwrite on
    !include "${MANIFEST}\install.nsh"
    SetOutPath "$INSTDIR"
    WriteUninstaller "$INSTDIR\${REMOVE}"
    CreateShortcut "${LINK}" "$INSTDIR\OrangeEncoder.exe"
    WriteRegStr HKCU "${KEY}" "DisplayName" "${PRODUCT}"
    WriteRegStr HKCU "${KEY}" "DisplayVersion" "${VERSION}"
    WriteRegStr HKCU "${KEY}" "Publisher" "Orange Encoder"
    WriteRegStr HKCU "${KEY}" "URLInfoAbout" "${REPO}"
    WriteRegStr HKCU "${KEY}" "InstallLocation" "$INSTDIR"
    WriteRegStr HKCU "${KEY}" "DisplayIcon" "$INSTDIR\OrangeEncoder.exe"
    WriteRegStr HKCU "${KEY}" "UninstallString" '"$INSTDIR\${REMOVE}"'
    WriteRegStr HKCU "${KEY}" "QuietUninstallString" '"$INSTDIR\${REMOVE}" /S'
    WriteRegDWORD HKCU "${KEY}" "EstimatedSize" ${KIB}
    WriteRegDWORD HKCU "${KEY}" "NoModify" 1
    WriteRegDWORD HKCU "${KEY}" "NoRepair" 1
SectionEnd

Section "Uninstall"
    SetRegView 64
    SetShellVarContext current
    ReadRegStr $0 HKCU "${KEY}" "InstallLocation"
    ${If} $0 != $INSTDIR
        MessageBox MB_ICONSTOP|MB_OK "安装目录与登记路径不符，已停止卸载。" /SD IDOK
        Abort
    ${EndIf}
    ClearErrors
    Delete "$INSTDIR\OrangeEncoder.exe"
    ${If} ${Errors}
        MessageBox MB_ICONSTOP|MB_OK "请关闭 Orange Encoder 后重试。" /SD IDOK
        Abort
    ${EndIf}
    # Remove only explicitly packaged files. Non-empty folders are retained.
    !include "${MANIFEST}\uninstall.nsh"
    Delete "${LINK}"
    DeleteRegKey HKCU "${KEY}"
    Delete "$INSTDIR\${REMOVE}"
    RMDir "$INSTDIR"
SectionEnd
