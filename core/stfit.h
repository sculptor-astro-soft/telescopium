/* Telescopium — el análisis del star test: ajuste conjunto de una imagen extrafocal y una intrafocal.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. Sin GTK ni GLib.
 *
 * Es el método «clásico» de startest-android (startest_fit.py) pasado a C: recuperación de fase con diversidad de
 * foco. El modelo de cada imagen es
 *     PSF = | FFT{ P · exp(i 2π W) } |²,   W = ±W20 ρ² + Σ a_j Z_j(ρ, θ) + inclinación (el centrado)
 * con las MISMAS aberraciones (Z5…Z11, Z22, Z37 de Noll, en ondas RMS) para las dos imágenes y, por imagen, su
 * desenfoque (extra +W20, intra −W20) y su centrado; comunes un desenfoque gaussiano (seeing, cámara), la escala
 * (radio de la pupila en píxeles) y una gamma (dato ~ PSF^γ). El brillo y el fondo de cada imagen se resuelven
 * linealmente. Mínimos cuadrados con cotas (Levenberg–Marquardt, jacobiano por diferencias, varios inicios de Z11).
 *
 * Convención: Z11 > 0 = esférica subcorregida (el borde exterior brillante en la intrafocal). El P-V y el RMS se
 * dan sin pistón, inclinación ni desenfoque (en el mejor foco), sobre la parte iluminada de la pupila. Las
 * incertidumbres son formales (Gauss-Newton, infladas por la correlación de píxeles vecinos): subestiman el error. */
#ifndef TS_STFIT_H
#define TS_STFIT_H

#include "image.h"

#define ST_NZ 15                     /* Z5 … Z17, Z22, Z37 */
#define ST_NP (9 + ST_NZ)            /* W20e, W20i, dxe, dye, dxi, dyi, blur, escala, gamma, Z… */
extern const int ST_ZKEYS[ST_NZ];    /* 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 22, 37 */
extern const char *const ST_PNAMES[ST_NP];

typedef struct {
    double aperture, focal;          /* mm */
    double obstruction;              /* fracción del diámetro */
    double lambda_nm;                /* 540 por defecto */
    double pixel_um;                 /* el píxel equivalente en el foco primario (ya con Barlow, afocal, binning) */
    double dz_extra_mm, dz_intra_mm; /* desenfoque en el foco primario si se midió; 0 = se estima del disco */
    int    bin;                      /* 0 = automático (≈ 2,8 muestras por λN) */
    int    fix_scale;                /* la escala fija en el píxel dado (lo recomendado) */
    int    sym_defocus;              /* |W20 intra| = |W20 extra| */
    int    fit_gamma, fit_z37;
    int    max_nfev;                 /* evaluaciones por inicio (60) */
    int    nstarts;
    double starts[4];                /* valores iniciales de Z11 (+0,05 y −0,05) */
    int    threads;                  /* 0 = los núcleos que haya (hasta 4) */
    double star_distance_m;          /* estrella artificial a esa distancia (0 = una estrella del cielo) */
    double mirror_focal_mm;          /* el espejo parabólico, para la esférica que agrega la distancia (0 = no se calcula) */
} TsStOpts;

typedef struct { double strehl, marechal, rms, pv; } TsStStats;

#define ST_MAXWARN 10
enum { STW_BOUNDS, STW_RESIDUAL, STW_SATURATED, STW_DISK_MISMATCH, STW_CROP_SMALL, STW_UNEQUAL, STW_SAMPLING_LOW,
       STW_SAMPLING_TIGHT, STW_DEFOCUS_RANGE, STW_COMA, STW_DISTANCE_SA };

typedef struct {
    int    code;
    double a, b, c;                  /* los números del aviso (ver st_warning_text en la ventana) */
    char   what[64];                 /* «extra», «intra», o los parámetros en el límite */
} TsStWarn;

typedef struct {
    int    ok;
    char   err[256];
    /* lo que se dedujo de las imágenes */
    int    bin, crop, ng;
    double N, pix_eff, R0, q;        /* f/, píxel efectivo (con el binning) µm, radio de la pupila en px, muestreo */
    double disk_extra, disk_intra;   /* diámetro del disco en px originales */
    double dz_extra, dz_intra;       /* el desenfoque del que partió, mm */
    double w20e0, w20i0;
    /* el ajuste */
    double p[ST_NP], sig[ST_NP];
    double residual;                 /* RMS del residuo, relativo al pico */
    int    nfev;
    TsStStats all, nocoma, nocoma_astig;
    double w_best;                   /* el desenfoque del mejor foco, ondas */
    double focal_eff;                /* la focal con la que se analizó (con estrella artificial, mayor que la nominal) */
    double sa_distance;              /* la esférica (Z11, ondas) que agrega la distancia de la estrella artificial */
    int    sa_removed;               /* 1 si se quitó de Z11 (un newtoniano); 0 si no se pudo calcular */
    double rms_lo, rms_hi, st_lo, st_hi;   /* intervalo del 68 % (Monte Carlo con la covarianza) */
    int    nwarn;
    TsStWarn warn[ST_MAXWARN];
    /* las imágenes preparadas y el modelo ajustado (crop × crop, normalizados a 1 en el pico del dato) */
    float *dex, *din, *mex, *min;
} TsStResult;

void ts_st_opts_default(TsStOpts *o);
/* La esférica (Z11 de Noll, nm) que agrega una estrella artificial a s_m metros a un espejo de abertura D y focal f
 * (mm), respecto del infinito. Negativa: sobrecorrección. */
double ts_st_distance_sa_nm(double D, double f, double s_m);
void ts_st_result_free(TsStResult *r);

/* Binning automático: deja ≈ 2,8 muestras por λ·N (1,45 µm a f/15 → 2). */
int  ts_st_choose_bin(double pixel_um, double lambda_nm, double N);

/* El ajuste. progress(frac, ud) se llama de vez en cuando (desde el hilo que llama); si *cancel se pone en 1, termina
 * cuanto antes con r->ok = 0. Devuelve 0 si salió bien. */
int  ts_st_fit(const TsImage *extra, const TsImage *intra, const TsStOpts *o, TsStResult *r,
               void (*progress)(double, void *), void *ud, volatile int *cancel);

/* Las aberraciones ajustadas en ondas RMS, por índice de Noll (5…37); 0 si no se ajustó. */
double ts_st_z(const TsStResult *r, int noll);

#endif
