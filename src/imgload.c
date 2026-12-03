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
