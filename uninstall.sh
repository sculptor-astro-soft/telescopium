#!/bin/sh
# Telescopium — desinstalar.
# Copyright (C) 2026 Santiago Roland, Sculptor Astro Soft. GPL v3 o posterior.
#
# Borra lo que instaló «make install»: el programa, sus datos, las traducciones, la entrada del menú, el ícono y la
# documentación. Después pregunta si se borran también los archivos del usuario (estudios, instrumentos,
# preferencias, vidrios propios, caché) y, solo si dijo que sí, en una pregunta aparte, lo que Telescopium comparte
# con las demás apps de Sculptor Astro Soft (el perfil del observador y el idioma). Intro es no.
#
#   ./uninstall.sh                     lo instalado en /usr/local (o donde esté el programa), con las preguntas
#   ./uninstall.sh --prefix /usr       otro PREFIX
#   ./uninstall.sh --purge             sin preguntar: borra también los archivos del usuario, y lo compartido si
#                                      no queda otra app de la familia instalada
#   ./uninstall.sh --shared            con --purge, lo compartido aunque queden otras apps
#   ./uninstall.sh --keep-user-files   sin preguntar: deja todo lo del usuario
#   ./uninstall.sh --dry-run           muestra lo que borraría, sin borrar
#
# Sin terminal no pregunta: borra solo lo instalado, salvo --purge. Con sudo, los archivos del usuario son los de
# quien llamó a sudo. Make install también lo copia en PREFIX/share/telescopium/uninstall.sh, para usarlo sin el
# código fuente; make uninstall lo llama con --keep-user-files.

set -u
APP=telescopium
FAMILY="uranographia photometria astrographia heliographia selenographia planetographia telescopium mechanica ephemerides"

prefix=""
user_files=ask
shared=ask
dry=0

uso() {
    sed -n '2,22p' "$0" | sed 's/^# \{0,1\}//'
    exit "${1:-0}"
}

while [ $# -gt 0 ]; do
    case "$1" in
    --prefix) [ $# -ge 2 ] || uso 1; prefix=$2; shift ;;
    --prefix=*) prefix=${1#--prefix=} ;;
    --purge|--user-files) user_files=yes; [ "$shared" = force ] || shared=auto ;;
    --shared) user_files=yes; shared=force ;;
    --keep-user-files) user_files=no; shared=no ;;
    --dry-run|-n) dry=1 ;;
    -h|--help) uso 0 ;;
    *) echo "uninstall.sh: opción desconocida: $1 (ver --help)" >&2; exit 2 ;;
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
borrar "$prefix/bin/$APP" "$share/$APP" "$share/doc/$APP" "$share/applications/$APP.desktop"
borrar "$share"/locale/*/LC_MESSAGES/$APP.mo
borrar "$share"/icons/hicolor/*/apps/$APP.png "$share"/icons/hicolor/scalable/apps/$APP.svg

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
xdg_cache=${XDG_CACHE_HOME:-}
owner=$(id -un 2>/dev/null || echo "")
if [ "$(id -u)" = 0 ] && [ -n "${SUDO_USER:-}" ] && [ "$SUDO_USER" != root ]; then
    owner=$SUDO_USER
    home=$( (getent passwd "$SUDO_USER" 2>/dev/null || grep "^$SUDO_USER:" /etc/passwd) | cut -d: -f6)
    xdg_config=""
    xdg_data=""
    xdg_cache=""
fi
case "$xdg_config" in /*) ;; *) xdg_config=$home/.config ;; esac
case "$xdg_data" in /*) ;; *) xdg_data=$home/.local/share ;; esac
case "$xdg_cache" in /*) ;; *) xdg_cache=$home/.cache ;; esac

if [ -z "$home" ] || [ "$home" = / ]; then
    echo "No sé cuál es la carpeta del usuario: no toco sus archivos."
    exit 0
fi

mine_cfg=$xdg_config/$APP
mine_data=$xdg_data/$APP
mine_cache=$xdg_cache/$APP
common=$xdg_config/sculptor-astro-soft
tam() { du -sh "$1" 2>/dev/null | cut -f1; }

if [ -e "$mine_cfg" ] || [ -e "$mine_data" ] || [ -e "$mine_cache" ]; then
    echo
    echo "Los archivos de Telescopium de $owner:"
    [ -e "$mine_data" ] && echo "  $mine_data  ($(tam "$mine_data"): los estudios, con sus imágenes y sus notas)"
    [ -e "$mine_cfg" ] && echo "  $mine_cfg  ($(tam "$mine_cfg"): instrumentos, preferencias, vidrios propios)"
    [ -e "$mine_cache" ] && echo "  $mine_cache  ($(tam "$mine_cache"): caché)"
    if [ "$user_files" = ask ]; then
        if pregunta "¿Borrarlos también? No se pueden recuperar."; then user_files=yes; else user_files=no; fi
    fi
    if [ "$user_files" = yes ]; then borrar "$mine_data" "$mine_cfg" "$mine_cache"
    else echo "  Quedan donde están."
    fi
else
    [ "$user_files" = ask ] && user_files=no
fi

# Lo compartido, solo si se borró lo propio y con una pregunta aparte: lo usan las otras apps de la familia.
if [ "$user_files" = yes ] && [ -e "$common" ]; then
    others=""
    for a in $FAMILY; do
        [ "$a" = "$APP" ] && continue
        if [ -x "$prefix/bin/$a" ] || command -v "$a" >/dev/null 2>&1; then others="$others $a"; fi
    done
    echo
    echo "Lo que Telescopium comparte con las demás apps de Sculptor Astro Soft:"
    echo "  $common  (el perfil del observador: sitios y equipo; el idioma)"
    if [ -n "$others" ]; then
        echo "  Lo usan también las otras apps instaladas ($(echo $others | sed 's/ /, /g')): si lo borrás, pierden"
        echo "  tus sitios, tu equipo y el idioma."
    else
        echo "  No queda otra app de la familia instalada."
    fi
    case "$shared" in
    force) shared=yes ;;
    auto) if [ -n "$others" ]; then shared=no; else shared=yes; fi ;;
    ask) if pregunta "¿Borrarlo también?"; then shared=yes; else shared=no; fi ;;
    esac
    if [ "$shared" = yes ]; then borrar "$common"
    else echo "  Queda donde está."
    fi
fi

echo
if [ "$dry" = 1 ]; then echo "Nada se borró (--dry-run)."
else echo "Listo."
fi
