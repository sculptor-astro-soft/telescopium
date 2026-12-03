/* Telescopium — FFT 2D compleja en el lugar (de Photometria, por Planetographia).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_FFT_H
#define TS_FFT_H
/* Datos intercalados (re, im); nx y ny potencias de 2. La inversa divide por nx·ny. 0 o −1 sin memoria. */
int pm_fft2d(float *d, int nx, int ny, int inverse);
#endif
