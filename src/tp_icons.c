/* Telescopium — íconos propios de la barra de herramientas (24×24, Cairo).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Criterio de la familia (docs de diseño): trazos de 1–1,5 px, tinta casi negra, verde para detección y ajustes,
 * naranja para medir y marcar, azul para catálogo y grilla. La visión nocturna es la misma luna roja de las otras
 * apps. */
#include "tp_icons.h"
#include "sculptor_icons.h"

#include <math.h>

#define INK 0.1, 0.1, 0.15
#define GREEN 0.1, 0.55, 0.2
#define ORANGE 0.95, 0.5, 0.1
#define BLUE 0.2, 0.4, 0.9

static void disk(cairo_t *cr, double x, double y, double r)
{
    cairo_new_sub_path(cr);
    cairo_arc(cr, x, y, r, 0, 2 * M_PI);
}

/* En foco: el disco de Airy y dos anillos. */
static void icon_focus(cairo_t *cr)
{
    cairo_set_source_rgb(cr, INK);
    disk(cr, 12, 12, 3);
    cairo_fill(cr);
    cairo_set_line_width(cr, 1.2);
    disk(cr, 12, 12, 6.5);
    cairo_stroke(cr);
    cairo_set_line_width(cr, 1);
    cairo_set_source_rgba(cr, INK, 0.55);
    disk(cr, 12, 12, 10);
    cairo_stroke(cr);
}

/* Una figura desenfocada: el disco con sus anillos de Fresnel. */
static void donut(cairo_t *cr, double x, double y, double r, double eps)
{
    cairo_set_source_rgb(cr, INK);
    cairo_set_line_width(cr, 1.2);
    disk(cr, x, y, r);
    cairo_stroke(cr);
    cairo_set_line_width(cr, 0.8);
    disk(cr, x, y, r * 0.62);
    cairo_stroke(cr);
    if (eps > 0) { disk(cr, x, y, r * eps); cairo_fill(cr); }
}

/* Star test: intra, foco y extra en fila. */
static void icon_startest(cairo_t *cr)
{
    donut(cr, 4.5, 12, 4, 0.3);
    cairo_set_source_rgb(cr, ORANGE);
    disk(cr, 12, 12, 1.8);
    cairo_fill(cr);
    donut(cr, 19.5, 12, 4, 0.3);
}

/* El frente de onda: la pupila con curvas de nivel. */
static void icon_wave(cairo_t *cr)
{
    cairo_save(cr);
    disk(cr, 12, 12, 9.5);
    cairo_clip(cr);
    cairo_set_source_rgb(cr, BLUE);
    cairo_set_line_width(cr, 1.1);
    for (int k = -2; k <= 2; k++) {
        cairo_move_to(cr, 1, 12 + 3.6 * k);
        cairo_curve_to(cr, 7, 12 + 3.6 * k - 3, 17, 12 + 3.6 * k + 3, 23, 12 + 3.6 * k);
        cairo_stroke(cr);
    }
    cairo_restore(cr);
    cairo_set_source_rgb(cr, INK);
    cairo_set_line_width(cr, 1.3);
    disk(cr, 12, 12, 9.5);
    cairo_stroke(cr);
}

static void axes(cairo_t *cr)
{
    cairo_set_source_rgb(cr, INK);
    cairo_set_line_width(cr, 1.2);
    cairo_move_to(cr, 3.5, 2.5);
    cairo_line_to(cr, 3.5, 20.5);
    cairo_line_to(cr, 22, 20.5);
    cairo_stroke(cr);
}

/* MTF: el contraste cae con la frecuencia. */
static void icon_mtf(cairo_t *cr)
{
    axes(cr);
    cairo_set_source_rgb(cr, ORANGE);
    cairo_set_line_width(cr, 1.5);
    cairo_move_to(cr, 4, 4);
    cairo_curve_to(cr, 9, 7, 13, 15, 20, 19.5);
    cairo_stroke(cr);
}

/* Energía encerrada: sube rápido y se aplana. */
static void icon_ee(cairo_t *cr)
{
    axes(cr);
    cairo_set_source_rgb(cr, GREEN);
    cairo_set_line_width(cr, 1.5);
    cairo_move_to(cr, 4, 20);
    cairo_curve_to(cr, 7, 6, 10, 5, 21, 4.5);
    cairo_stroke(cr);
}

/* El ajuste: una figura extrafocal real (punteada) y el modelo encima (anillo lleno). */
static void icon_fit(cairo_t *cr)
{
    cairo_set_source_rgb(cr, INK);
    cairo_set_line_width(cr, 3);
    double dash[] = { 2, 2 };
    cairo_set_dash(cr, dash, 2, 0);
    cairo_arc(cr, 12, 12, 8, 0, 2 * M_PI);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    cairo_set_source_rgb(cr, GREEN);
    cairo_set_line_width(cr, 1.3);
    cairo_arc(cr, 12, 12, 8, 0, 2 * M_PI);
    cairo_stroke(cr);
    cairo_arc(cr, 12, 12, 3, 0, 2 * M_PI);
    cairo_stroke(cr);
}

/* Ronchi: la pupila con bandas un poco curvadas. */
static void icon_ronchi(cairo_t *cr)
{
    cairo_save(cr);
    cairo_arc(cr, 12, 12, 9, 0, 2 * M_PI);
    cairo_clip(cr);
    cairo_set_source_rgb(cr, INK);
    for (int k = -2; k <= 2; k++) {
        double x = 12 + k * 4.2, sg = k > 0 ? 1 : k < 0 ? -1 : 0;
        cairo_move_to(cr, x - 1, 2);
        cairo_curve_to(cr, x + 1.2 * sg, 9, x + 1.2 * sg, 15, x - 1, 22);
        cairo_line_to(cr, x + 1, 22);
        cairo_curve_to(cr, x + 3.2 * sg * 0.9, 15, x + 3.2 * sg * 0.9, 9, x + 1, 2);
        cairo_close_path(cr);
        cairo_fill(cr);
    }
    cairo_restore(cr);
    cairo_set_source_rgb(cr, GREEN);
    cairo_set_line_width(cr, 1.3);
    cairo_arc(cr, 12, 12, 9, 0, 2 * M_PI);
    cairo_stroke(cr);
}

/* Un instrumento: el tubo de un refractor con su objetivo. */
static void icon_scope(cairo_t *cr)
{
    cairo_save(cr);
    cairo_translate(cr, 12, 12);
    cairo_rotate(cr, -0.5);
    cairo_set_source_rgb(cr, INK);
    cairo_set_line_width(cr, 1.2);
    cairo_rectangle(cr, -9, -3, 15, 6);
    cairo_stroke(cr);
    cairo_rectangle(cr, 6, -1.8, 4, 3.6);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, BLUE);
    cairo_rectangle(cr, -10.5, -3.6, 2, 7.2);
    cairo_fill(cr);
    cairo_restore(cr);
    cairo_set_source_rgb(cr, INK);
    cairo_set_line_width(cr, 1.1);
    cairo_move_to(cr, 11, 14); cairo_line_to(cr, 7, 22);
    cairo_move_to(cr, 11, 14); cairo_line_to(cr, 15, 22);
    cairo_stroke(cr);
}

/* Perfecto: el disco de Airy limpio, en verde. */
static void icon_perfect(cairo_t *cr)
{
    cairo_set_source_rgb(cr, GREEN);
    disk(cr, 12, 12, 3.2);
    cairo_fill(cr);
    cairo_set_line_width(cr, 1.2);
    disk(cr, 12, 12, 7);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, INK);
    cairo_set_line_width(cr, 1.4);
    cairo_move_to(cr, 15, 20); cairo_line_to(cr, 18, 23); cairo_line_to(cr, 23.5, 15.5);
    cairo_stroke(cr);
}

/* Un informe: la hoja con el borde doblado y dos renglones. */
static void icon_pdf(cairo_t *cr)
{
    cairo_set_source_rgb(cr, INK);
    cairo_set_line_width(cr, 1.2);
    cairo_move_to(cr, 5.5, 2.5); cairo_line_to(cr, 14.5, 2.5); cairo_line_to(cr, 19.5, 7.5);
    cairo_line_to(cr, 19.5, 21.5); cairo_line_to(cr, 5.5, 21.5); cairo_close_path(cr);
    cairo_stroke(cr);
    cairo_move_to(cr, 14.5, 2.5); cairo_line_to(cr, 14.5, 7.5); cairo_line_to(cr, 19.5, 7.5);
    cairo_stroke(cr);
    cairo_set_source_rgb(cr, ORANGE);
    cairo_set_line_width(cr, 1.0);
    for (int k = 0; k < 3; k++) { cairo_move_to(cr, 8, 11.5 + 3 * k); cairo_line_to(cr, 17, 11.5 + 3 * k); }
    cairo_stroke(cr);
}

static void icon_night(cairo_t *cr)
{
    cairo_set_source_rgb(cr, 0.75, 0.05, 0.05);
    disk(cr, 12, 12, 8.5);
    cairo_fill(cr);
    cairo_set_source_rgb(cr, 0.1, 0, 0);
    disk(cr, 15.5, 9.5, 7);
    cairo_fill(cr);
}

void tp_icons_init(void)
{
    static const SculptorIcon I[] = {
        { "tp-focus", icon_focus }, { "tp-startest", icon_startest }, { "tp-wave", icon_wave },
        { "tp-mtf", icon_mtf }, { "tp-ee", icon_ee }, { "tp-fit", icon_fit }, { "tp-ronchi", icon_ronchi }, { "tp-scope", icon_scope }, { "tp-perfect", icon_perfect }, { "tp-pdf", icon_pdf },
        { "tp-night", icon_night },
    };
    sculptor_icons_add(I, (int)(sizeof I / sizeof *I));
}
