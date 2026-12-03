/* Telescopium — imágenes de un canal (ver image.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "image.h"

#include <math.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

int ts_image_alloc(TsImage *im, int w, int h)
{
    memset(im, 0, sizeof *im);
    if (w <= 0 || h <= 0) return -1;
    im->px = calloc((size_t)w * h, sizeof(float));
    if (!im->px) return -1;
    im->w = w;
    im->h = h;
    return 0;
}

void ts_image_free(TsImage *im)
{
    free(im->px);
    memset(im, 0, sizeof *im);
}

int ts_image_bin(const TsImage *in, int b, TsImage *out)
{
    if (b < 1) b = 1;
    int w = in->w / b, h = in->h / b;
    if (ts_image_alloc(out, w, h)) return -1;
    out->maxval = in->maxval;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double s = 0;
            for (int j = 0; j < b; j++)
                for (int i = 0; i < b; i++) s += in->px[(size_t)(y * b + j) * in->w + x * b + i];
            out->px[(size_t)y * w + x] = (float)(s / (b * b));
        }
    return 0;
}

double ts_image_max(const TsImage *im)
{
    double m = -1e300;
    for (size_t k = 0; k < (size_t)im->w * im->h; k++) if (im->px[k] > m) m = im->px[k];
    return m;
}

/* ---------- FITS ---------- */

static double card_num(const char *card, double def)
{
    const char *eq = strchr(card, '=');
    if (!eq || eq - card > 9) return def;
    char *e;
    double v = strtod(eq + 1, &e);
    return e == eq + 1 ? def : v;
}

int ts_fits_read(const char *path, int channel, TsImage *im, char *err, int nerr)
{
    memset(im, 0, sizeof *im);
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, (size_t)nerr, "no se puede abrir"); return -1; }
    char card[81];
    card[80] = 0;
    int bitpix = 0, naxis = 0, n1 = 0, n2 = 0, n3 = 1, end = 0, ncards = 0;
    double bzero = 0, bscale = 1;
    while (!end && fread(card, 1, 80, f) == 80) {
        ncards++;
        if (ncards == 1 && strncmp(card, "SIMPLE  =", 9)) { fclose(f); snprintf(err, (size_t)nerr, "no es un FITS"); return -1; }
        if (!strncmp(card, "BITPIX  ", 8)) bitpix = (int)card_num(card, 0);
        else if (!strncmp(card, "NAXIS   ", 8)) naxis = (int)card_num(card, 0);
        else if (!strncmp(card, "NAXIS1  ", 8)) n1 = (int)card_num(card, 0);
        else if (!strncmp(card, "NAXIS2  ", 8)) n2 = (int)card_num(card, 0);
        else if (!strncmp(card, "NAXIS3  ", 8)) n3 = (int)card_num(card, 1);
        else if (!strncmp(card, "BZERO   ", 8)) bzero = card_num(card, 0);
        else if (!strncmp(card, "BSCALE  ", 8)) bscale = card_num(card, 1);
        else if (!strncmp(card, "END", 3) && (card[3] == ' ' || card[3] == 0)) end = 1;
    }
    if (!end || naxis < 2 || n1 <= 0 || n2 <= 0 || !(bitpix == 8 || bitpix == 16 || bitpix == 32 || bitpix == -32 || bitpix == -64)) {
        fclose(f);
        snprintf(err, (size_t)nerr, "FITS sin una imagen que se pueda leer (BITPIX %d, NAXIS %d)", bitpix, naxis);
        return -1;
    }
    long hdr = ((ncards * 80 + 2879) / 2880) * 2880;
    int bpp = abs(bitpix) / 8;
    int plane = n3 >= 3 ? (channel == TS_CH_R ? 0 : channel == TS_CH_B ? 2 : 1) : 0;
    int nplanes = (n3 >= 3 && channel == TS_CH_MEAN) ? 3 : 1;
    if (ts_image_alloc(im, n1, n2)) { fclose(f); snprintf(err, (size_t)nerr, "sin memoria"); return -1; }
    size_t npx = (size_t)n1 * n2;
    unsigned char *buf = malloc(npx * bpp);
    if (!buf) { fclose(f); ts_image_free(im); snprintf(err, (size_t)nerr, "sin memoria"); return -1; }
    for (int pl = 0; pl < nplanes; pl++) {
        int which = nplanes == 3 ? pl : plane;
        if (fseek(f, hdr + (long)which * (long)(npx * bpp), SEEK_SET) || fread(buf, bpp, npx, f) != npx) {
            free(buf); fclose(f); ts_image_free(im);
            snprintf(err, (size_t)nerr, "FITS truncado");
            return -1;
        }
        for (size_t k = 0; k < npx; k++) {
            const unsigned char *p = buf + k * bpp;
            double v;
            switch (bitpix) {   /* FITS es big-endian */
            case 8: v = p[0]; break;
            case 16: v = (int16_t)((p[0] << 8) | p[1]); break;
            case 32: v = (int32_t)(((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3]); break;
            case -32: { uint32_t u = ((uint32_t)p[0] << 24) | ((uint32_t)p[1] << 16) | ((uint32_t)p[2] << 8) | p[3];
                        float fl; memcpy(&fl, &u, 4); v = fl; break; }
            default: { uint64_t u = 0; for (int i = 0; i < 8; i++) u = (u << 8) | p[i];
                       double d; memcpy(&d, &u, 8); v = d; break; }
            }
            v = bzero + bscale * v;
            /* FITS va de abajo arriba: la fila 1 es la de abajo */
            size_t y = (size_t)(n2 - 1) - k / n1, x = k % n1;
            im->px[y * n1 + x] += (float)(v / nplanes);
        }
    }
    free(buf);
    fclose(f);
    im->maxval = bitpix == 8 ? 255 : bitpix == 16 ? 65535 : 0;
    return 0;
}

/* ---------- PNG de 8 y 16 bits (libpng; gdk-pixbuf los pasa a 8 bits) ---------- */
#include <png.h>
#include <setjmp.h>

int ts_png_read(const char *path, int channel, TsImage *im, char *err, int nerr)
{
    memset(im, 0, sizeof *im);
    FILE *f = fopen(path, "rb");
    if (!f) { snprintf(err, (size_t)nerr, "no se puede abrir"); return -1; }
    unsigned char sig[8];
    if (fread(sig, 1, 8, f) != 8 || png_sig_cmp(sig, 0, 8)) { fclose(f); snprintf(err, (size_t)nerr, "no es un PNG"); return -1; }
    png_structp png = png_create_read_struct(PNG_LIBPNG_VER_STRING, NULL, NULL, NULL);
    png_infop info = png ? png_create_info_struct(png) : NULL;
    png_bytep *volatile rows = NULL;
    volatile int ok = 0;
    if (!png || !info) goto out;
    if (setjmp(png_jmpbuf(png))) goto out;
    png_init_io(png, f);
    png_set_sig_bytes(png, 8);
    png_read_info(png, info);
    int ct = png_get_color_type(png, info), depth = png_get_bit_depth(png, info);
    if (ct == PNG_COLOR_TYPE_PALETTE) png_set_palette_to_rgb(png);
    if (ct == PNG_COLOR_TYPE_GRAY && depth < 8) png_set_expand_gray_1_2_4_to_8(png);
    if (depth == 16) png_set_swap(png);          /* a la memoria en el orden de la máquina */
    png_read_update_info(png, info);
    int w = (int)png_get_image_width(png, info), h = (int)png_get_image_height(png, info);
    int ch = png_get_channels(png, info), d = png_get_bit_depth(png, info);
    size_t rb = png_get_rowbytes(png, info);
    rows = calloc((size_t)h, sizeof(png_bytep));
    if (!rows) goto out;
    for (int y = 0; y < h; y++) if (!(rows[y] = malloc(rb))) goto out;
    png_read_image(png, rows);
    if (ts_image_alloc(im, w, h)) goto out;
    im->maxval = d == 16 ? 65535 : 255;
    int color = ch >= 3;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double v[3];
            for (int c = 0; c < (color ? 3 : 1); c++) {
                size_t k = (size_t)x * ch + c;
                v[c] = d == 16 ? ((uint16_t *)rows[y])[k] : rows[y][k];
            }
            double o;
            if (!color) o = v[0];
            else if (channel == TS_CH_MEAN) o = (v[0] + v[1] + v[2]) / 3;
            else o = v[channel == TS_CH_R ? 0 : channel == TS_CH_B ? 2 : 1];
            im->px[(size_t)y * w + x] = (float)o;
        }
    ok = 1;
out:
    if (!ok) { ts_image_free(im); snprintf(err, (size_t)nerr, "PNG dañado"); }
    if (rows) {
        for (int y = 0; info && y < (int)png_get_image_height(png, info); y++) free(rows[y]);
        free(rows);
    }
    png_destroy_read_struct(png ? &png : NULL, info ? &info : NULL, NULL);
    fclose(f);
    return ok ? 0 : -1;
}
