/* Telescopium — informes en PDF.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_REPORT_H
#define TS_REPORT_H

#include "draw.h"
#include "sim.h"
#include "../core/studies.h"

/* El informe de una simulación (tres páginas A4). 1 si se pudo escribir. */
int ts_report_simulation(const char *path, const TsStudy *st, const Sim *s, const DrawOpts *base);

#endif
