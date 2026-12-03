/* Telescopium — apilar un video de star test (ver ststack.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "ststack.h"
#include "fft.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int cmpf(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

static int cmpd(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static double median_of(const float *v, size_t n, float *tmp)
{
    memcpy(tmp, v, sizeof(float) * n);
    qsort(tmp, n, sizeof(float), cmpf);
    return n % 2 ? tmp[n / 2] : 0.5 * (tmp[n / 2 - 1] + tmp[n / 2]);
}

static double dmedian(double *v, int n)
{
    qsort(v, (size_t)n, sizeof(double), cmpd);
    return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

/* centroide sobre el fondo (mediana) y por encima de max(6, 4σ); devuelve el flujo, 0 si no hay estrella */
static double centroid(const TsImage *im, float *tmp, double *cx, double *cy)
{
    size_t n = (size_t)im->w * im->h;
    double bg = median_of(im->px, n, tmp);
    for (size_t k = 0; k < n; k++) tmp[k] = (float)fabs(im->px[k] - bg);
    qsort(tmp, n, sizeof(float), cmpf);
    double mad = n % 2 ? tmp[n / 2] : 0.5 * (tmp[n / 2 - 1] + tmp[n / 2]);
    double noise = 1.4826 * mad > 1 ? 1.4826 * mad : 1;
    double thr = 4 * noise > 6 ? 4 * noise : 6;
    double s = 0, sx = 0, sy = 0;
    for (int y = 0; y < im->h; y++)
        for (int x = 0; x < im->w; x++) {
            double d = im->px[(size_t)y * im->w + x] - bg;
            if (d < thr) continue;
            s += d; sx += d * x; sy += d * y;
        }
    if (s <= 0) return 0;
    *cx = sx / s;
    *cy = sy / s;
    return s;
}

/* out[y][x] = in(y − dy, x − dx), bilineal, el borde extendido (como ndimage.shift order=1 mode="nearest") */
static void shift_add(const TsImage *in, double dy, double dx, double *acc, float *out)
{
    int w = in->w, h = in->h;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double sx = x - dx, sy = y - dy;
            if (sx < 0) sx = 0;
            if (sy < 0) sy = 0;
            if (sx > w - 1) sx = w - 1;
            if (sy > h - 1) sy = h - 1;
            int x0 = (int)sx, y0 = (int)sy;
            int x1 = x0 + 1 < w ? x0 + 1 : x0, y1 = y0 + 1 < h ? y0 + 1 : y0;
            double tx = sx - x0, ty = sy - y0;
            double v = (1 - tx) * (1 - ty) * in->px[(size_t)y0 * w + x0] + tx * (1 - ty) * in->px[(size_t)y0 * w + x1] +
                       (1 - tx) * ty * in->px[(size_t)y1 * w + x0] + tx * ty * in->px[(size_t)y1 * w + x1];
            if (acc) acc[(size_t)y * w + x] += v;
            if (out) out[(size_t)y * w + x] = (float)v;
        }
}

static int pow2(int n) { int p = 1; while (p < n) p <<= 1; return p; }

/* El desplazamiento (dy, dx) que lleva img sobre ref: pico de la correlación cruzada con refinamiento parabólico. */
static void xcorr_shift(const float *ref, const float *img, int w, int h, double *dy, double *dx)
{
    int W = pow2(w), H = pow2(h);
    float *a = calloc((size_t)2 * W * H, sizeof(float)), *b = calloc((size_t)2 * W * H, sizeof(float));
    *dy = *dx = 0;
    if (!a || !b) { free(a); free(b); return; }
    double ma = 0, mb = 0;
    for (size_t k = 0; k < (size_t)w * h; k++) { ma += ref[k]; mb += img[k]; }
    ma /= (double)w * h; mb /= (double)w * h;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            a[2 * ((size_t)y * W + x)] = (float)(ref[(size_t)y * w + x] - ma);
            b[2 * ((size_t)y * W + x)] = (float)(img[(size_t)y * w + x] - mb);
        }
    pm_fft2d(a, W, H, 0);
    pm_fft2d(b, W, H, 0);
    for (size_t k = 0; k < (size_t)W * H; k++) {          /* A · conj(B) */
        float ar = a[2 * k], ai = a[2 * k + 1], br = b[2 * k], bi = b[2 * k + 1];
        a[2 * k] = ar * br + ai * bi;
        a[2 * k + 1] = ai * br - ar * bi;
    }
    pm_fft2d(a, W, H, 1);
    size_t best = 0;
    for (size_t k = 1; k < (size_t)W * H; k++) if (a[2 * k] > a[2 * best]) best = k;
    int iy = (int)(best / W), ix = (int)(best % W);
#define CC(y, x) a[2 * ((size_t)(((y) + H) % H) * W + (((x) + W) % W))]
    double c = CC(iy, ix), ym = CC(iy - 1, ix), yp = CC(iy + 1, ix), xm = CC(iy, ix - 1), xp = CC(iy, ix + 1);
#undef CC
    double d1 = ym - 2 * c + yp, d2 = xm - 2 * c + xp;
    double sy = iy + (d1 != 0 ? 0.5 * (ym - yp) / d1 : 0), sx = ix + (d2 != 0 ? 0.5 * (xm - xp) / d2 : 0);
    if (sy > H / 2) sy -= H;
    if (sx > W / 2) sx -= W;
    *dy = sy;
    *dx = sx;
    free(a);
    free(b);
}

int ts_stack_ser(TsSer *s, int channel, double keep, TsImage *out, TsStackInfo *info,
                 void (*progress)(double, void *), void *ud, volatile int *cancel, char *err, int nerr)
{
    memset(info, 0, sizeof *info);
    memset(out, 0, sizeof *out);
    int n = s->n;
    TsImage f = { 0 };
    double *cx = malloc(sizeof(double) * n), *cy = malloc(sizeof(double) * n), *flux = malloc(sizeof(double) * n);
    double *tmpd = malloc(sizeof(double) * n);
    int *idx = malloc(sizeof(int) * n);
    float *tmp = NULL;
    double *acc = NULL;
    int ret = -1, binf = 1;
    if (!cx || !cy || !flux || !tmpd || !idx) { snprintf(err, (size_t)nerr, "sin memoria"); goto done; }
    for (int i = 0; i < n; i++) {
        if (cancel && *cancel) { snprintf(err, (size_t)nerr, "cancelado"); goto done; }
        flux[i] = 0;
        if (ts_ser_frame(s, i, channel, &f, &binf)) continue;
        if (!tmp) tmp = malloc(sizeof(float) * (size_t)f.w * f.h);
        if (!tmp) { snprintf(err, (size_t)nerr, "sin memoria"); goto done; }
        flux[i] = centroid(&f, tmp, &cx[i], &cy[i]);
        if (progress) progress(0.3 * (i + 1) / n, ud);
    }
    int nok = 0;
    for (int i = 0; i < n; i++) if (flux[i] > 0) idx[nok++] = i;
    if (nok < 1) { snprintf(err, (size_t)nerr, "no se encontró la estrella en el video"); goto done; }
    for (int k = 0; k < nok; k++) tmpd[k] = flux[idx[k]];
    double mflux = dmedian(tmpd, nok);
    for (int k = 0; k < nok; k++) tmpd[k] = cx[idx[k]];
    double mx = dmedian(tmpd, nok);
    for (int k = 0; k < nok; k++) tmpd[k] = cy[idx[k]];
    double my = dmedian(tmpd, nok);
    double *dist = malloc(sizeof(double) * (size_t)nok);
    if (!dist) { snprintf(err, (size_t)nerr, "sin memoria"); goto done; }
    for (int k = 0; k < nok; k++) tmpd[k] = dist[k] = hypot(cx[idx[k]] - mx, cy[idx[k]] - my);
    double mdist = dmedian(tmpd, nok);
    double lim = 3 * mdist + 1 > 3 ? 3 * mdist + 1 : 3;
    /* el movimiento del disco (desvío estándar de x e y) */
    double sxm = 0, sym = 0, sxx = 0, syy = 0;
    for (int k = 0; k < nok; k++) { sxm += cx[idx[k]]; sym += cy[idx[k]]; }
    sxm /= nok; sym /= nok;
    for (int k = 0; k < nok; k++) { sxx += pow(cx[idx[k]] - sxm, 2); syy += pow(cy[idx[k]] - sym, 2); }
    info->wander_px = hypot(sqrt(sxx / nok), sqrt(syy / nok));
    int ngood = 0;
    for (int k = 0; k < nok; k++)
        if (flux[idx[k]] > 0.6 * mflux && dist[k] < lim) idx[ngood++] = idx[k];
    free(dist);
    if (keep < 1 && ngood > 4) {
        /* de los buenos, la fracción de más flujo (transparencia pareja, menos arrastre) */
        int want = (int)lround(keep * ngood);
        if (want < 3) want = 3;
        for (int a = 0; a < ngood; a++)
            for (int b = a + 1; b < ngood; b++)
                if (flux[idx[b]] > flux[idx[a]]) { int t = idx[a]; idx[a] = idx[b]; idx[b] = t; }
        ngood = want;
        for (int a = 0; a < ngood; a++)          /* de vuelta en orden de tiempo */
            for (int b = a + 1; b < ngood; b++)
                if (idx[b] < idx[a]) { int t = idx[a]; idx[a] = idx[b]; idx[b] = t; }
    }
    if (ngood < 1) { snprintf(err, (size_t)nerr, "no quedaron cuadros que sirvan"); goto done; }
    int w = f.w, h = f.h;
    size_t np = (size_t)w * h;
    acc = calloc(np, sizeof(double));
    if (!acc) { snprintf(err, (size_t)nerr, "sin memoria"); goto done; }
    double tx = w / 2.0, ty = h / 2.0, pk = 0;
    for (int j = 0; j < ngood; j++) {
        int i = idx[j];
        if (ts_ser_frame(s, i, channel, &f, &binf)) continue;
        if (j < 20) { double m = ts_image_max(&f); if (m > pk) pk = m; }
        shift_add(&f, ty - cy[i], tx - cx[i], acc, NULL);
        if (progress) progress(0.3 + 0.35 * (j + 1) / ngood, ud);
        if (cancel && *cancel) { snprintf(err, (size_t)nerr, "cancelado"); goto done; }
    }
    float *ref = malloc(sizeof(float) * np), *fr = malloc(sizeof(float) * np);
    double *acc2 = calloc(np, sizeof(double));
    if (!ref || !fr || !acc2) { free(ref); free(fr); free(acc2); snprintf(err, (size_t)nerr, "sin memoria"); goto done; }
    for (size_t k = 0; k < np; k++) ref[k] = (float)(acc[k] / ngood);
    /* refinamiento: cada cuadro contra el primer apilado */
    double ss = 0;
    TsImage shifted = { w, h, fr, 0 };
    for (int j = 0; j < ngood; j++) {
        int i = idx[j];
        if (ts_ser_frame(s, i, channel, &f, &binf)) continue;
        shift_add(&f, ty - cy[i], tx - cx[i], NULL, fr);
        double dy, dx;
        xcorr_shift(ref, fr, w, h, &dy, &dx);
        if (fabs(dy) > 6 || fabs(dx) > 6) dy = dx = 0;
        ss += dy * dy + dx * dx;
        shift_add(&shifted, dy, dx, acc2, NULL);
        if (progress) progress(0.65 + 0.33 * (j + 1) / ngood, ud);
        if (cancel && *cancel) { free(ref); free(fr); free(acc2); snprintf(err, (size_t)nerr, "cancelado"); goto done; }
    }
    if (ts_image_alloc(out, w, h)) { free(ref); free(fr); free(acc2); snprintf(err, (size_t)nerr, "sin memoria"); goto done; }
    double top = 0;
    for (size_t k = 0; k < np; k++) { acc2[k] /= ngood; if (acc2[k] > top) top = acc2[k]; }
    if (top <= 0) top = 1;
    for (size_t k = 0; k < np; k++) out->px[k] = (float)(acc2[k] / top * 60000.0);
    out->maxval = 65535;
    free(ref); free(fr); free(acc2);
    info->frames = n;
    info->used = ngood;
    info->rejected = n - ngood;
    info->peak = pk;
    info->binf = binf;
    info->refine_rms_px = sqrt(ss / ngood);
    if (progress) progress(1.0, ud);
    ret = 0;
done:
    ts_image_free(&f);
    free(cx); free(cy); free(flux); free(tmpd); free(idx); free(tmp); free(acc);
    return ret;
}
