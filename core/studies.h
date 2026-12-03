/* Telescopium — los estudios: cada simulación, prueba de star test o medición de seeing que se hace, con su
 * instrumento, sus datos y sus resultados, guardada en
 *     $XDG_DATA_HOME/telescopium/estudios/<id>.json     (~/.local/share/telescopium/estudios)
 * más una miniatura <id>.png para la lista y, si hace falta, una carpeta <id>/ con lo que el estudio produce.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. Sin GTK ni GLib. */
#ifndef TS_STUDIES_H
#define TS_STUDIES_H

#include <stddef.h>
#include "optics.h"
#include "stfit.h"

typedef enum { TS_STUDY_SIM, TS_STUDY_STARTEST, TS_STUDY_SEEING, TS_STUDY_N } TsStudyKind;
extern const char *const TS_STUDY_KEYS[TS_STUDY_N];     /* "simulation", "startest", "seeing" */
extern const char *const TS_STUDY_GROUPS[TS_STUDY_N];   /* «Simulaciones ópticas»… (N_) */
extern const char *const TS_STUDY_NAMES[TS_STUDY_N];    /* «Simulación de difracción»… (N_) */

/* Un star test: las dos imágenes (o videos SER, que se apilan), la cámara y el resultado del ajuste. Las imágenes
 * preparadas y el modelo ajustado quedan en <id>/ajuste.bin (ts_startest_save_images). */
typedef struct {
    char   extra[512], intra[512];   /* archivos: PNG, JPG, TIFF, FITS o SER */
    int    channel;                  /* TS_CH_* (verde por defecto) */
    double pixel_um;                 /* el píxel de la cámara */
    double barlow;                   /* amplificación delante de la cámara; 1 en foco primario */
    double dz_extra_mm, dz_intra_mm; /* el desenfoque medido en el enfocador, si se midió (0 = del disco) */
    int    sym_defocus, fit_gamma, fit_z37;
    int    include_coma;             /* las cifras principales con la coma (si no, sin: la coma es colimación) */
    char   stack_extra[160], stack_intra[160];   /* cómo salió el apilado, si eran videos */
    int    done;                     /* hay resultado */
    char   date[24];                 /* cuándo se analizó */
    TsStResult res;                  /* sin las imágenes (dex… quedan en NULL) */
} TsStarTest;

typedef struct {
    int    kind;
    char   id[40];            /* fecha y hora de creación más un sufijo: 20261203-144512-3f2a */
    char   name[128];
    char   created[24];       /* ISO 8601 local, «2026-12-03 14:45» */
    char   notes[1024];
    TsScope scope;            /* el instrumento, copiado: el estudio no cambia si después se edita el instrumento */
    double lambda_nm;
    /* simulación */
    TsAberr ab;
    double defocus;           /* W020 del star test, ondas P-V */
    /* star test */
    TsStarTest st;
    /* para la lista: el número principal de cada tipo (Strehl de la simulación y del star test, seeing en ″) */
    double strehl, rms, seeing;
} TsStudy;

typedef struct {
    int n;
    TsStudy *s;
} TsStudies;

const char *ts_studies_dir(void);
/* Un estudio nuevo de un tipo, con su id y fecha, el instrumento dado y valores por defecto. */
void ts_study_new(TsStudy *s, int kind, const TsScope *scope);
int  ts_study_save(const TsStudy *s);                 /* 1 si se pudo */
int  ts_study_load(TsStudy *s, const char *path);     /* 1 si se pudo */
void ts_study_paths(const TsStudy *s, char *json, char *thumb, char *dir, size_t n);
void ts_study_delete(const TsStudy *s);               /* borra el JSON, la miniatura y la carpeta */

/* El píxel equivalente en el foco primario (el de la cámara dividido por la Barlow). */
double ts_startest_pixel(const TsStudy *s);
/* Las cifras principales: con o sin la coma, según include_coma. */
const TsStStats *ts_startest_headline(const TsStudy *s);
/* Las opciones del ajuste para un estudio de star test. */
void ts_startest_opts(const TsStudy *s, TsStOpts *o);
/* Las aberraciones del ajuste como las de una simulación (astigmatismo, coma y trébol con su ángulo; el desenfoque
 * del mejor foco), para ver el frente de onda, la MTF y las figuras con el mismo motor. */
void ts_startest_to_aberr(const TsStResult *r, TsAberr *ab);
/* Las imágenes del ajuste (preparadas y modelo) en <id>/ajuste.bin; 1 si se pudo. Al leer, r->crop tiene que
 * coincidir con el del archivo. */
int  ts_startest_save_images(const TsStudy *s, const TsStResult *r);
int  ts_startest_load_images(const TsStudy *s, TsStResult *r);

/* Todos, del más nuevo al más viejo. */
void ts_studies_load(TsStudies *l);
void ts_studies_free(TsStudies *l);
int  ts_studies_find(const TsStudies *l, const char *id);
/* Agrega uno (copia) y devuelve su índice. */
int  ts_studies_add(TsStudies *l, const TsStudy *s);
void ts_studies_remove(TsStudies *l, int i);

#endif
