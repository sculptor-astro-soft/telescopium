/* Telescopium — una simulación: el telescopio, sus aberraciones y todo lo que sale de ellos (la imagen en foco, las
 * figuras intra y extrafocal, la MTF, la energía encerrada). La usan la ventana y la línea de comandos.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_SIM_H
#define TS_SIM_H

#include "../core/optics.h"

#define SIM_NMTF 121
#define SIM_NEE 121
#define SIM_EE_RMAX 6.0      /* λ/D */
#define SIM_DEFOCUS_MAX 12.0 /* ondas P-V: más allá la grilla del star test no alcanza */

typedef struct {
    /* lo que se pide */
    TsScope scope;
    TsAberr ab;
    double lambda_nm;
    double defocus;          /* W020 del star test, ondas P-V (las figuras van a −defocus y +defocus) */
    /* lo que sale */
    TsPupil pup;
    int dp;                  /* diámetro de la pupila en píxeles */
    int nf;                  /* grilla de la imagen en foco: un píxel = dp/nf λ/D */
    float *focus, *focus_perfect;
    int ns;                  /* grilla del star test */
    float *intra, *extra, *intra_perfect, *extra_perfect;
    double strehl, marechal;
    double mtf_x[SIM_NMTF], mtf_y[SIM_NMTF], mtf_avg[SIM_NMTF], mtf_perfect[SIM_NMTF];
    double ee[SIM_NEE], ee_perfect[SIM_NEE];
    double ee50, ee80;       /* radios con el 50 y el 80 % de la energía, λ/D */
    int ok;
    /* lo que se calculó la última vez, para no repetir lo que no cambió */
    TsScope done_scope;
    TsAberr done_ab;
    double done_defocus;
} Sim;

void sim_init(Sim *s);
void sim_free(Sim *s);
/* Calcula todo con lo que hay en s->scope, s->ab, s->lambda_nm y s->defocus. Lo que no cambió desde la vez anterior no
 * se recalcula (la longitud de onda no cambia nada: todo está en ondas y en λ/D). 0 si salió bien. */
int sim_run(Sim *s);

/* Escalas de esta simulación. */
double sim_fratio(const Sim *s);
double sim_lambda_d(const Sim *s);                   /* ″ */
double sim_focus_shift(const Sim *s);                /* mm, para s->defocus */
double sim_px_focus(const Sim *s);                   /* λ/D por píxel de la imagen en foco */
double sim_px_startest(const Sim *s);                /* λ/D por píxel de las figuras */

#endif
