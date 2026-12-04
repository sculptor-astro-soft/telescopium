/* Telescopium — lo que se dibuja de un sistema óptico, calculado una vez: el corte con los rayos, los diagramas de
 * puntos a través del foco y en el campo, la aberración longitudinal, el foco contra la longitud de onda, los
 * abanicos de rayos y el frente de onda. Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. Sin GTK. */
#ifndef TS_RTPLOT_H
#define TS_RTPLOT_H

#include "raytrace.h"

#define RP_NF   3          /* campos: 0, 0,7 y 1 del máximo */
#define RP_NZ   5          /* planos: −2, −1, 0, +1, +2 pasos alrededor del foco */
#define RP_NH   41         /* alturas en la pupila (longitudinal y abanicos) */
#define RP_NL   61         /* longitudes de onda de la curva de foco (0,40 – 0,70 µm) */
#define RP_NRAY 9          /* rayos del corte por campo */
#define RP_WN   96         /* el mapa del frente de onda */

enum { RV_DASH, RV_SPOTS, RV_LA, RV_FANS, RV_WAVE, RV_LAYOUT, RV_N };
extern const char *const RV_KEYS[RV_N];       /* "dashboard", "spots", "longitudinal", "fans", "wavefront", "layout" */
extern const char *const RV_NAMES[RV_N];      /* N_() */

typedef struct {
    RtSystem sys;
    int      ok;
    char     err[200];
    RtSummary sum;
    double   zimg, zstep;                       /* el plano imagen y el paso de los planos de los puntos, mm */
    double   fields[RP_NF];                     /* fracciones del campo */
    int      nsp[RP_NF][RP_NZ][RT_MAXW];
    float   *sp[RP_NF][RP_NZ][RT_MAXW];         /* x, y en mm respecto del principal */
    double   sp_rms[RP_NF][RT_MAXW];            /* en el plano imagen, µm */
    double   la[RT_MAXW][RP_NH];                /* longitudinal, mm respecto del foco paraxial de la principal */
    double   fl_lam[RP_NL], fl_dz[RP_NL];       /* foco paraxial contra λ, mm respecto de la principal */
    double   fan_y[RP_NF][RT_MAXW][RP_NH], fan_x[RP_NF][RT_MAXW][RP_NH];   /* µm */
    RtWave   wave[RP_NF];                       /* la principal, en cada campo */
    RtWave   wave_l[RT_MAXW];                   /* en el eje, cada λ */
    float    wmap[RP_WN * RP_WN];               /* en el eje, la principal (ondas, NAN afuera) */
    double   lay[2][RP_NRAY][RT_MAXS + 2][3];   /* el corte: rayos del eje y del borde del campo */
    int      lay_ok[2][RP_NRAY];
} RtPlot;

int  rt_plot_compute(RtPlot *p, const RtSystem *s);    /* 1 si salió */
void rt_plot_free(RtPlot *p);

#endif
