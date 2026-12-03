/* Telescopium — abrir imágenes y videos para el star test (ver imgload.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "imgload.h"
#include "i18n.h"
#include "../core/ser.h"
#include "../core/ststack.h"

#include <gdk-pixbuf/gdk-pixbuf.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>
#include <stdlib.h>
#include <ctype.h>
#include <sys/stat.h>

static int ext_is(const char *path, const char *const *exts)
{
    const char *d = strrchr(path, '.');
    if (!d) return 0;
    for (int i = 0; exts[i]; i++) if (!strcasecmp(d + 1, exts[i])) return 1;
    return 0;
}

int ts_is_ser(const char *path)
{
    static const char *const E[] = { "ser", NULL };
    return ext_is(path, E);
}

int ts_image_load(const char *path, int channel, TsImage *im, char *err, int nerr)
{
    static const char *const FITS[] = { "fit", "fits", "fts", NULL }, *const PNG[] = { "png", NULL };
    memset(im, 0, sizeof *im);
    if (ext_is(path, FITS)) return ts_fits_read(path, channel, im, err, nerr);
    if (ext_is(path, PNG)) return ts_png_read(path, channel, im, err, nerr);
    GError *ge = NULL;
    GdkPixbuf *pb = gdk_pixbuf_new_from_file(path, &ge);
    if (!pb) {
        snprintf(err, (size_t)nerr, "%s", ge ? ge->message : _("no se puede leer"));
        if (ge) g_error_free(ge);
        return -1;
    }
    int w = gdk_pixbuf_get_width(pb), h = gdk_pixbuf_get_height(pb), nc = gdk_pixbuf_get_n_channels(pb);
    int rs = gdk_pixbuf_get_rowstride(pb);
    const guchar *px = gdk_pixbuf_get_pixels(pb);
    if (ts_image_alloc(im, w, h)) { g_object_unref(pb); snprintf(err, (size_t)nerr, _("sin memoria")); return -1; }
    im->maxval = 255;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            const guchar *p = px + (size_t)y * rs + (size_t)x * nc;
            double v = nc < 3 ? p[0] : channel == TS_CH_MEAN ? (p[0] + p[1] + p[2]) / 3.0
                     : p[channel == TS_CH_R ? 0 : channel == TS_CH_B ? 2 : 1];
            im->px[(size_t)y * w + x] = (float)v;
        }
    g_object_unref(pb);
    return 0;
}

int ts_input_load(const char *path, int channel, TsImage *im, char *info, int ninfo,
                  void (*progress)(double, void *), void *ud, volatile int *cancel, char *err, int nerr)
{
    if (info && ninfo) info[0] = 0;
    if (!ts_is_ser(path)) {
        int r = ts_image_load(path, channel, im, err, nerr);
        if (progress) progress(1, ud);
        return r;
    }
    TsSer s;
    if (ts_ser_open(&s, path, 0, err, nerr)) return -1;
    TsStackInfo si;
    int r = ts_stack_ser(&s, channel, 0.8, im, &si, progress, ud, cancel, err, nerr);
    if (!r) {
        /* el apilado viene normalizado: la saturación se mira en los cuadros */
        if (si.peak >= 0.995 * s.maxval) im->maxval = 1;   /* así ts_st_fit avisa */
        if (si.binf > 1) {
            /* con Bayer cada 2×2 es un píxel: el píxel efectivo es el doble; se recupera el tamaño repitiendo */
            TsImage big;
            if (!ts_image_alloc(&big, im->w * 2, im->h * 2)) {
                for (int y = 0; y < big.h; y++)
                    for (int x = 0; x < big.w; x++) big.px[(size_t)y * big.w + x] = im->px[(size_t)(y / 2) * im->w + x / 2];
                big.maxval = im->maxval;
                ts_image_free(im);
                *im = big;
            }
        }
        if (info)
            snprintf(info, (size_t)ninfo, _("SER: %d de %d cuadros apilados%s; el disco se movía %.1f px"), si.used, si.frames,
                     s.bayer[0] ? _(" (Bayer)") : "", si.wander_px);
    }
    ts_ser_close(&s);
    return r;
}

/* ---------- una carpeta de cuadros ---------- */

typedef struct {
    char **files;
    int n;
} DirFrames;

static int natural_cmp(const void *pa, const void *pb)
{
    const char *a = *(char *const *)pa, *b = *(char *const *)pb;
    while (*a && *b) {
        if (isdigit((unsigned char)*a) && isdigit((unsigned char)*b)) {
            unsigned long long x = strtoull(a, (char **)&a, 10), y = strtoull(b, (char **)&b, 10);
            if (x != y) return x < y ? -1 : 1;
            continue;
        }
        int ca = tolower((unsigned char)*a), cb = tolower((unsigned char)*b);
        if (ca != cb) return ca - cb;
        a++; b++;
    }
    return (unsigned char)*a - (unsigned char)*b;
}

static int dir_get(void *ud, int i, int channel, TsImage *im)
{
    DirFrames *d = ud;
    char err[200];
    if (i < 0 || i >= d->n) return -1;
    ts_image_free(im);
    return ts_image_load(d->files[i], channel, im, err, sizeof err);
}

static int ser_frames_get(void *ud, int i, int channel, TsImage *im)
{
    int b;
    return ts_ser_frame((TsSer *)ud, i, channel, im, &b);
}

int ts_frames_open(TsFrames *f, const char *path, char *err, int nerr)
{
    memset(f, 0, sizeof *f);
    if (!g_file_test(path, G_FILE_TEST_IS_DIR)) {
        TsSer *s = g_new0(TsSer, 1);
        if (ts_ser_open(s, path, 0, err, nerr)) { g_free(s); return -1; }
        ts_frames_from_ser(f, s);
        f->get = ser_frames_get;
        return 0;
    }
    static const char *const EXT[] = { "bmp", "png", "tif", "tiff", "jpg", "jpeg", "fit", "fits", "fts", NULL };
    GDir *dir = g_dir_open(path, 0, NULL);
    if (!dir) { snprintf(err, (size_t)nerr, "%s", _("no se puede abrir la carpeta")); return -1; }
    GPtrArray *a = g_ptr_array_new();
    const char *name;
    while ((name = g_dir_read_name(dir)))
        if (ext_is(name, EXT)) g_ptr_array_add(a, g_strdup(name));
    g_dir_close(dir);
    if (!a->len) { g_ptr_array_free(a, TRUE); snprintf(err, (size_t)nerr, "%s", _("no hay imágenes en la carpeta")); return -1; }
    qsort(a->pdata, a->len, sizeof(char *), natural_cmp);
    DirFrames *d = g_new0(DirFrames, 1);
    d->n = (int)a->len;
    d->files = g_new0(char *, d->n);
    /* el número de cuadro del nombre: el primer grupo de 4 o más cifras */
    int *num = g_new0(int, d->n), have = 1;
    for (int i = 0; i < d->n; i++) {
        const char *nm = a->pdata[i];
        d->files[i] = g_build_filename(path, nm, NULL);
        int got = 0;
        for (const char *p = nm; *p && !got; p++) {
            if (!isdigit((unsigned char)*p)) continue;
            const char *e = p;
            while (isdigit((unsigned char)*e)) e++;
            if (e - p >= 4) { num[i] = atoi(p); got = 1; }
            p = e - 1;
        }
        if (!got) have = 0;
        g_free(a->pdata[i]);
    }
    g_ptr_array_free(a, TRUE);
    for (int i = 1; i < d->n && have; i++) if (num[i] <= num[i - 1]) have = 0;
    if (have) { int n0 = num[0]; for (int i = 0; i < d->n; i++) num[i] -= n0; f->frame_number = num; }
    else g_free(num);
    f->n = d->n;
    f->get = dir_get;
    f->ud = d;
    /* el formato: del primer cuadro que se pueda leer */
    TsImage im = { 0 };
    for (int i = 0; i < d->n && i < 20; i++)
        if (!dir_get(d, i, TS_CH_G, &im)) { f->maxval = im.maxval > 0 ? im.maxval : 255; break; }
    ts_image_free(&im);
    struct stat st;
    if (!stat(d->files[0], &st)) f->start_jd = 2440587.5 + st.st_mtime / 86400.0;
    return 0;
}

void ts_frames_close(TsFrames *f)
{
    if (f->get == ser_frames_get) {
        ts_ser_close((TsSer *)f->ud);
        g_free(f->ud);
    } else if (f->get == dir_get) {
        DirFrames *d = f->ud;
        for (int i = 0; i < d->n; i++) g_free(d->files[i]);
        g_free(d->files);
        g_free(d);
        g_free(f->frame_number);
    }
    memset(f, 0, sizeof *f);
}
