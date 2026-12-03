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

#endif
