; Freelight installer (per user, no administrator rights needed).
; Build from the repository root:  makensis -NOCD installer/freelight.nsi

Unicode true
Target amd64-unicode
!include "MUI2.nsh"

!define APPNAME "Freelight"
!define VERSION "1.0.0"
!define UNINSTKEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Freelight"
!define RUNKEY "Software\Microsoft\Windows\CurrentVersion\Run"

Name "${APPNAME}"
OutFile "dist\Freelight-Setup.exe"
InstallDir "$LOCALAPPDATA\Programs\Freelight"
RequestExecutionLevel user
SetCompressor /SOLID lzma
BrandingText "Freelight ${VERSION}"

VIProductVersion "1.0.0.0"
VIAddVersionKey "ProductName" "Freelight"
VIAddVersionKey "FileDescription" "Freelight setup"
VIAddVersionKey "FileVersion" "${VERSION}"
VIAddVersionKey "ProductVersion" "${VERSION}"
VIAddVersionKey "LegalCopyright" "(c) 2026 naturian and contributors, MIT License"

!define MUI_ICON "res\freelight.ico"
!define MUI_UNICON "res\freelight.ico"
!define MUI_ABORTWARNING
!define MUI_WELCOMEPAGE_TITLE "Install Freelight"
!define MUI_WELCOMEPAGE_TEXT "Smooth spotlight, magnifier, laser and drawing effects for the Logitech Spotlight 2 - without Logi Options+.$\r$\n$\r$\nIf Logi Options+ is installed, quit it (or uninstall it) so the two apps do not fight over the remote.$\r$\n$\r$\nClick Next to continue."
!define MUI_FINISHPAGE_RUN "$INSTDIR\Freelight.exe"
!define MUI_FINISHPAGE_RUN_TEXT "Start Freelight now"
!define MUI_FINISHPAGE_TEXT "Freelight lives in the notification area (next to the clock).$\r$\n$\r$\nHold the highlight button lightly for the spotlight, press harder for the laser dot. Click the tray icon for settings."

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"

Section "Freelight" SecMain
  SectionIn RO
  ; Close a running copy so the file can be replaced.
  IfFileExists "$INSTDIR\Freelight.exe" 0 +2
    ExecWait '"$INSTDIR\Freelight.exe" --quit'
  SetOutPath "$INSTDIR"
  File "dist\Freelight.exe"
  WriteUninstaller "$INSTDIR\Uninstall.exe"

  CreateShortcut "$SMPROGRAMS\Freelight.lnk" "$INSTDIR\Freelight.exe"
  CreateShortcut "$SMPROGRAMS\Freelight diagnostics.lnk" "$INSTDIR\Freelight.exe" "--diagnostics" "$INSTDIR\Freelight.exe" 0

  WriteRegStr HKCU "${UNINSTKEY}" "DisplayName" "Freelight"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "${UNINSTKEY}" "Publisher" "naturian"
  WriteRegStr HKCU "${UNINSTKEY}" "DisplayIcon" "$INSTDIR\Freelight.exe"
  WriteRegStr HKCU "${UNINSTKEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKCU "${UNINSTKEY}" "UninstallString" '"$INSTDIR\Uninstall.exe"'
  WriteRegStr HKCU "${UNINSTKEY}" "QuietUninstallString" '"$INSTDIR\Uninstall.exe" /S'
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoModify" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "NoRepair" 1
  WriteRegDWORD HKCU "${UNINSTKEY}" "EstimatedSize" 700
SectionEnd

Section "Start with Windows" SecAutostart
  WriteRegStr HKCU "${RUNKEY}" "Freelight" '"$INSTDIR\Freelight.exe" --background'
SectionEnd

Section /o "Desktop shortcut" SecDesktop
  CreateShortcut "$DESKTOP\Freelight.lnk" "$INSTDIR\Freelight.exe"
SectionEnd

LangString DESC_Main ${LANG_ENGLISH} "The Freelight app (about 0.6 MB)."
LangString DESC_Auto ${LANG_ENGLISH} "Start Freelight quietly in the tray when you sign in."
LangString DESC_Desk ${LANG_ENGLISH} "Put a Freelight shortcut on the desktop."
!insertmacro MUI_FUNCTION_DESCRIPTION_BEGIN
  !insertmacro MUI_DESCRIPTION_TEXT ${SecMain} $(DESC_Main)
  !insertmacro MUI_DESCRIPTION_TEXT ${SecAutostart} $(DESC_Auto)
  !insertmacro MUI_DESCRIPTION_TEXT ${SecDesktop} $(DESC_Desk)
!insertmacro MUI_FUNCTION_DESCRIPTION_END

Section "Uninstall"
  ExecWait '"$INSTDIR\Freelight.exe" --quit'
  Delete "$INSTDIR\Freelight.exe"
  Delete "$INSTDIR\Uninstall.exe"
  RMDir "$INSTDIR"
  Delete "$SMPROGRAMS\Freelight.lnk"
  Delete "$SMPROGRAMS\Freelight diagnostics.lnk"
  Delete "$DESKTOP\Freelight.lnk"
  DeleteRegValue HKCU "${RUNKEY}" "Freelight"
  DeleteRegKey HKCU "${UNINSTKEY}"
  ; Settings in %APPDATA%\Freelight are kept so a reinstall remembers them.
SectionEnd
