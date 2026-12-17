#!/bin/sh
# windows/make-installer.sh — el instalador de Telescopium para Windows 7 en adelante, desde Linux.
#   sh windows/make-installer.sh ZIP [SALIDA]
# ZIP es el zip portable de observatorium (sh windows/make-app.sh telescopium <este repo>); SALIDA, por omisión
# telescopium-<versión>-setup.exe al lado del zip. Necesita makensis (Debian/Ubuntu: apt install nsis).
# Lo usa también la acción .github/workflows/windows.yml.
set -e
APP=telescopium
NAME=Telescopium
TOP=$(cd "$(dirname "$0")/.." && pwd)
ZIP=$1
[ -f "$ZIP" ] || { echo "Uso: sh windows/make-installer.sh telescopium-win7-i686.zip [salida.exe]"; exit 1; }
command -v makensis >/dev/null || { echo "Falta makensis (Debian/Ubuntu: sudo apt install nsis)"; exit 1; }
ZIP=$(cd "$(dirname "$ZIP")" && pwd)/$(basename "$ZIP")
# la versión, de src/version.h (p. ej. 0.1-dev); para el ejecutable, cuatro números (0.1.0.0)
VERSION=$(sed -n 's/^#define TS_VERSION "\(.*\)"/\1/p' "$TOP/src/version.h")
[ -n "$VERSION" ] || { echo "No encuentro TS_VERSION en src/version.h"; exit 1; }
VIVERSION=$(echo "$VERSION" | sed 's/[^0-9.].*//; s/\.$//' | awk -F. '{printf "%d.%d.%d.%d", $1, $2, $3, $4}')
OUT=${2:-$(dirname "$ZIP")/$APP-$VERSION-setup.exe}
case "$OUT" in /*) ;; *) OUT=$(pwd)/$OUT ;; esac
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
unzip -q "$ZIP" -d "$TMP"
SRC=$(find "$TMP" -mindepth 1 -maxdepth 1 -type d | head -n 1)
[ -f "$SRC/bin/$APP.exe" ] || { echo "El zip no tiene bin/$APP.exe"; exit 1; }
makensis -V2 -DAPP=$APP -DNAME=$NAME -DVERSION="$VERSION" -DVIVERSION="$VIVERSION" -DSRC="$SRC" -DOUT="$OUT" \
    -DTOP="$TOP" "$TOP/windows/installer.nsi"
echo "$OUT ($(du -h "$OUT" | cut -f1))"
