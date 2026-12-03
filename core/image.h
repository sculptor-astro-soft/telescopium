/* Telescopium — una imagen de un canal en punto flotante, y lo poco que se le hace: agrupar píxeles, recortar.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. Sin GTK ni GLib. */
#ifndef TS_IMAGE_H
#define TS_IMAGE_H

typedef struct {
    int w, h;
    float *px;               /* fila por fila, de arriba abajo */
    double maxval;           /* el valor de saturación del archivo (255, 65535…), 0 si no se sabe */
} TsImage;

/* El canal que se usa de una imagen en color. */
enum { TS_CH_R, TS_CH_G, TS_CH_B, TS_CH_MEAN };

int  ts_image_alloc(TsImage *im, int w, int h);      /* 0 si salió bien; en cero */
void ts_image_free(TsImage *im);
/* Agrupa b×b píxeles en uno (el promedio); recorta lo que sobra. */
int  ts_image_bin(const TsImage *in, int b, TsImage *out);
double ts_image_max(const TsImage *im);

/* Leer un FITS de dos dimensiones (o el plano elegido de uno en color de tres), BITPIX 8, 16, 32, −32 o −64, con
 * BZERO y BSCALE. 0 si salió bien; si no, deja el motivo en err. */
int  ts_fits_read(const char *path, int channel, TsImage *im, char *err, int nerr);

/* Un PNG de 8 o 16 bits, gris o color (el canal elegido). 0 si salió bien. */
int  ts_png_read(const char *path, int channel, TsImage *im, char *err, int nerr);

#endif
