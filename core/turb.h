/* Telescopium — la turbulencia simulada: pantallas de fase de Kolmogorov para un cuadro instantáneo y la MTF
 * atmosférica de una exposición larga (con el temblor, o recentrada como un apilado).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. Sin GTK ni GLib.
 *
 * El seeing se da como la FWHM de una exposición larga a 500 nm: r0 = 0,98·λ/FWHM. r0 crece como λ^(6/5); la
 * diferencia de camino que mete la atmósfera no depende de λ (en ondas, va como 1/λ).
 *
 * La pantalla: el método de la FFT con el espectro Φ(f) = 0,023·r0^(−5/3)·f^(−11/3) sobre una grilla cuatro veces
 * más grande que la pupila, más tres niveles de subarmónicos para las frecuencias bajas que la grilla no tiene
 * (Lane, Glindemann y Dainty 1992; Johansson y Gavel 1994; como en Schmidt, «Numerical simulation of optical wave
 * propagation», 2010).
 *
 * La exposición larga: la OTF del telescopio por exp(−3,44·(r/r0)^(5/3)) con r = λf la separación en la pupila
 * (Fried 1966); recentrada (el temblor quitado cuadro a cuadro), por exp(−3,44·(r/r0)^(5/3)·(1 − (r/D)^(1/3))).
 */
#ifndef TS_TURB_H
#define TS_TURB_H

double ts_r0_mm(double seeing_arcsec);                    /* r0 a 500 nm */
double ts_r0_at(double r0_500_mm, double lambda_nm);      /* r0 a otra longitud de onda */
double ts_seeing_at(double seeing_500, double lambda_nm); /* la FWHM a otra longitud de onda (λ^(−1/5)) */

/* Una pantalla de dp×dp sobre la abertura D: diferencia de camino en nm, sin pistón; sin inclinación si notilt (con
 * amp, la pupila, para el ajuste). 0 si salió bien. */
int ts_kolmo_screen(float *opd_nm, int dp, double D_mm, double r0_500_mm, int seed, const float *amp, int notilt);

/* La exposición larga: img (n×n, píxel dp/n λ/D, centro en n/2) convolucionada con la atmósfera de r0 (a la λ de la
 * imagen). recentered: sin el temblor. 0 si salió bien. */
int ts_atm_blur(float *img, int n, int dp, double D_mm, double r0_mm, int recentered);

#endif
