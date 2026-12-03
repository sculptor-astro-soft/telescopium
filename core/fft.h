/* Telescopium — FFT 2D compleja en el lugar (de Photometria, por Planetographia).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_FFT_H
#define TS_FFT_H
/* Datos intercalados (re, im); nx y ny potencias de 2. La inversa divide por nx·ny. 0 o −1 sin memoria. */
int pm_fft2d(float *d, int nx, int ny, int inverse);
/* FFT 1D de n complejos de double intercalados (n potencia de 2); la inversa divide por n. */
int ts_fft1d(double *d, int n, int inverse);
#endif
