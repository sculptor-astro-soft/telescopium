; Telescopium — el instalador para Windows 7 en adelante (NSIS 3, se compila en Linux con makensis).
; Copyright (C) 2026 Santiago Roland, Sculptor Astro Soft. GPL v3 o posterior.
;
; Lo arma windows/make-installer.sh a partir del zip portable de observatorium/windows/make-app.sh:
;   makensis -DAPP=telescopium -DNAME=Telescopium -DVERSION=0.1-dev -DVIVERSION=0.1.0.0 \
;            -DSRC=<carpeta del zip> -DOUT=<setup.exe> -DTOP=<el repo> windows/installer.nsi
;
; Instala en «Archivos de programa\Sculptor Observatorium\Telescopium», con un acceso en la carpeta
; «Sculptor Observatorium» del menú Inicio (el grupo de la suite) y, si se elige, en el escritorio. Se desinstala
; desde «Agregar o quitar programas» con la regla de la familia: borra solo Telescopium, pregunta si se borran
; también tus archivos (%LOCALAPPDATA%\telescopium; por omisión se conservan) y nunca toca lo compartido
; (%LOCALAPPDATA%\sculptor-astro-soft: el idioma y el perfil del observador).
;
; Sin preguntas: setup.exe /S instala; uninstall.exe /S desinstala y conserva tus archivos, /S /PURGE los borra.

Unicode true
SetCompressor /SOLID lzma
RequestExecutionLevel admin
ManifestSupportedOS all

!ifndef APP | NAME | VERSION | VIVERSION | SRC | OUT | TOP
  !error "Faltan -DAPP, -DNAME, -DVERSION, -DVIVERSION, -DSRC, -DOUT o -DTOP (ver windows/make-installer.sh)"
!endif

!define SUITE "Sculptor Observatorium"
!define PUBLISHER "Sculptor Astro Soft"
!define UNINST_KEY "Software\Microsoft\Windows\CurrentVersion\Uninstall\Sculptor${NAME}"
!define WEB "https://sculptor-astro.net/escritorio/${APP}.html"

Name "${NAME}"
Caption "${NAME} ${VERSION}"
OutFile "${OUT}"
InstallDir "$PROGRAMFILES\${SUITE}\${NAME}"
InstallDirRegKey HKLM "${UNINST_KEY}" "InstallLocation"
BrandingText "${PUBLISHER}"

!include "MUI2.nsh"
!include "FileFunc.nsh"
!include "WinVer.nsh"

!define MUI_ICON "${TOP}\art\icon\${APP}.ico"
!define MUI_UNICON "${TOP}\art\icon\${APP}.ico"
!define MUI_ABORTWARNING
!define MUI_FINISHPAGE_RUN "$INSTDIR\bin\${APP}.exe"
!define MUI_FINISHPAGE_LINK "sculptor-astro.net"
!define MUI_FINISHPAGE_LINK_LOCATION "${WEB}"

!insertmacro MUI_PAGE_WELCOME
!insertmacro MUI_PAGE_LICENSE "${SRC}\LICENSE.txt"
!insertmacro MUI_PAGE_COMPONENTS
!insertmacro MUI_PAGE_DIRECTORY
!insertmacro MUI_PAGE_INSTFILES
!insertmacro MUI_PAGE_FINISH
!insertmacro MUI_UNPAGE_CONFIRM
!insertmacro MUI_UNPAGE_INSTFILES

; El idioma del instalador sale solo del de Windows (español si no es ninguno de los otros).
!insertmacro MUI_LANGUAGE "Spanish"
!insertmacro MUI_LANGUAGE "English"
!insertmacro MUI_LANGUAGE "French"
!insertmacro MUI_LANGUAGE "PortugueseBR"

LangString SecApp      ${LANG_SPANISH}      "${NAME} (el programa)"
LangString SecApp      ${LANG_ENGLISH}      "${NAME} (the program)"
LangString SecApp      ${LANG_FRENCH}       "${NAME} (le programme)"
LangString SecApp      ${LANG_PORTUGUESEBR} "${NAME} (o programa)"
LangString SecDesk     ${LANG_SPANISH}      "Acceso directo en el escritorio"
LangString SecDesk     ${LANG_ENGLISH}      "Desktop shortcut"
LangString SecDesk     ${LANG_FRENCH}       "Raccourci sur le bureau"
LangString SecDesk     ${LANG_PORTUGUESEBR} "Atalho na área de trabalho"
LangString NeedWin7    ${LANG_SPANISH}      "${NAME} necesita Windows 7 o posterior."
LangString NeedWin7    ${LANG_ENGLISH}      "${NAME} needs Windows 7 or later."
LangString NeedWin7    ${LANG_FRENCH}       "${NAME} nécessite Windows 7 ou une version ultérieure."
LangString NeedWin7    ${LANG_PORTUGUESEBR} "${NAME} precisa do Windows 7 ou posterior."
LangString AskData     ${LANG_SPANISH}      "¿Borrar también tus archivos de ${NAME}?$\r$\n$\r$\n$0$\r$\n$\r$\n(estudios, instrumentos y preferencias). Si contestás que no, quedan para la próxima vez que lo instales."
LangString AskData     ${LANG_ENGLISH}      "Also delete your ${NAME} files?$\r$\n$\r$\n$0$\r$\n$\r$\n(studies, instruments and preferences). If you answer no, they stay for the next time you install it."
LangString AskData     ${LANG_FRENCH}       "Supprimer aussi vos fichiers de ${NAME} ?$\r$\n$\r$\n$0$\r$\n$\r$\n(études, instruments et préférences). Si vous répondez non, ils restent pour la prochaine installation."
LangString AskData     ${LANG_PORTUGUESEBR} "Apagar também seus arquivos do ${NAME}?$\r$\n$\r$\n$0$\r$\n$\r$\n(estudos, instrumentos e preferências). Se responder não, ficam para a próxima vez que o instalar."
LangString KeptData    ${LANG_SPANISH}      "Tus archivos de ${NAME} quedan en $0."
LangString KeptData    ${LANG_ENGLISH}      "Your ${NAME} files stay in $0."
LangString KeptData    ${LANG_FRENCH}       "Vos fichiers de ${NAME} restent dans $0."
LangString KeptData    ${LANG_PORTUGUESEBR} "Seus arquivos do ${NAME} ficam em $0."
LangString KeptShared  ${LANG_SPANISH}      "Lo que comparten las apps de la suite (el idioma y el perfil del observador) queda en $0: solo lo borra el desinstalador de la suite."
LangString KeptShared  ${LANG_ENGLISH}      "What the suite's apps share (the language and the observer profile) stays in $0: only the suite's uninstaller deletes it."
LangString KeptShared  ${LANG_FRENCH}       "Ce que partagent les applications de la suite (la langue et le profil de l'observateur) reste dans $0 : seul le désinstallateur de la suite le supprime."
LangString KeptShared  ${LANG_PORTUGUESEBR} "O que os apps da suíte compartilham (o idioma e o perfil do observador) fica em $0: só o desinstalador da suíte o apaga."

VIProductVersion "${VIVERSION}"
VIAddVersionKey /LANG=${LANG_SPANISH} "ProductName" "${NAME}"
VIAddVersionKey /LANG=${LANG_SPANISH} "CompanyName" "${PUBLISHER}"
VIAddVersionKey /LANG=${LANG_SPANISH} "LegalCopyright" "© 2026 Santiago Roland, ${PUBLISHER}. GPL v3"
VIAddVersionKey /LANG=${LANG_SPANISH} "FileDescription" "${NAME} ${VERSION} — instalador"
VIAddVersionKey /LANG=${LANG_SPANISH} "ProductVersion" "${VERSION}"
VIAddVersionKey /LANG=${LANG_SPANISH} "FileVersion" "${VERSION}"

Function .onInit
  ${IfNot} ${AtLeastWin7}
    MessageBox MB_ICONSTOP|MB_OK "$(NeedWin7)" /SD IDOK
    Abort
  ${EndIf}
  SetShellVarContext all
FunctionEnd

Section "!$(SecApp)" SecMain
  SectionIn RO
  SetShellVarContext all
  ; una versión anterior se reemplaza entera, para que no queden archivos viejos
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\lib"
  RMDir /r "$INSTDIR\share"
  RMDir /r "$INSTDIR\etc"
  SetOutPath "$INSTDIR"
  File /r "${SRC}\*.*"
  WriteUninstaller "$INSTDIR\uninstall.exe"

  CreateDirectory "$SMPROGRAMS\${SUITE}"
  CreateShortCut "$SMPROGRAMS\${SUITE}\${NAME}.lnk" "$INSTDIR\bin\${APP}.exe" "" "$INSTDIR\bin\${APP}.exe" 0

  WriteRegStr HKLM "${UNINST_KEY}" "DisplayName" "${NAME}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayVersion" "${VERSION}"
  WriteRegStr HKLM "${UNINST_KEY}" "Publisher" "${PUBLISHER}"
  WriteRegStr HKLM "${UNINST_KEY}" "URLInfoAbout" "${WEB}"
  WriteRegStr HKLM "${UNINST_KEY}" "DisplayIcon" "$INSTDIR\bin\${APP}.exe"
  WriteRegStr HKLM "${UNINST_KEY}" "InstallLocation" "$INSTDIR"
  WriteRegStr HKLM "${UNINST_KEY}" "UninstallString" '"$INSTDIR\uninstall.exe"'
  WriteRegStr HKLM "${UNINST_KEY}" "QuietUninstallString" '"$INSTDIR\uninstall.exe" /S'
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoModify" 1
  WriteRegDWORD HKLM "${UNINST_KEY}" "NoRepair" 1
  ${GetSize} "$INSTDIR" "/S=0K" $0 $1 $2
  IntFmt $0 "0x%08X" $0
  WriteRegDWORD HKLM "${UNINST_KEY}" "EstimatedSize" "$0"
SectionEnd

Section "$(SecDesk)" SecDesktop
  SetShellVarContext all
  CreateShortCut "$DESKTOP\${NAME}.lnk" "$INSTDIR\bin\${APP}.exe" "" "$INSTDIR\bin\${APP}.exe" 0
SectionEnd

Function un.onInit
  SetShellVarContext all
FunctionEnd

Section "Uninstall"
  SetShellVarContext all
  Delete "$SMPROGRAMS\${SUITE}\${NAME}.lnk"
  RMDir "$SMPROGRAMS\${SUITE}"              ; solo si quedó vacía (no hay otras apps de la suite)
  Delete "$DESKTOP\${NAME}.lnk"
  RMDir /r "$INSTDIR\bin"
  RMDir /r "$INSTDIR\lib"
  RMDir /r "$INSTDIR\share"
  RMDir /r "$INSTDIR\etc"
  Delete "$INSTDIR\*.txt"
  Delete "$INSTDIR\uninstall.exe"
  RMDir "$INSTDIR"
  ${GetParent} "$INSTDIR" $1
  RMDir "$1"                                ; «Sculptor Observatorium», solo si quedó vacía
  DeleteRegKey HKLM "${UNINST_KEY}"

  ; Los archivos del usuario: los de quien desinstala (%LOCALAPPDATA%), solo los de esta app
  SetShellVarContext current
  StrCpy $0 "$LOCALAPPDATA\${APP}"
  ${If} ${FileExists} "$0\*.*"
    ${GetParameters} $1
    ClearErrors
    ${GetOptions} $1 "/PURGE" $2
    ${IfNot} ${Errors}
      RMDir /r "$0"
    ${ElseIf} ${Silent}
      DetailPrint "$(KeptData)"
    ${Else}
      MessageBox MB_YESNO|MB_ICONQUESTION|MB_DEFBUTTON2 "$(AskData)" IDNO keep
      RMDir /r "$0"
      Goto shared
      keep:
      DetailPrint "$(KeptData)"
    ${EndIf}
  ${EndIf}
  shared:
  ; Lo compartido no se toca nunca: solo se avisa
  StrCpy $0 "$LOCALAPPDATA\sculptor-astro-soft"
  ${If} ${FileExists} "$0\*.*"
    DetailPrint "$(KeptShared)"
  ${EndIf}
SectionEnd
