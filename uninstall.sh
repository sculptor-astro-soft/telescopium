#!/bin/sh
# Telescopium — desinstalar.
# Copyright (C) 2026 Santiago Roland, Sculptor Astro Soft. GPL v3 o posterior.
#
# Borra lo que instaló «make install»: el programa, sus datos, las traducciones, la entrada del menú, el ícono y la
# documentación. Después pregunta si se borran también los archivos del usuario (estudios, instrumentos,
# preferencias, vidrios propios) y, aparte, lo que Telescopium comparte con las demás apps de Sculptor Astro Soft
# (el perfil del observador y el idioma). Las dos preguntas dicen que no si se aprieta Intro.
#
#   ./uninstall.sh                     el PREFIX donde está instalado (o /usr/local) y las preguntas
#   ./uninstall.sh --prefix /usr       otro PREFIX
#   ./uninstall.sh --user-files        borrar también los archivos del usuario, sin preguntar
#   ./uninstall.sh --shared            …y también lo compartido (implica --user-files)
#   ./uninstall.sh --keep-user-files   no preguntar y no tocar nada del usuario
#   ./uninstall.sh --dry-run           mostrar lo que se borraría, sin borrar
#
# Sin terminal (por ejemplo desde otro script) no pregunta: borra solo el programa, salvo que se pidan
# --user-files o --shared. Con sudo, los archivos del usuario son los de quien llamó a sudo, no los de root.

set -u
APP=telescopium
LINGUAS="en fr pt"
ICON_SIZES="16 22 24 32 48 64 128 256"

prefix=""
user_files=ask
shared=ask
dry=0

uso() {
    sed -n '2,20p' "$0" | sed 's/^# \{0,1\}//'
    exit "${1:-0}"
}

while [ $# -gt 0 ]; do
    case "$1" in
    --prefix) [ $# -ge 2 ] || uso 1; prefix=$2; shift ;;
    --prefix=*) prefix=${1#--prefix=} ;;
    --user-files) user_files=yes ;;
    --shared) user_files=yes; shared=yes ;;
    --keep-user-files) user_files=no; shared=no ;;
    --dry-run|-n) dry=1 ;;
    -h|--help) uso 0 ;;
    *) echo "uninstall.sh: no conozco «$1» (--help para la ayuda)" >&2; exit 1 ;;
    esac
    shift
done

# El PREFIX: el que se pidió; si no, el del telescopium que está en el PATH; si no, /usr/local.
if [ -z "$prefix" ]; then
    bin=$(command -v "$APP" 2>/dev/null || true)
    case "$bin" in
    */bin/"$APP") prefix=${bin%/bin/$APP} ;;
    *) prefix=/usr/local ;;
    esac
fi
[ -n "$prefix" ] || prefix=/
share=$prefix/share

# ¿Se puede preguntar? Las respuestas se leen de la terminal, aunque la entrada venga de otro lado.
tty_ok=0
if [ -t 1 ] && [ -r /dev/tty ] && (: < /dev/tty) 2>/dev/null; then tty_ok=1; fi

pregunta() {   # pregunta "texto" → 0 si la respuesta es sí
    [ "$tty_ok" = 1 ] || return 1
    printf '%s [s/N] ' "$1"
    read -r r < /dev/tty || return 1
    case "$r" in s|S|si|sí|Si|Sí|SI|y|Y|yes) return 0 ;; *) return 1 ;; esac
}

borrar() {     # borrar RUTA… (archivos o carpetas; las que no existen se saltean)
    for f in "$@"; do
        [ -e "$f" ] || [ -L "$f" ] || continue
        if [ "$dry" = 1 ]; then echo "  borraría $f"
        else rm -rf -- "$f" && echo "  borrado  $f"
        fi
    done
}

# ---- el programa ----
echo "Desinstalar Telescopium de $prefix"
if [ ! -e "$prefix/bin/$APP" ] && [ ! -d "$share/$APP" ]; then
    echo "  (no hay un Telescopium instalado en $prefix; se borra lo que quede)"
fi
if [ "$dry" = 0 ] && [ -e "$prefix/bin/$APP" ] && [ ! -w "$prefix/bin" ]; then
    echo "No tengo permiso para escribir en $prefix/bin: probá con «sudo ./uninstall.sh»." >&2
    exit 1
fi
set --
set -- "$prefix/bin/$APP" "$share/$APP" "$share/doc/$APP" "$share/applications/$APP.desktop"
for l in $LINGUAS; do set -- "$@" "$share/locale/$l/LC_MESSAGES/$APP.mo"; done
for s in $ICON_SIZES; do set -- "$@" "$share/icons/hicolor/${s}x$s/apps/$APP.png"; done
set -- "$@" "$share/icons/hicolor/scalable/apps/$APP.svg"
borrar "$@"

# El menú y los íconos: si hay cachés en este PREFIX, se rehacen para que el menú no muestre una entrada fantasma.
if [ "$dry" = 0 ]; then
    hc=$share/icons/hicolor
    if [ -f "$hc/icon-theme.cache" ] || [ -f "$hc/index.theme" ]; then
        gtk-update-icon-cache -q -f -t "$hc" 2>/dev/null || true
    fi
    if [ -f "$share/applications/mimeinfo.cache" ] && command -v update-desktop-database >/dev/null 2>&1; then
        update-desktop-database -q "$share/applications" 2>/dev/null || true
    fi
fi

# ---- los archivos del usuario ----
# Con sudo, el usuario es el que llamó a sudo; sus carpetas XDG no llegan a través de sudo, así que se usan las de
# siempre bajo su HOME.
home=${HOME:-}
xdg_config=${XDG_CONFIG_HOME:-}
xdg_data=${XDG_DATA_HOME:-}
owner=$(id -un 2>/dev/null || echo "")
if [ "$(id -u)" = 0 ] && [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != root ]; then
    owner=$SUDO_USER
    home=$( (getent passwd "$SUDO_USER" 2>/dev/null || grep "^$SUDO_USER:" /etc/passwd) | cut -d: -f6)
    xdg_config=""
    xdg_data=""
fi
case "$xdg_config" in /*) ;; *) xdg_config=$home/.config ;; esac
case "$xdg_data" in /*) ;; *) xdg_data=$home/.local/share ;; esac

if [ -z "$home" ] || [ "$home" = / ]; then
    echo "No sé cuál es la carpeta del usuario: no toco sus archivos."
    exit 0
fi

mine_cfg=$xdg_config/$APP
mine_data=$xdg_data/$APP
common=$xdg_config/sculptor-astro-soft

if [ -e "$mine_cfg" ] || [ -e "$mine_data" ]; then
    echo
    echo "Los archivos de Telescopium de $owner:"
    [ -e "$mine_cfg" ] && echo "  $mine_cfg   (instrumentos, preferencias, vidrios propios)"
    [ -e "$mine_data" ] && echo "  $mine_data   (los estudios, con sus imágenes y sus notas)"
    if [ "$user_files" = ask ]; then
        if pregunta "¿Borrarlos también? No se pueden recuperar."; then user_files=yes; else user_files=no; fi
    fi
    if [ "$user_files" = yes ]; then borrar "$mine_cfg" "$mine_data"
    else echo "  Quedan donde están."
    fi
else
    [ "$user_files" = ask ] && user_files=no
fi

# Lo compartido, solo si se borró lo propio y con una pregunta aparte: lo usan las otras apps de la familia.
if [ "$user_files" = yes ] && [ -e "$common" ]; then
    echo
    echo "Lo que Telescopium comparte con las demás apps de Sculptor Astro Soft:"
    echo "  $common   (el perfil del observador: sitios y equipo; el idioma)"
    if [ "$shared" = ask ]; then
        echo "  Lo usan también las otras apps que tengas instaladas: si lo borrás, pierden tus sitios, tu equipo y el idioma."
        if pregunta "¿Borrarlo también?"; then shared=yes; else shared=no; fi
    fi
    if [ "$shared" = yes ]; then borrar "$common"
    else echo "  Queda donde está."
    fi
fi

echo
if [ "$dry" = 1 ]; then echo "Nada se borró (--dry-run)."
else echo "Listo."
fi
