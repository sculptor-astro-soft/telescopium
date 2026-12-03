/* Telescopium — videos SER (ver ser.h). Como SerSource y to_mono de seeing_tau0.py.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#define _FILE_OFFSET_BITS 64
#include "ser.h"

#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#define HDR 178

static int32_t le32(const unsigned char *p) { return (int32_t)(p[0] | (p[1] << 8) | (p[2] << 16) | ((uint32_t)p[3] << 24)); }
static int64_t le64(const unsigned char *p)
{
    uint64_t v = 0;
    for (int i = 7; i >= 0; i--) v = (v << 8) | p[i];
    return (int64_t)v;
}

void ts_ser_close(TsSer *s)
{
    if (s->f) fclose(s->f);
    free(s->t); free(s->offx); free(s->offy);
    memset(s, 0, sizeof *s);
}

int ts_ser_open(TsSer *s, const char *path, int bigendian, char *err, int nerr)
{
    memset(s, 0, sizeof *s);
    s->f = fopen(path, "rb");
    if (!s->f) { snprintf(err, (size_t)nerr, "no se puede abrir"); return -1; }
    unsigned char h[HDR];
    if (fread(h, 1, HDR, s->f) != HDR || memcmp(h, "LUCAM-RECORDER", 14)) {
        snprintf(err, (size_t)nerr, "no es un archivo SER");
        ts_ser_close(s);
        return -1;
    }
    s->color = le32(h + 18);
    s->w = le32(h + 26);
    s->h = le32(h + 30);
    s->depth = le32(h + 34);
    int n = le32(h + 38);
    s->planes = (s->color == 100 || s->color == 101) ? 3 : 1;
    s->bpp = s->depth <= 8 ? 1 : 2;
    s->bigendian = bigendian;
    static const char *BAY[] = { "RGGB", "GRBG", "GBRG", "BGGR" };
    if (s->color >= 8 && s->color <= 11) snprintf(s->bayer, sizeof s->bayer, "%s", BAY[s->color - 8]);
    if (s->w <= 0 || s->h <= 0 || n <= 0) { snprintf(err, (size_t)nerr, "SER vacío"); ts_ser_close(s); return -1; }
    struct stat st;
    fstat(fileno(s->f), &st);
    long long fb = (long long)s->w * s->h * s->planes * s->bpp;
    long long avail = (st.st_size - HDR) / fb;
    if (avail < n) n = (int)avail;
    s->n = n;
    if (n < 1) { snprintf(err, (size_t)nerr, "SER sin cuadros"); ts_ser_close(s); return -1; }
    /* marcas de tiempo al final: n enteros de 64 bits, en unidades de 100 ns desde el año 1 */
    long long off = HDR + (long long)n * fb;
    if (st.st_size >= off + 8LL * n && n > 2) {
        unsigned char *b = malloc(8 * (size_t)n);
        int64_t *ts = malloc(sizeof(int64_t) * (size_t)n);
        if (b && ts && !fseeko(s->f, off, SEEK_SET) && fread(b, 8, (size_t)n, s->f) == (size_t)n) {
            int ok = 1;
            for (int i = 0; i < n; i++) ts[i] = le64(b + 8 * i);
            for (int i = 1; i < n && ok; i++) ok = ts[i] > ts[i - 1];
            if (ok) {
                s->t = malloc(sizeof(double) * (size_t)n);
                if (s->t) for (int i = 0; i < n; i++) s->t[i] = (ts[i] - ts[0]) * 1e-7;
                s->start_jd = 1721425.5 + ts[0] * 1e-7 / 86400.0;
            }
        }
        free(b);
        free(ts);
    }
    if (!s->start_jd) {
        int64_t d = le64(h + 170);
        if (d > 0) s->start_jd = 1721425.5 + d * 1e-7 / 86400.0;
    }
    /* <video>.roi.csv: cuadro, x0, y0 de la ventana de grabación que sigue a una estrella sin seguimiento */
    char side[1200];
    snprintf(side, sizeof side, "%s", path);
    char *dot = strrchr(side, '.');
    if (dot) {
        strcpy(dot, ".roi.csv");
        FILE *c = fopen(side, "r");
        if (c) {
            s->offx = calloc((size_t)n, sizeof(double));
            s->offy = calloc((size_t)n, sizeof(double));
            char *have = calloc((size_t)n, 1);
            char line[256];
            if (s->offx && s->offy && have) {
                if (!fgets(line, sizeof line, c)) line[0] = 0;      /* encabezado */
                while (fgets(line, sizeof line, c)) {
                    int i; double x, y;
                    if (sscanf(line, "%d,%lf,%lf", &i, &x, &y) == 3 && i >= 0 && i < n) { s->offx[i] = x; s->offy[i] = y; have[i] = 1; }
                }
                for (int i = 1; i < n; i++) if (!have[i]) { s->offx[i] = s->offx[i - 1]; s->offy[i] = s->offy[i - 1]; }
            }
            free(have);
            fclose(c);
        }
    }
    if (s->bpp == 1) s->maxval = 255;
    else {
        TsImage im = { 0 };
        int b;
        s->maxval = 65535;
        double full = (1 << s->depth) - 1;
        if (!ts_ser_frame(s, 0, TS_CH_G, &im, &b)) s->maxval = ts_image_max(&im) <= full ? full : 65535;
        ts_image_free(&im);
    }
    return 0;
}

int ts_ser_frame(TsSer *s, int i, int channel, TsImage *im, int *binf)
{
    if (i < 0 || i >= s->n) return -1;
    size_t np = (size_t)s->w * s->h * s->planes;
    unsigned char *raw = malloc(np * s->bpp);
    if (!raw) return -1;
    long long fb = (long long)np * s->bpp;
    if (fseeko(s->f, HDR + (long long)i * fb, SEEK_SET) || fread(raw, s->bpp, np, s->f) != np) { free(raw); return -1; }
#define PX(k) (s->bpp == 1 ? (double)raw[k] : s->bigendian ? (double)((raw[2 * (k)] << 8) | raw[2 * (k) + 1]) \
                                                          : (double)(raw[2 * (k)] | (raw[2 * (k) + 1] << 8)))
    int bin = s->bayer[0] ? 2 : 1;
    int w = s->w / bin, h = s->h / bin;
    if (!im->px || im->w != w || im->h != h) {
        ts_image_free(im);
        if (ts_image_alloc(im, w, h)) { free(raw); return -1; }
    }
    im->maxval = s->maxval;
    if (s->planes == 3) {
        int c = channel == TS_CH_R ? 0 : channel == TS_CH_B ? 2 : 1;
        if (s->color == 101 && channel != TS_CH_G && channel != TS_CH_MEAN) c = 2 - c;   /* BGR */
        for (size_t k = 0; k < (size_t)w * h; k++)
            im->px[k] = channel == TS_CH_MEAN ? (float)((PX(3 * k) + PX(3 * k + 1) + PX(3 * k + 2)) / 3)
                                              : (float)PX(3 * k + c);
    } else if (bin == 2) {
        /* cada 2×2 de la matriz de Bayer: el promedio de los del canal elegido (o de los cuatro) */
        char want = channel == TS_CH_R ? 'R' : channel == TS_CH_B ? 'B' : 'G';
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                double acc = 0;
                int cnt = 0;
                for (int q = 0; q < 4; q++) {
                    size_t k = (size_t)(2 * y + q / 2) * s->w + 2 * x + q % 2;
                    if (channel == TS_CH_MEAN || s->bayer[q] == want) { acc += PX(k); cnt++; }
                }
                im->px[(size_t)y * w + x] = (float)(acc / (cnt ? cnt : 1));
            }
    } else {
        for (size_t k = 0; k < (size_t)w * h; k++) im->px[k] = (float)PX(k);
    }
#undef PX
    free(raw);
    if (binf) *binf = bin;
    return 0;
}
