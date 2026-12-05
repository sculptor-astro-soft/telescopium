/* Telescopium — una simulación: el telescopio, sus aberraciones, la luz, la atmósfera y todo lo que sale de ellos (la
 * imagen en foco, las figuras intra y extrafocal, la MTF, la energía encerrada). La usan la ventana y la línea de
 * comandos.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Con luz de varios colores se calcula una imagen por longitud de onda: el frente de onda de cada una es el de las
 * aberraciones (dadas en ondas de la λ de trabajo, o sea un camino fijo en nm) pasado a ondas de esa λ, más el
 * desenfoque y la esférica de diseño del objetivo trazado con rayos, más la turbulencia; la imagen se lleva a la
 * escala angular de la λ de trabajo y se suma con los pesos del brillo y de cada canal. Todo se normaliza al pico de
 * la imagen perfecta con la misma luz: el pico en foco es el Strehl policromático. */
#ifndef TS_SIM_H
#define TS_SIM_H

#include "../core/optics.h"
#include "../core/chroma.h"

#define SIM_NMTF 121
#define SIM_NEE 121
#define SIM_EE_RMAX 6.0      /* λ/D */
#define SIM_DEFOCUS_MAX 12.0 /* ondas P-V: más allá la grilla del star test no alcanza */

/* Las seis imágenes, en el orden de rgb[][] */
enum { SI_FOCUS, SI_INTRA, SI_EXTRA, SI_FOCUS_P, SI_INTRA_P, SI_EXTRA_P, SI_N };

typedef struct {
    /* lo que se pide */
    TsScope scope;
    TsAberr ab;
    TsCond cond;
    double lambda_nm;
    double defocus;          /* W020 del star test, ondas P-V (las figuras van a −defocus y +defocus) */
    /* lo que sale */
    TsPupil pup;
    int dp;                  /* diámetro de la pupila en píxeles */
    int nf;                  /* grilla de la imagen en foco: un píxel = dp/nf λ/D */
    float *focus, *focus_perfect;
    int ns;                  /* grilla del star test */
    float *intra, *extra, *intra_perfect, *extra_perfect;
    float *rgb[SI_N][3];     /* los colores, si la luz no es de una sola λ (si no, NULL) */
    double strehl, marechal;
    double mtf_x[SIM_NMTF], mtf_y[SIM_NMTF], mtf_avg[SIM_NMTF], mtf_perfect[SIM_NMTF];
    double ee[SIM_NEE], ee_perfect[SIM_NEE];
    double ee50, ee80;       /* radios con el 50 y el 80 % de la energía, λ/D */
    TsSpectrum spec;
    TsDesign design;         /* design.ok si el objetivo se trazó */
    char design_err[160];
    double r0_mm;            /* a 500 nm; 0 sin atmósfera */
    float *screen;           /* la pantalla del cuadro instantáneo, nm de camino (dp×dp) */
    int ok;
    /* lo que se calculó la última vez, para no repetir lo que no cambió */
    TsScope done_scope;
    TsAberr done_ab;
    TsCond done_cond;
    double done_defocus, done_lambda;
    TsScope perf_scope;      /* la imagen perfecta con esta pupila y esta luz */
    int perf_spec;
    double perf_defocus, perf_lambda, perf_peak[4];
    char design_key[160];
} Sim;

void sim_init(Sim *s);
void sim_free(Sim *s);
/* Calcula todo con lo que hay en s->scope, s->ab, s->cond, s->lambda_nm y s->defocus. Lo que no cambió desde la vez
 * anterior no se recalcula. 0 si salió bien. */
int sim_run(Sim *s);

/* Escalas de esta simulación. */
double sim_fratio(const Sim *s);
double sim_lambda_d(const Sim *s);                   /* ″ */
double sim_focus_shift(const Sim *s);                /* mm, para s->defocus */
double sim_px_focus(const Sim *s);                   /* λ/D por píxel de la imagen en foco */
double sim_px_startest(const Sim *s);                /* λ/D por píxel de las figuras */
int    sim_poly(const Sim *s);                       /* hay colores */
/* La doble: dónde está la compañera respecto de la principal, en λ/D (x a la derecha, y hacia abajo; norte arriba y
 * este a la izquierda, como en el cielo), y su brillo relativo. 0 si no hay doble. */
int    sim_companion(const Sim *s, double *dx, double *dy, double *b);
/* La caída de brillo entre las dos estrellas en la imagen en foco (0 – 1: 0 no se separan); −1 si no hay doble. */
double sim_double_dip(const Sim *s);

#endif
