/* Telescopium — escribir JSON a mano (con sangría y comas) y guardar archivos de forma atómica.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. Sin GTK ni GLib. */
#ifndef TS_JSONW_H
#define TS_JSONW_H

#include <stdio.h>

typedef struct {
    FILE *f;
    int depth;
    int first[32];          /* ¿todavía no se escribió ningún elemento en este nivel? */
} JW;

void jw_begin(JW *w, FILE *f);                    /* abre el objeto de arriba */
void jw_end(JW *w);                               /* lo cierra, con salto de línea */
void jw_obj(JW *w, const char *key);              /* key: NULL dentro de un arreglo */
void jw_arr(JW *w, const char *key);
void jw_close_obj(JW *w);
void jw_close_arr(JW *w);
void jw_str(JW *w, const char *key, const char *v);
void jw_num(JW *w, const char *key, double v);    /* NaN e infinito se escriben como null */
void jw_int(JW *w, const char *key, long v);
void jw_bool(JW *w, const char *key, int v);

/* Crea las carpetas de una ruta de archivo (como mkdir -p del directorio). */
void ts_mkdirs_for(const char *path);
/* Abre path.tmp para escribir; ts_commit lo cierra y lo renombra a path. 1 si salió bien. */
FILE *ts_open_tmp(const char *path);
int ts_commit(FILE *f, const char *path);

#endif
