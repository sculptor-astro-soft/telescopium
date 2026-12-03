/* Telescopium — apilar un video de star test (SER) en una imagen: cada cuadro centrado en el disco (centroide y
 * después correlación cruzada con el primer apilado), afuera los malos (nubes, saltos), el resto promediado.
 * Como startest_stack.py de startest-android. Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_STSTACK_H
#define TS_STSTACK_H

#include "image.h"
#include "ser.h"

typedef struct {
    int frames, used, rejected, binf;
    double peak;                 /* el máximo de los primeros cuadros usados (saturación) */
    double wander_px;            /* cuánto se movía el disco */
    double refine_rms_px;        /* la corrección por correlación */
} TsStackInfo;

/* keep: la fracción de los cuadros buenos que se usa (los de más flujo), 0,8. out se reserva. 0 si salió bien. */
int ts_stack_ser(TsSer *s, int channel, double keep, TsImage *out, TsStackInfo *info,
                 void (*progress)(double, void *), void *ud, volatile int *cancel, char *err, int nerr);

#endif
