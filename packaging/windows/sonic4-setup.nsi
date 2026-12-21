; Per-user NSIS installer for Sonic 4 Recompiled Beta.
; User data in %LOCALAPPDATA%\Sonic4Recomp is never installed or removed.

Unicode true
RequestExecutionLevel user
SetCompressor /SOLID lzma

!ifndef VERSION
  !define VERSION "0.9.0-beta.1"
!endif
!ifndef STAGE
  !define STAGE "..\..\build\windows-pack\portable"
!endif
!ifndef OUTFILE
  !define OUTFILE "..\..\build\dist\Sonic4-Recompiled-Windows-x64-Setup-v${VERSION}.exe"
!endif

Name "Sonic 4 Recompiled"
OutFile "${OUTFILE}"
InstallDir "$LOCALAPPDATA\Programs\Sonic4Recomp"
InstallDirRegKey HKCU "Software\Sonic4Recomp" "InstallDir"
BrandingText "Sonic 4 Recompiled Beta ${VERSION}"

!include "MUI2.nsh"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\Sonic4RecompLauncher.exe"
!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "PortugueseBR"

Section "Install"
  SetOutPath "$INSTDIR"
  File /r "${STAGE}\*.*"
  FileOpen $0 "$INSTDIR\install-kind.json" w
  FileWrite $0 '{"kind":"windows-installed","version":"${VERSION}"}'
  FileClose $0

  CreateDirectory "$SMPROGRAMS\Sonic 4 Recompiled"
  CreateShortCut "$SMPROGRAMS\Sonic 4 Recompiled\Sonic 4 Recompiled.lnk" "$INSTDIR\Sonic4RecompLauncher.exe"
  CreateShortCut "$SMPROGRAMS\Sonic 4 Recompiled\Uninstall.lnk" "$INSTDIR\Uninstall.exe"
  CreateShortCut "$DESKTOP\Sonic 4 Recompiled.lnk" "$INSTDIR\Sonic4RecompLauncher.exe"

  WriteUninstaller "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "Software\Sonic4Recomp" "InstallDir" "$INSTDIR"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sonic4Recomp" "DisplayName" "Sonic 4 Recompiled Beta"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sonic4Recomp" "DisplayVersion" "${VERSION}"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sonic4Recomp" "Publisher" "Sonic 4 Recomp contributors"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sonic4Recomp" "UninstallString" "$INSTDIR\Uninstall.exe"
  WriteRegStr HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sonic4Recomp" "InstallLocation" "$INSTDIR"
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sonic4Recomp" "NoModify" 1
  WriteRegDWORD HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sonic4Recomp" "NoRepair" 1
SectionEnd

Section "Uninstall"
  Delete "$DESKTOP\Sonic 4 Recompiled.lnk"
  Delete "$SMPROGRAMS\Sonic 4 Recompiled\Sonic 4 Recompiled.lnk"
  Delete "$SMPROGRAMS\Sonic 4 Recompiled\Uninstall.lnk"
  RMDir "$SMPROGRAMS\Sonic 4 Recompiled"
  RMDir /r "$INSTDIR"
  DeleteRegKey HKCU "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sonic4Recomp"
  DeleteRegKey HKCU "Software\Sonic4Recomp"
  ; Intentionally leave %LOCALAPPDATA%\Sonic4Recomp (saves, config, library, cache).
SectionEnd
