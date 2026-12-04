/* Telescopium — informes en PDF.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_REPORT_H
#define TS_REPORT_H

#include "draw.h"
#include "sim.h"
#include "../core/studies.h"

/* El informe de una simulación (tres páginas A4). 1 si se pudo escribir. */
int ts_report_simulation(const char *path, const TsStudy *st, const Sim *s, const DrawOpts *base);

/* El informe de un star test: los datos, el resultado, los Zernike y el ajuste; el frente de onda, el star test y la
 * MTF del telescopio con esas aberraciones (s: la simulación con ellas). r con las imágenes del ajuste. */
int ts_report_startest(const char *path, const TsStudy *st, const TsStResult *r, const Sim *s, const DrawOpts *base);

/* El informe de una medición de seeing. */
int ts_report_seeing(const char *path, const TsStudy *st, const TsSeePlot *p, const DrawOpts *base);

/* La ficha de un instrumento: una página A4 (595 × 842 pt). Se dibuja igual en la ventana y en el PDF.
 * perfect: la simulación del instrumento sin aberraciones (para la figura de difracción y la energía encerrada). */
#include "../core/sheet.h"
void ts_sheet_page(cairo_t *cr, const TsScope *sc, const TsSheetIn *in, const TsSheet *sh, const Sim *perfect,
                   const DrawOpts *base);
int  ts_report_sheet(const char *path, const TsScope *sc, const TsSheetIn *in, const TsSheet *sh, const Sim *perfect,
                     const DrawOpts *base);

/* El informe de un sistema óptico: 2 páginas (el sistema y sus números; los puntos, los abanicos y el frente de onda). */
#include "../core/rtplot.h"
void ts_system_page(cairo_t *cr, int page, const RtPlot *p, const char *notes);
int  ts_report_system(const char *path, const RtPlot *p, const char *notes);
#define TS_SYSTEM_PAGES 2

#endif
