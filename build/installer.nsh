; Game discs and ROMs are the player's own files: installing, updating or uninstalling the launcher never deletes one.
;
; electron-builder's uninstaller removes the whole folder the launcher is installed in (RMDir /r $INSTDIR), and every
; update runs the installed version's uninstaller before it puts the new version in place. So a disc or ROM a player
; kept in that folder, beside the launcher's .exe, was deleted by each update. Now:
;  - Setup sets the installed version's discs and ROMs aside, in a folder beside it, before that version's
;    uninstaller runs (an uninstaller from before this one removes everything), and puts them back once the new
;    version is in, or when the uninstaller fails.
;  - The uninstaller does the same around its own removal, so uninstalling leaves the discs and ROMs where they were.
; A disc or ROM that can't be set aside (the game has it open) stops Setup or the uninstaller before anything is
; removed. The extensions are src/keep-roms.js's. electron-builder includes this file from build/ by itself.

!include "LogicLib.nsh"

; Defining customCheckAppRunning (below) replaces electron-builder's check that the launcher isn't running, which is
; kept: electron-builder includes these only when the macro is its own.
!include "getProcessInfo.nsh"
Var pid

!ifdef BUILD_UNINSTALLER
  !define KEEP_ROMS "un."
!else
  !define KEEP_ROMS ""
!endif

Var keepRomsFrom     ; the folder the discs and ROMs are in
Var keepRomsAside    ; the folder beside it they're set aside in
Var keepRomsFailed   ; a disc or ROM that couldn't be set aside, or ""

; The name on the stack: 1 for a disc or ROM (by its extension), else 0.
!macro KEEP_ROMS_IS_ROM
  Exch $0
  Push $1
  Push $2
  StrLen $1 $0
  findDot:
    IntOp $1 $1 - 1
    ${If} $1 < 0
      StrCpy $0 0
      Goto done
    ${EndIf}
    StrCpy $2 $0 1 $1
    StrCmp $2 "." 0 findDot
  StrCpy $2 $0 "" $1
  StrCpy $0 0
  ; LogicLib's == ignores case.
  ${If} $2 == ".iso"
  ${OrIf} $2 == ".gcm"
  ${OrIf} $2 == ".ciso"
  ${OrIf} $2 == ".gcz"
  ${OrIf} $2 == ".rvz"
  ${OrIf} $2 == ".wbfs"
  ${OrIf} $2 == ".wia"
  ${OrIf} $2 == ".tgc"
  ${OrIf} $2 == ".nkit"
  ${OrIf} $2 == ".gba"
  ${OrIf} $2 == ".agb"
  ${OrIf} $2 == ".gb"
  ${OrIf} $2 == ".gbc"
  ${OrIf} $2 == ".sgb"
  ${OrIf} $2 == ".nds"
  ${OrIf} $2 == ".dsi"
  ${OrIf} $2 == ".srl"
  ${OrIf} $2 == ".3ds"
  ${OrIf} $2 == ".cci"
  ${OrIf} $2 == ".cia"
  ${OrIf} $2 == ".cxi"
  ${OrIf} $2 == ".cfa"
    StrCpy $0 1
  ${EndIf}
  done:
  Pop $2
  Pop $1
  Exch $0
!macroend

; Whether the path on the stack is a folder to go into: 1, or 0 for a file or a link (a junction is removed by
; the uninstaller, never followed, so what it points at is no part of the installation).
!macro KEEP_ROMS_IS_FOLDER
  Exch $0
  Push $1
  System::Call 'kernel32::GetFileAttributesW(w r0) i .r1'
  ${If} $1 = -1
    StrCpy $0 0
  ${Else}
    IntOp $0 $1 & 0x10
    IntOp $1 $1 & 0x400
    ${If} $0 <> 0
    ${AndIf} $1 = 0
      StrCpy $0 1
    ${Else}
      StrCpy $0 0
    ${EndIf}
  ${EndIf}
  Pop $1
  Exch $0
!macroend

; Moves each disc and ROM in $keepRomsFrom<relative folder on the stack> to the same place in $keepRomsAside.
; One that can't be moved is left, named in $keepRomsFailed.
!macro KEEP_ROMS_SET_ASIDE
  Exch $R0
  Push $R1
  Push $R2
  Push $R3
  FindFirst $R1 $R2 "$keepRomsFrom$R0\*.*"
  loop:
    StrCmp $R2 "" break
    StrCmp $R2 "." next
    StrCmp $R2 ".." next
    Push "$keepRomsFrom$R0\$R2"
    Call ${KEEP_ROMS}keepRomsIsFolder
    Pop $R3
    ${If} $R3 = 1
      Push "$R0\$R2"
      Call ${KEEP_ROMS}keepRomsSetAside
    ${ElseIf} ${FileExists} "$keepRomsFrom$R0\$R2"
      Push $R2
      Call ${KEEP_ROMS}keepRomsIsRom
      Pop $R3
      ${If} $R3 = 1
        CreateDirectory "$keepRomsAside$R0"
        ClearErrors
        Rename "$keepRomsFrom$R0\$R2" "$keepRomsAside$R0\$R2"
        ${If} ${Errors}
          StrCpy $keepRomsFailed "$keepRomsFrom$R0\$R2"
        ${Else}
          DetailPrint "Keeping $keepRomsFrom$R0\$R2"
        ${EndIf}
      ${EndIf}
    ${EndIf}
    next:
    FindNext $R1 $R2
    Goto loop
  break:
  FindClose $R1
  Pop $R3
  Pop $R2
  Pop $R1
  Pop $R0
!macroend

; Moves everything in $keepRomsAside<relative folder on the stack> back to the same place in $keepRomsFrom, then
; removes the folders it emptied. A file whose place is taken stays where it was set aside: nothing is deleted.
!macro KEEP_ROMS_PUT_BACK
  Exch $R0
  Push $R1
  Push $R2
  Push $R3
  FindFirst $R1 $R2 "$keepRomsAside$R0\*.*"
  loop:
    StrCmp $R2 "" break
    StrCmp $R2 "." next
    StrCmp $R2 ".." next
    Push "$keepRomsAside$R0\$R2"
    Call ${KEEP_ROMS}keepRomsIsFolder
    Pop $R3
    ${If} $R3 = 1
      CreateDirectory "$keepRomsFrom$R0\$R2"
      Push "$R0\$R2"
      Call ${KEEP_ROMS}keepRomsPutBack
    ${ElseIf} ${FileExists} "$keepRomsFrom$R0\$R2"
      DetailPrint "Left $keepRomsAside$R0\$R2 where it is: $keepRomsFrom$R0\$R2 is there"
    ${Else}
      CreateDirectory "$keepRomsFrom$R0"
      ClearErrors
      Rename "$keepRomsAside$R0\$R2" "$keepRomsFrom$R0\$R2"
    ${EndIf}
    next:
    FindNext $R1 $R2
    Goto loop
  break:
  FindClose $R1
  ; Only an empty folder: what couldn't go back stays.
  RMDir "$keepRomsAside$R0"
  Pop $R3
  Pop $R2
  Pop $R1
  Pop $R0
!macroend

; The folder on the stack, without a trailing \, into $keepRomsFrom, with $keepRomsAside beside it.
!macro KEEP_ROMS_FOLDERS
  Exch $0
  Push $1
  StrCpy $1 $0 1 -1
  ${If} $1 == "\"
    StrCpy $0 $0 -1
  ${EndIf}
  StrCpy $keepRomsFrom $0
  StrCpy $keepRomsAside "$0-kept-game-files"
  Pop $1
  Pop $0
!macroend

; Sets the discs and ROMs of the folder on the stack aside, after putting back any an earlier Setup or uninstaller
; left set aside (it stopped partway). Leaves 1 on the stack when all are aside, or 0 with all put back and the one
; that couldn't move in $keepRomsFailed.
!macro KEEP_ROMS_FOLDER_ASIDE
  Call ${KEEP_ROMS}keepRomsFolders
  StrCpy $keepRomsFailed ""
  Push $0
  StrLen $0 $keepRomsFrom
  ; Nothing to do without the folder, or for a drive's root (C:), which has nowhere beside it.
  ${If} $0 > 3
  ${AndIf} ${FileExists} "$keepRomsFrom\*.*"
    ${If} ${FileExists} "$keepRomsAside\*.*"
      Push ""
      Call ${KEEP_ROMS}keepRomsPutBack
    ${EndIf}
    Push ""
    Call ${KEEP_ROMS}keepRomsSetAside
    ${If} $keepRomsFailed != ""
      Push ""
      Call ${KEEP_ROMS}keepRomsPutBack
    ${EndIf}
  ${EndIf}
  ${If} $keepRomsFailed != ""
    StrCpy $0 0
  ${Else}
    StrCpy $0 1
  ${EndIf}
  Exch $0
!macroend

!macro KEEP_ROMS_FOLDER_BACK
  Call ${KEEP_ROMS}keepRomsFolders
  Push $0
  StrLen $0 $keepRomsFrom
  ${If} $0 > 3
  ${AndIf} ${FileExists} "$keepRomsAside\*.*"
    Push ""
    Call ${KEEP_ROMS}keepRomsPutBack
  ${EndIf}
  Pop $0
!macroend

Function ${KEEP_ROMS}keepRomsIsRom
  !insertmacro KEEP_ROMS_IS_ROM
FunctionEnd

Function ${KEEP_ROMS}keepRomsIsFolder
  !insertmacro KEEP_ROMS_IS_FOLDER
FunctionEnd

Function ${KEEP_ROMS}keepRomsSetAside
  !insertmacro KEEP_ROMS_SET_ASIDE
FunctionEnd

Function ${KEEP_ROMS}keepRomsPutBack
  !insertmacro KEEP_ROMS_PUT_BACK
FunctionEnd

Function ${KEEP_ROMS}keepRomsFolders
  !insertmacro KEEP_ROMS_FOLDERS
FunctionEnd

Function ${KEEP_ROMS}keepRomsFolderAside
  !insertmacro KEEP_ROMS_FOLDER_ASIDE
FunctionEnd

Function ${KEEP_ROMS}keepRomsFolderBack
  !insertmacro KEEP_ROMS_FOLDER_BACK
FunctionEnd

!ifndef BUILD_UNINSTALLER
  ; electron-builder's own (multiUser.nsh), defined there after this file is read.
  !define /ifndef INSTALL_REGISTRY_KEY "Software\${APP_GUID}"

  ; The folders set aside, to put back: where the installed version is, for everyone and for this user (Setup runs
  ; the uninstaller of each, and it removes its folder), each once. $keepRomsAsideDone is 1 once they're aside.
  Var keepRomsInstalled
  Var keepRomsInstalledUser
  Var keepLegacyLauncher
  Var keepRomsAsideDone
  Var keepRomsForEveryone   ; 1 when Setup installs for everyone, and runs the uninstaller of an install for everyone

  ; From the registry itself rather than SHELL_CONTEXT: Setup can set them aside before it has chosen (customInit).
  ; An install for everyone only when this is one: a Setup for one user can't move files there, nor removes them.
  Function keepRomsReadInstalled
    StrCpy $keepRomsInstalled ""
    ${If} $keepRomsForEveryone == 1
      ReadRegStr $keepRomsInstalled HKEY_LOCAL_MACHINE "${INSTALL_REGISTRY_KEY}" InstallLocation
    ${EndIf}
    ReadRegStr $keepRomsInstalledUser HKEY_CURRENT_USER "${INSTALL_REGISTRY_KEY}" InstallLocation
    ${If} $keepRomsInstalledUser == $keepRomsInstalled
      StrCpy $keepRomsInstalledUser ""
    ${EndIf}
  FunctionEnd

  ; One folder's discs and ROMs aside, or Setup stops before anything is removed.
  !macro KEEP_ROMS_ASIDE_OR_QUIT FOLDER
    ${If} ${FOLDER} != ""
      Push ${FOLDER}
      Call keepRomsFolderAside
      Pop $0
      ${If} $0 = 0
        Call keepRomsAllBack
        MessageBox MB_OK|MB_ICONEXCLAMATION "Setup can't update the launcher without moving $keepRomsFailed, and couldn't move it. Close the game and any program using it, then run Setup again." /SD IDOK
        SetErrorLevel 2
        Quit
      ${EndIf}
    ${EndIf}
  !macroend

  Function keepRomsAllAside
    ${If} $keepRomsAsideDone == 1
      Return
    ${EndIf}
    Push $0
    Call keepRomsReadInstalled
    ; Remember shortcuts to the old executable before the uninstaller removes it.
    ${If} $keepRomsInstalledUser != ""
    ${AndIf} ${FileExists} "$keepRomsInstalledUser\Colosseum Launcher.exe"
      StrCpy $keepLegacyLauncher 1
    ${ElseIf} $keepRomsInstalled != ""
    ${AndIf} ${FileExists} "$keepRomsInstalled\Colosseum Launcher.exe"
      StrCpy $keepLegacyLauncher 1
    ${EndIf}
    !insertmacro KEEP_ROMS_ASIDE_OR_QUIT $keepRomsInstalled
    !insertmacro KEEP_ROMS_ASIDE_OR_QUIT $keepRomsInstalledUser
    StrCpy $keepRomsAsideDone 1
    Pop $0
  FunctionEnd

  ; Puts back what keepRomsAllAside set aside (the same folders, whatever $INSTDIR is now).
  Function keepRomsAllBack
    ${If} $keepRomsInstalledUser != ""
      Push $keepRomsInstalledUser
      Call keepRomsFolderBack
    ${EndIf}
    ${If} $keepRomsInstalled != ""
      Push $keepRomsInstalled
      Call keepRomsFolderBack
    ${EndIf}
    StrCpy $keepRomsAsideDone 0
  FunctionEnd

  ; electron-builder's handling of the installed version's uninstaller ending (installUtil.nsh handleUninstallResult),
  ; which this replaces, with the discs and ROMs put back before Setup stops on a failed one.
  !macro KEEP_ROMS_UNINSTALL_RESULT
    ${If} ${Errors}
      DetailPrint `Uninstall was not successful. Not able to launch uninstaller!`
    ${ElseIf} $R0 != 0
      Call keepRomsAllBack
      MessageBox MB_OK|MB_ICONEXCLAMATION "$(uninstallFailed): $R0"
      DetailPrint `Uninstall was not successful. Uninstaller error code: $R0.`
      SetErrorLevel 2
      Quit
    ${EndIf}
  !macroend
  !macro customUnInstallCheck
    !insertmacro KEEP_ROMS_UNINSTALL_RESULT
  !macroend
  !macro customUnInstallCheckCurrentUser
    !insertmacro KEEP_ROMS_UNINSTALL_RESULT
  !macroend
!endif

; Where Setup sets the discs and ROMs aside, just before the installed version's uninstaller runs:
;  - Setup runs customCheckAppRunning there, after its check that the launcher isn't running (kept from
;    electron-builder, which includes it only when the macro is its own). The uninstaller runs it when it starts, and
;    sets them aside itself in customRemoveFiles.
;  - An install for everyone that Setup elevated to (UAC's inner instance) skips that check, so it sets them aside
;    once the folder is chosen and Install pressed (a page with nothing to show), or in .onInit when silent, as
;    nothing comes between that and the install then.
!macro customCheckAppRunning
  !insertmacro IS_POWERSHELL_AVAILABLE
  !insertmacro _CHECK_APP_RUNNING
  !ifndef BUILD_UNINSTALLER
    ${If} $installMode == "all"
      StrCpy $keepRomsForEveryone 1
    ${EndIf}
    Call keepRomsAllAside
  !endif
!macroend

!macro customInit
  ${If} ${UAC_IsInnerInstance}
  ${AndIf} ${Silent}
    StrCpy $keepRomsForEveryone 1
    Call keepRomsAllAside
  ${EndIf}
!macroend

!macro customPageAfterChangeDir
  Page custom keepRomsAsidePage
  Function keepRomsAsidePage
    ${If} ${UAC_IsInnerInstance}
      StrCpy $keepRomsForEveryone 1
      Call keepRomsAllAside
    ${EndIf}
    Abort
  FunctionEnd
!macroend

; After the new version is in place.
!macro customInstall
  Call keepRomsAllBack
  ; Steam and custom shortcuts may still start the old filename. Keep it on
  ; upgrades only. Drives without hard links get a copy of the same executable.
  ${If} $keepLegacyLauncher == 1
    Push $0
    System::Call 'kernel32::CreateHardLinkW(w "$INSTDIR\Colosseum Launcher.exe", w "$appExe", p 0) i .r0'
    ${If} $0 == 0
      System::Call 'kernel32::CopyFileW(w "$appExe", w "$INSTDIR\Colosseum Launcher.exe", i 1) i .r0'
    ${EndIf}
    Pop $0
  ${EndIf}
!macroend

; electron-builder's removal, between setting the discs and ROMs aside and putting them back.
!macro customRemoveFiles
  Push $INSTDIR
  Call un.keepRomsFolderAside
  Pop $R0
  ${If} $R0 = 0
    Abort `Can't uninstall without moving $keepRomsFailed: close the game and any program using it, then try again.`
  ${EndIf}

  ${if} ${isUpdated}
    CreateDirectory "$PLUGINSDIR\old-install"

    Push ""
    Call un.atomicRMDir
    Pop $R0

    ${if} $R0 != 0
      DetailPrint "File is busy, aborting: $R0"

      # Attempt to restore previous directory
      Push ""
      Call un.restoreFiles
      Pop $R0

      Push $INSTDIR
      Call un.keepRomsFolderBack
      Abort `Can't rename "$INSTDIR" to "$PLUGINSDIR\old-install".`
    ${endif}

  ${endif}

  # Move out of $INSTDIR so it can be removed
  SetOutPath $TEMP
  # Remove all files (or remaining shallow directories from the block above)
  RMDir /r $INSTDIR

  Push $INSTDIR
  Call un.keepRomsFolderBack
!macroend
