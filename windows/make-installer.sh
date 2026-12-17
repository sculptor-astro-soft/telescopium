#!/bin/sh
# windows/make-installer.sh — Telescopium para Windows 7 en adelante, desde Linux: el zip portable y el instalador.
#   sh windows/make-installer.sh ../observatorium
# Deja en dist/ telescopium-win7-i686.zip (se descomprime y se abre bin\telescopium.exe) y telescopium-win7-setup.exe
# (NSIS: windows/installer.nsi). Necesita la pila de GTK2 de observatorium (sh windows/build-deps.sh, una vez) y
# makensis (Debian/Ubuntu: apt install nsis). Lo usa también la acción .github/workflows/windows.yml.
set -e
APP=telescopium
NAME=Telescopium
TOP=$(cd "$(dirname "$0")/.." && pwd)
OBS=${1:-$TOP/../observatorium}
[ -f "$OBS/windows/make-app.sh" ] || { echo "Uso: sh windows/make-installer.sh <carpeta de observatorium>"; exit 1; }
OBS=$(cd "$OBS" && pwd)
command -v makensis >/dev/null || { echo "Falta makensis (Debian/Ubuntu: sudo apt install nsis)"; exit 1; }
ARCH=${ARCH:-i686}
# el zip portable, con la pila de observatorium
ARCH=$ARCH sh "$OBS/windows/make-app.sh" "$APP" "$TOP"
ZIP=$OBS/windows/build/$ARCH/$APP-win7-$ARCH.zip
DIST=$TOP/dist
mkdir -p "$DIST"
cp "$ZIP" "$DIST/"
# la versión, de src/version.h (p. ej. 0.1-dev); para el ejecutable, cuatro números (0.1.0.0)
VERSION=$(sed -n 's/^#define TS_VERSION "\(.*\)"/\1/p' "$TOP/src/version.h")
[ -n "$VERSION" ] || { echo "No encuentro TS_VERSION en src/version.h"; exit 1; }
VIVERSION=$(echo "$VERSION" | sed 's/[^0-9.].*//; s/\.$//' | awk -F. '{printf "%d.%d.%d.%d", $1, $2, $3, $4}')
OUT=$DIST/$APP-win7-setup.exe
TMP=$(mktemp -d)
trap 'rm -rf "$TMP"' EXIT
unzip -q "$ZIP" -d "$TMP"
SRC=$(find "$TMP" -mindepth 1 -maxdepth 1 -type d | head -n 1)
[ -f "$SRC/bin/$APP.exe" ] || { echo "El zip no tiene bin/$APP.exe"; exit 1; }
makensis -V2 -DAPP=$APP -DNAME=$NAME -DVERSION="$VERSION" -DVIVERSION="$VIVERSION" -DSRC="$SRC" -DOUT="$OUT" \
    -DTOP="$TOP" "$TOP/windows/installer.nsi"
ls -l "$DIST"
