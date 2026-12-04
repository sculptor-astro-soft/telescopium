/* Telescopium — preferencias (~/.config/telescopium/desktop.ini) y carpeta de los datos del programa.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_SETTINGS_H
#define TS_SETTINGS_H

#include "../core/optics.h"
#include "../core/sheet.h"
#include "draw.h"

typedef struct {
    int    splash;          /* mostrar la presentación al iniciar */
    int    classic_theme;   /* tema «Clásico Unix» */
    DrawOpts draw;          /* la vista y cómo se dibuja (draw.night es la visión nocturna) */
    double lambda_nm;
    double defocus;         /* del star test, ondas P-V */
    int    units_pv;        /* las aberraciones en ondas P-V del término (si no, RMS) */
    char   instrument[96];  /* el id del último instrumento (o su nombre, si no tiene id) */
    char   study[40];       /* el id del último estudio abierto */
    TsAberr ab;             /* las últimas aberraciones */
    TsCond cond;            /* la última luz, atmósfera y objeto */
    TsSheetIn sheet;        /* el observador, el cielo y la cámara de la ficha del instrumento */
} Settings;

void settings_default(Settings *s);
void settings_load(Settings *s);
void settings_save(const Settings *s);

/* Carpeta de los datos del programa (data/fonts, data/themes): $TELESCOPIUM_SHARE, junto al ejecutable (data/,
 * ../data, ../share/telescopium; por /proc/self/exe en Linux y /proc/curproc/exe en los BSD) o DATADIR. */
const char *app_datadir(void);

#endif
