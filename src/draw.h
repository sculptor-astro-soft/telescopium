/* Telescopium — el dibujo de las vistas con Cairo y Pango: la estrella en foco, el star test, el frente de onda, la
 * MTF y la energía encerrada. Sin widgets: lo usan la ventana y la línea de comandos (que lo guarda en PNG).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_DRAW_H
#define TS_DRAW_H

#include <cairo.h>
#include <stddef.h>
#include "sim.h"
#include "../core/stfit.h"
#include "../core/seeing.h"

enum { V_FOCUS, V_STARTEST, V_WAVE, V_MTF, V_EE, V_FIT, V_RONCHI, V_N };
/* "focus", "startest", "wavefront", "mtf", "ee", "fit", "ronchi" (V_FIT: solo en los star tests: imagen, modelo y
 * diferencia; V_RONCHI: los Ronchigramas a los dos lados del foco y el Foucault en foco) */
extern const char *const V_KEYS[V_N];
enum { ST_LINEAR, ST_GAMMA, ST_LOG, ST_N };

typedef struct {
    int    view;
    int    night;
    int    stretch;         /* ST_* */
    double gamma;           /* para ST_GAMMA */
    double zoom;            /* medio campo de la imagen en foco, λ/D */
    int    interferogram;   /* frente de onda: mapa de colores o franjas */
    double fringes;         /* franjas de inclinación del interferograma */
    int    show_xy;         /* MTF: también los cortes en x e y */
    double ronchi_lpmm;     /* la red de Ronchi: líneas por mm… */
    double ronchi_bands;    /* …y a qué distancia del foco se pone: tantas líneas sobre la pupila */
    int    print;           /* para papel (el PDF): fondo blanco y tinta oscura; las estrellas, sobre negro */
} DrawOpts;

void draw_opts_default(DrawOpts *o);
/* La luz, el objetivo, la atmósfera y la doble de una simulación, en un renglón (vacío si no hay nada de eso). */
void draw_sim_conditions(const Sim *s, char *out, size_t n);
void draw_view(cairo_t *cr, double W, double H, const Sim *s, const DrawOpts *o);
/* La pupila del telescopio vista de frente (obstrucción y araña), para las fichas y el editor. */
void draw_pupil(cairo_t *cr, double cx, double cy, double r, const TsScope *sc, int night);

/* La miniatura de una simulación para la lista de estudios: la figura extrafocal. */
void draw_sim_thumb(cairo_t *cr, double size, const Sim *s, int night);

/* El ajuste de un star test: las imágenes preparadas, el modelo, la diferencia y los perfiles radiales. headline: el
 * renglón de arriba (marcado de Pango). Sin resultado, una indicación de qué hacer. */
void draw_fit(cairo_t *cr, double W, double H, const TsStResult *r, const char *headline, const DrawOpts *o);
/* La altura en la que el ajuste de draw_fit entra justo, para un ancho dado. */
double draw_fit_height(double W);
/* Un aviso en el centro de la vista (con marcado). */
void draw_message(cairo_t *cr, double W, double H, const char *markup, const DrawOpts *o);
/* La miniatura de un star test: la imagen extrafocal preparada. */
void draw_fit_thumb(cairo_t *cr, double size, const TsStResult *r);

/* La medición de seeing: SP_DASH, todos los gráficos en la vista; o uno solo (para el PDF). headline: el renglón de
 * arriba (solo en el tablero). Sin resultado, una indicación de qué hacer. */
enum { SP_DASH = -1, SP_SERIES, SP_DRIFT, SP_SCATTER, SP_SF, SP_PSD, SP_STACKS, SP_STREHL, SP_N };
void draw_seeing(cairo_t *cr, double W, double H, const TsSeeResult *r, const TsSeePlot *p, const char *headline,
                 const DrawOpts *o, int panel);
/* La miniatura: el apilado de exposición corta. */
void draw_seeing_thumb(cairo_t *cr, double size, const TsSeePlot *p);

/* La MTF ideal con la obstrucción ε comparada con la de la misma abertura libre (la ficha del instrumento). */
void draw_mtf_compare(cairo_t *cr, double W, double H, double eps, const DrawOpts *o);

/* Texto con marcado de Pango; align 0 izquierda, 1 centro, 2 derecha; y es la línea de base. Devuelve el ancho. */
double dr_text(cairo_t *cr, const char *font, const char *markup, double x, double y, int align);


/* ---------- los sistemas ópticos (trazado de rayos) ---------- */
#include "../core/rtplot.h"
/* La vista de un sistema óptico (RV_*): el tablero, los diagramas de puntos, la longitudinal y el color, los
 * abanicos, el frente de onda o el corte. */
void draw_rt(cairo_t *cr, double W, double H, const RtPlot *p, int view, const DrawOpts *o);
/* Partes sueltas, para el informe: el corte, los puntos, la longitudinal, el foco contra λ, los abanicos y el mapa. */
void draw_rt_layout(cairo_t *cr, double x, double y, double w, double h, const RtPlot *p, const DrawOpts *o);
void draw_rt_spots(cairo_t *cr, double x, double y, double w, double h, const RtPlot *p, const DrawOpts *o, int all);
void draw_rt_la(cairo_t *cr, double x, double y, double w, double h, const RtPlot *p, const DrawOpts *o);
void draw_rt_focus(cairo_t *cr, double x, double y, double w, double h, const RtPlot *p, const DrawOpts *o);
void draw_rt_fans(cairo_t *cr, double x, double y, double w, double h, const RtPlot *p, const DrawOpts *o);
void draw_rt_wave(cairo_t *cr, double x, double y, double w, double h, const RtPlot *p, const DrawOpts *o);
void draw_rt_thumb(cairo_t *cr, double size, const RtPlot *p, int night);
/* El color de una longitud de onda (µm), para los puntos y las curvas. */
void rt_lambda_rgb(double um, int night, double c[3]);

#endif
