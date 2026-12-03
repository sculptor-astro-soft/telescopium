/* Telescopium — leer videos SER (el formato LUCAM-RECORDER de SharpCap, FireCapture, las apps de la familia…) y
 * convertir sus cuadros a un canal.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. Sin GTK ni GLib. */
#ifndef TS_SER_H
#define TS_SER_H

#include <stdio.h>
#include "image.h"

typedef struct {
    FILE  *f;
    int    color;                /* 0 mono, 8–11 Bayer RGGB/GRBG/GBRG/BGGR, 100 RGB, 101 BGR */
    int    w, h, depth, planes, bpp;
    int    n;                    /* cuadros que realmente hay */
    int    bigendian;            /* los de 16 bits en big-endian (algunos programas viejos) */
    double *t;                   /* segundos desde el primer cuadro (de las marcas de tiempo), o NULL */
    double start_jd;             /* fecha del primer cuadro (día juliano, UTC), 0 si no se sabe */
    double *offx, *offy;         /* desplazamiento de la ventana por cuadro (<video>.roi.csv), o NULL */
    double maxval;
    char   bayer[5];             /* "RGGB"…, vacío si no es Bayer */
} TsSer;

/* 0 si salió bien; si no, el motivo en err. */
int  ts_ser_open(TsSer *s, const char *path, int bigendian, char *err, int nerr);
void ts_ser_close(TsSer *s);
/* El cuadro i en un canal (TS_CH_*). Con Bayer, cada 2×2 da un píxel (*binf = 2); si no, *binf = 1.
 * im se reserva la primera vez y se reusa. 0 si salió bien. */
int  ts_ser_frame(TsSer *s, int i, int channel, TsImage *im, int *binf);

#endif
