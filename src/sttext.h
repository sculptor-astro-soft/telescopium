/* Telescopium — los textos del star test que comparten la ventana, el informe y la línea de comandos: los avisos,
 * los nombres de los términos y el renglón principal del resultado.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_STTEXT_H
#define TS_STTEXT_H

#include <stddef.h>
#include "../core/studies.h"

const char *st_zname(int noll);                       /* «astigmatismo 45°»… traducido */
void st_warning_text(const TsStWarn *w, double lambda_nm, char *out, size_t n);
/* «Strehl 0,969 sin coma (0,937 con coma) · RMS λ/36 · …», con marcado de Pango. */
void st_headline(const TsStudy *s, char *out, size_t n);

#endif
