/* Telescopium — la luz de varios colores en el simulador: las longitudes de onda que se suman (con la sensibilidad
 * del ojo o de una cámara color) y el objetivo trazado con rayos según el tipo de telescopio, que da por cada color
 * el desenfoque y la esférica de diseño (el espectro secundario de un acromático, la esferocromática de un
 * Schmidt-Cassegrain…).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. Sin GTK ni GLib.
 *
 * Visual: nueve longitudes de onda de 420 a 660 nm con las funciones de igualación del color CIE 1931 (2°); el brillo
 * es ȳ (la curva fotópica) y el color, XYZ pasado a sRGB lineal. Cámara: tres curvas gaussianas como las de un
 * sensor color con filtro IR (azul 465 nm, verde 535, rojo 610); el brillo, su suma. Una sola: la λ de trabajo.
 */
#ifndef TS_CHROMA_H
#define TS_CHROMA_H

#include "optics.h"

#define TS_NLAM 9

typedef struct {
    int    n;
    double nm[TS_NLAM];
    double lum[TS_NLAM];       /* peso en el brillo */
    double rgb[TS_NLAM][3];    /* peso en cada canal (sRGB lineal, puede ser negativo) */
} TsSpectrum;

void ts_spectrum(int mode, double lambda0_nm, TsSpectrum *sp);

/* El objetivo de un tipo de telescopio trazado con rayos: la plantilla (RT_T_*) que le corresponde, o −1. */
int ts_design_template(int scope_type);

typedef struct {
    int    ok;
    char   name[96];           /* «Doblete cementado N-BK7/F2»… */
    double z[TS_NLAM][4];      /* Z4, Z11, Z22, Z37 en ondas de cada λ, en el plano de mejor foco */
    double sec_spectrum;       /* mm, entre F, e y C */
    double focus_nm[TS_NLAM];  /* el foco de cada λ respecto del plano elegido, mm */
} TsDesign;

/* Arma el objetivo para el telescopio (abertura, focal, obstrucción) y lo evalúa en las λ del espectro, con el plano
 * imagen en el mejor foco para esa luz. 0 si salió bien; si no, err. */
int ts_design(const TsScope *sc, const char *g1, const char *g2, int mode, const TsSpectrum *sp, TsDesign *d,
              char *err, int nerr);

#endif
