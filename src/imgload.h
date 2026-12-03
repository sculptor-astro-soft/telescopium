/* Telescopium — abrir lo que trae el usuario para un star test: una imagen (PNG de 8 o 16 bits, FITS, y lo que lea
 * gdk-pixbuf: JPG, TIFF, BMP…) o un video SER, que se apila en una imagen.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_IMGLOAD_H
#define TS_IMGLOAD_H

#include "../core/image.h"
#include "../core/seeing.h"

int ts_is_ser(const char *path);
/* Una imagen (no SER) en un canal. 0 si salió bien. */
int ts_image_load(const char *path, int channel, TsImage *im, char *err, int nerr);
/* Una imagen, o un SER apilado (info: un resumen del apilado; vacío si era una imagen). Se puede llamar desde otro
 * hilo: no toca GTK. progress va de 0 a 1. 0 si salió bien. */
int ts_input_load(const char *path, int channel, TsImage *im, char *info, int ninfo,
                  void (*progress)(double, void *), void *ud, volatile int *cancel, char *err, int nerr);

/* Los cuadros de un video para el seeing: un SER, o una carpeta de imágenes (en orden natural del nombre; el número
 * de cuadro, del primer grupo de 4 o más cifras, si crece siempre). 0 si salió bien; ts_frames_close al terminar. */
int  ts_frames_open(TsFrames *f, const char *path, char *err, int nerr);
void ts_frames_close(TsFrames *f);

#endif
