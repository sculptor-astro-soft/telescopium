/* Telescopium — la turbulencia simulada (ver turb.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "turb.h"
#include "optics.h"
#include "fft.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

#define RAD_AS 206264.806

double ts_r0_mm(double seeing_arcsec)
{
    return seeing_arcsec > 0 ? 0.98 * 500e-6 / (seeing_arcsec / RAD_AS) : 0;
}

double ts_r0_at(double r0_500_mm, double lambda_nm) { return r0_500_mm * pow(lambda_nm / 500, 1.2); }
double ts_seeing_at(double seeing_500, double lambda_nm) { return seeing_500 * pow(lambda_nm / 500, -0.2); }

static double psd(double f, double r0)   /* rad² m²… en las unidades de r0 y f (mm y ciclos/mm) */
{
    return f > 0 ? 0.023 * pow(r0, -5.0 / 3) * pow(f, -11.0 / 3) : 0;
}

/* El espectro promediado sobre una celda de lado d centrada en (fx, fy): cerca del origen f^(−11/3) es tan empinado
 * que el valor del centro subestima la integral de la celda (la pantalla saldría un 10–15 % más suave). */
static double psd_cell(double fx, double fy, double d, double r0)
{
    const int S = 8;
    double s = 0;
    for (int j = 0; j < S; j++)
        for (int i = 0; i < S; i++) s += psd(hypot(fx + ((i + 0.5) / S - 0.5) * d, fy + ((j + 0.5) / S - 0.5) * d), r0);
    return s / (S * S);
}

int ts_kolmo_screen(float *opd_nm, int dp, double D_mm, double r0_500_mm, int seed, const float *amp, int notilt)
{
    int N = 1;
    while (N < 4 * dp) N <<= 1;
    double dx = D_mm / dp, L = N * dx, df = 1 / L;
    float *d = calloc((size_t)2 * N * N, sizeof(float));
    if (!d) return -1;
    TsRng rg;
    ts_rng_seed(&rg, (unsigned long long)seed * 7919 + 13);
    for (int y = 0; y < N; y++)
        for (int x = 0; x < N; x++) {
            int kx = x <= N / 2 ? x : x - N, ky = y <= N / 2 ? y : y - N;
            double fx = kx * df, fy = ky * df;
            double p = (kx || ky) && abs(kx) <= 4 && abs(ky) <= 4 ? psd_cell(fx, fy, df, r0_500_mm) : psd(hypot(fx, fy), r0_500_mm);
            double a = sqrt(p) * df;
            size_t k = 2 * ((size_t)y * N + x);
            d[k] = (float)(ts_rng_gauss(&rg) * a);
            d[k + 1] = (float)(ts_rng_gauss(&rg) * a);
        }
    /* Σ c·e^{+2πi f·x}: la inversa divide por N², se lo devuelvo */
    if (pm_fft2d(d, N, N, 1)) { free(d); return -1; }
    int o = N / 2 - dp / 2;
    double *ph = malloc(sizeof(double) * (size_t)dp * dp);
    if (!ph) { free(d); return -1; }
    for (int j = 0; j < dp; j++)
        for (int i = 0; i < dp; i++) ph[j * dp + i] = d[2 * ((size_t)(j + o) * N + (i + o))] * (double)N * N;
    free(d);
    /* subarmónicos: tres niveles de 3×3 frecuencias, cada uno un tercio del anterior */
    double *lo = calloc((size_t)dp * dp, sizeof(double));
    if (!lo) { free(ph); return -1; }
    for (int p = 1; p <= 3; p++) {
        double dfp = df / pow(3, p);
        for (int b = -1; b <= 1; b++)
            for (int a = -1; a <= 1; a++) {
                if (!a && !b) continue;
                /* entre el valor del centro y el de la celda: así la función de estructura queda a ±3 % de
                 * 6,88·(r/r0)^(5/3) de un píxel a la abertura (comprobado en las pruebas) */
                double fx = a * dfp, fy = b * dfp;
                double p = 0.5 * (psd(hypot(fx, fy), r0_500_mm) + psd_cell(fx, fy, dfp, r0_500_mm)), amp_ = sqrt(p) * dfp;
                double cr = ts_rng_gauss(&rg) * amp_, ci = ts_rng_gauss(&rg) * amp_;
                for (int j = 0; j < dp; j++)
                    for (int i = 0; i < dp; i++) {
                        double x = (i - dp / 2.0) * dx, y = (j - dp / 2.0) * dx, t = 2 * M_PI * (fx * x + fy * y);
                        lo[j * dp + i] += cr * cos(t) - ci * sin(t);
                    }
            }
    }
    double mean = 0;
    for (int k = 0; k < dp * dp; k++) mean += lo[k];
    mean /= (double)dp * dp;
    /* radianes a 500 nm → nm de camino */
    for (int k = 0; k < dp * dp; k++) opd_nm[k] = (float)((ph[k] + lo[k] - mean) * 500 / (2 * M_PI));
    free(ph);
    free(lo);
    if (amp) {
        if (notilt) ts_remove_tilt(opd_nm, amp, dp);
        else {
            double s = 0, w = 0;
            for (int k = 0; k < dp * dp; k++) { s += amp[k] * opd_nm[k]; w += amp[k]; }
            if (w > 0) for (int k = 0; k < dp * dp; k++) opd_nm[k] -= (float)(s / w);
        }
    }
    return 0;
}

int ts_atm_blur(float *img, int n, int dp, double D_mm, double r0_mm, int recentered)
{
    if (r0_mm <= 0) return 0;
    float *d = calloc((size_t)2 * n * n, sizeof(float));
    if (!d) return -1;
    /* el centro óptico en (n/2, n/2): la fase de la OTF no importa porque el filtro es real y par */
    for (size_t k = 0; k < (size_t)n * n; k++) d[2 * k] = img[k];
    if (pm_fft2d(d, n, n, 0)) { free(d); return -1; }
    double px = D_mm / dp;                 /* un índice de frecuencia = un píxel de la pupila */
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            double kx = x <= n / 2 ? x : x - n, ky = y <= n / 2 ? y : y - n, r = hypot(kx, ky) * px;
            double e = 3.44 * pow(r / r0_mm, 5.0 / 3);
            if (recentered) {
                double c = 1 - pow(r / D_mm, 1.0 / 3);
                e *= c > 0 ? c : 0;
            }
            double g = exp(-e);
            size_t k = 2 * ((size_t)y * n + x);
            d[k] *= (float)g;
            d[k + 1] *= (float)g;
        }
    if (pm_fft2d(d, n, n, 1)) { free(d); return -1; }
    for (size_t k = 0; k < (size_t)n * n; k++) img[k] = d[2 * k] > 0 ? d[2 * k] : 0;
    free(d);
    return 0;
}
