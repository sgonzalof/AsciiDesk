; Installer for AsciiDesk, for the current user and without administrator rights.
; Built by package.sh: makensis -DVERSION=1.0.0 -DOUTPUT=... asciidesk.nsi

Unicode true
!include MUI2.nsh
!include Sections.nsh
!include WinVer.nsh
!include x64.nsh

!define RUN_KEY "Software\Microsoft\Windows\CurrentVersion\Run"
!define UNINSTALL_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\AsciiDesk"

Name "AsciiDesk"
OutFile "${OUTPUT}"
RequestExecutionLevel user
InstallDir "$LOCALAPPDATA\Programs\AsciiDesk"
InstallDirRegKey HKCU "${UNINSTALL_KEY}" "InstallLocation"
SetCompressor /SOLID lzma
BrandingText "AsciiDesk ${VERSION}"

VIProductVersion "${VERSION}.0"
VIAddVersionKey "ProductName" "AsciiDesk"
VIAddVersionKey "FileDescription" "AsciiDesk installer"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "MIT License"

!define MUI_ICON "..\src\asciidesk.ico"
!define MUI_UNICON "..\src\asciidesk.ico"
!define MUI_FINISHPAGE_RUN "$INSTDIR\asciidesk.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Open AsciiDesk"
!define MUI_COMPONENTSPAGE_NODESC

!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

; Asks a running AsciiDesk to quit and waits for it, so that its files can be replaced
!macro QUIT_ASCIIDESK
  StrCpy $1 0
  ${Do}
    FindWindow $0 "AsciiDeskControl"
    ${If} $0 == 0
      ${ExitDo}
    ${EndIf}
    ${If} $1 == 0
      SendMessage $0 0x0111 5 0 /TIMEOUT=3000 ; WM_COMMAND, "Quit" in the menu
    ${EndIf}
    IntOp $1 $1 + 1
    Sleep 100
  ${LoopUntil} $1 > 50
  Sleep 500
!macroend

Section "AsciiDesk (required)" SectionMain
  SectionIn RO
  !insertmacro QUIT_ASCIIDESK
  SetOutPath "$INSTDIR"
  File "..\build\asciidesk.exe"
  File "/oname=LICENSE.txt" "..\LICENSE"
  SetOverwrite off ; keep the settings when updating
  File "..\src\asciidesk.ini"
  SetOverwrite on
  WriteUninstaller "$INSTDIR\uninstall.exe"
  CreateShortCut "$SMPROGRAMS\AsciiDesk.lnk" "$INSTDIR\asciidesk.exe"

  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayName" "AsciiDesk"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "DisplayIcon" "$INSTDIR\asciidesk.exe"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "Publisher" "sgonzalof"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "URLInfoAbout" "https://github.com/sgonzalof/AsciiDesk"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTALL_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKCU "${UNINSTALL_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "EstimatedSize" 400
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTALL_KEY}" "NoRepair" 1
SectionEnd

; The same registry value that the program uses for "Start with Windows"
Section "Start with Windows" SectionStartup
  WriteRegStr HKCU "${RUN_KEY}" "AsciiDesk" '"$INSTDIR\asciidesk.exe"'
SectionEnd

Section "-Startup off"
  ${IfNot} ${SectionIsSelected} ${SectionStartup}
    DeleteRegValue HKCU "${RUN_KEY}" "AsciiDesk"
  ${EndIf}
SectionEnd

Function .onInit
  ${IfNot} ${RunningX64}
  ${OrIfNot} ${AtLeastWin10}
    MessageBox MB_ICONSTOP "AsciiDesk needs 64-bit Windows 10 or 11." /SD IDOK
    Abort
  ${EndIf}
  ; When updating, keep what the user chose in the menu
  ReadRegStr $0 HKCU "${UNINSTALL_KEY}" "UninstallString"
  ReadRegStr $1 HKCU "${RUN_KEY}" "AsciiDesk"
  ${If} $0 != ""
  ${AndIf} $1 == ""
    !insertmacro UnselectSection ${SectionStartup}
  ${EndIf}
FunctionEnd

Section "Uninstall"
  !insertmacro QUIT_ASCIIDESK
  DeleteRegValue HKCU "${RUN_KEY}" "AsciiDesk"
  DeleteRegKey HKCU "${UNINSTALL_KEY}"
  DeleteRegKey HKCU "Software\AsciiDesk"
  Delete "$SMPROGRAMS\AsciiDesk.lnk"
  Delete "$INSTDIR\asciidesk.exe"
  Delete "$INSTDIR\LICENSE.txt"
  Delete "$INSTDIR\uninstall.exe"
  ${If} ${FileExists} "$INSTDIR\asciidesk.ini"
    MessageBox MB_YESNO|MB_ICONQUESTION "Delete your settings (asciidesk.ini) too?" /SD IDNO IDNO keep
    Delete "$INSTDIR\asciidesk.ini"
    keep:
  ${EndIf}
  RMDir "$INSTDIR" ; only if it is empty
SectionEnd
