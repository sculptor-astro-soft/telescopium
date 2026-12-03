/* Telescopium — los instrumentos: los telescopios del perfil compartido más lo que Telescopium sabe de su óptica.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * El perfil del observador (core/profile.h) guarda de cada telescopio el nombre, la abertura y la focal, y es el mismo
 * para toda la familia. Lo que solo le importa a Telescopium (tipo, obstrucción, araña, cámara) va en
 *     $XDG_CONFIG_HOME/telescopium/instruments.json
 * con el id del equipo en el perfil. Al leer se juntan las dos cosas: el nombre, la abertura y la focal salen siempre
 * del perfil, y un telescopio del perfil que Telescopium no conocía entra con el tipo adivinado por su nombre.
 *
 *   { "format": "telescopium-instruments", "version": 1,
 *     "instruments": [ { "id": "…", "name": "…", "type": "achromat", "aperture": 80, "focal": 1200,
 *                        "obstruction": 0, "vanes": 0, "vane_mm": 0, "vane_angle": 0,
 *                        "camera": "SV205", "pixel_um": 1.45, "hidden": false } ] }
 *
 * Sin GTK ni GLib.
 */
#ifndef TS_SCOPES_H
#define TS_SCOPES_H

#include "optics.h"
#include "profile.h"

typedef struct {
    int n;
    TsScope *s;
    int *hidden;            /* sacado de la lista de Telescopium (sigue en el perfil) */
} TsScopes;

const char *ts_scopes_path(void);
int  ts_scopes_load(TsScopes *l, const char *path);      /* 1 si había archivo */
int  ts_scopes_save(const TsScopes *l, const char *path); /* 1 si se pudo */
void ts_scopes_free(TsScopes *l);
/* Agrega o reemplaza (por id, o por nombre si no tiene id); devuelve el índice. */
int  ts_scopes_set(TsScopes *l, const TsScope *s);
/* Junta los telescopios del perfil (ver arriba). Devuelve cuántos entraron nuevos. */
int  ts_scopes_merge_profile(TsScopes *l, const SasProfile *p);
/* Si la lista quedó vacía: tres ejemplos (un refractor de 80 mm f/15, un newtoniano de 200 mm f/6, un SCT de 8″). */
void ts_scopes_examples(TsScopes *l);
/* El tipo que sugiere un nombre («SCT 8», «Mak 127», «Dobson 10″», «ED 80»…), o TS_ACHRO. */
int  ts_type_from_name(const char *name, double aperture, double focal);
int  ts_type_from_key(const char *key);

/* Todo junto, como lo ven la ventana y la línea de comandos: el archivo de Telescopium, los telescopios del perfil
 * compartido y, si no queda ninguno a la vista, los ejemplos. */
void ts_scopes_load_all(TsScopes *l);
/* Guarda un instrumento: su nombre, abertura y focal en el perfil compartido (lo vuelve a leer antes, por si otra app
 * lo cambió; a un instrumento nuevo el perfil le da su id) y el resto en el archivo de Telescopium. Devuelve su índice
 * en la lista, o −1 si no se pudo guardar el archivo de Telescopium. */
int  ts_scopes_store(TsScopes *l, TsScope *s);
/* Lo saca de la lista de Telescopium (en el perfil queda, para las otras apps). */
void ts_scopes_hide(TsScopes *l, int i);
int  ts_scopes_visible(const TsScopes *l);

#endif
