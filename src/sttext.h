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

/* El nombre de un estudio para mostrar: los nombres automáticos («Simulación de difracción — Refractor») se guardan
 * en español y se muestran en el idioma de la aplicación; los que puso el usuario, tal cual. */
void study_name(const TsStudy *s, char *out, size_t n);

/* «Seeing 1,59″ a 500 nm (1,46″ al cenit) · r0 6,3 cm · Antoniadi III · Pickering 7 · τ0 2,6 ms», con marcado. */
void see_headline(const TsStudy *s, char *out, size_t n);
/* Fecha y hora UTC de un día juliano: «2026-12-03 23:41 UTC»; vacío si jd ≤ 0. */
void jd_text(double jd, char *out, size_t n);

#endif
