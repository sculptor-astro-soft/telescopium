/* Telescopium — la ficha de un instrumento: todo lo que se puede calcular de un telescopio a partir de su abertura,
 * su focal, su diseño (obstrucción, araña, espejos y superficies de vidrio) y la cámara, para un observador y un cielo
 * dados: resolución, luz, magnitudes límite visual y con cámara, aumentos, muestreo, detalle en la Luna y los planetas.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. Sin GTK ni GLib.
 *
 * Las fórmulas (y de dónde salen) están en docs/DISENO.md, «La ficha del instrumento». Las magnitudes límite son
 * estimaciones: la visual depende mucho del observador y del cielo; la de la cámara supone un modelo simple de fotones
 * (punto cero en V, banda efectiva, eficiencia cuántica, ruido de lectura, fondo de cielo y seeing). */
#ifndef TS_SHEET_H
#define TS_SHEET_H

#include "optics.h"

#define SH_NEXP 3
#define SH_NEYE 6
#define SH_NPLAN 8

/* Los tratamientos típicos: lo que deja pasar cada superficie vidrio-aire, lo que refleja cada espejo, el diagonal y
 * las cámaras. Son valores de referencia (se pueden cambiar a mano); el nombre se busca por el valor. */
typedef struct { const char *name; double value; } TsCoat;
#define TS_NLENSCOAT 6
#define TS_NMIRRCOAT 4
#define TS_NDIAG 5
extern const TsCoat TS_LENS_COATS[TS_NLENSCOAT];   /* sin tratamiento … multicapa de alta transmisión */
extern const TsCoat TS_MIRROR_COATS[TS_NMIRRCOAT]; /* aluminio … dieléctrico */
extern const TsCoat TS_DIAGONALS[TS_NDIAG];        /* sin diagonal, dieléctrico, aluminio mejorado, aluminio, prisma */
extern const char *const TS_LENS_COAT_KEYS[TS_NLENSCOAT], *const TS_MIRROR_COAT_KEYS[TS_NMIRRCOAT],
                  *const TS_DIAG_KEYS[TS_NDIAG];
int ts_coat_find(const TsCoat *t, int n, double value);   /* el índice del valor (± 0,0005), o −1 si es a mano */

typedef struct { const char *name; double qe, read_noise; } TsCamKind;
#define TS_NCAMKIND 3
extern const TsCamKind TS_CAM_KINDS[TS_NCAMKIND];  /* réflex digital, CMOS color, CMOS monocromo */
int ts_cam_kind_find(double qe, double read_noise);

/* La corrección del color de un acromático según el índice CA = (f/#)/D(pulgadas): 4 Conrady (≥ 4,65), 3 Rutten y
 * van Venrooij (≥ 3,15), 2 Sidgwick (≥ 3), 1 PSF policromática (≥ 2,72), 0 ninguno. */
int ts_ca_grade(double ca_index);
extern const char *const TS_CA_CRITERIA[5], *const TS_CA_TEXT[5];

typedef struct {
    double lambda_nm;        /* para la resolución (550) */
    double nelm;             /* magnitud límite a simple vista en el lugar (6,0) */
    double eye_pupil;        /* mm (7) */
    int    diagonal;         /* el diagonal en visual (TS_DIAGONALS; 0 sin diagonal), refractores y catadióptricos */
    double sqm;              /* brillo del cielo, mag/″² (20,5) */
    double seeing;           /* FWHM ″ (2,5) */
    double qe, read_noise, dark;   /* cámara: eficiencia cuántica, e⁻ rms, e⁻/s/px */
    double pixel_um;         /* si el instrumento no tiene cámara: este (3,75) */
    double exp_s[SH_NEXP];   /* exposiciones (1, 30, 300 s) */
    double snr;              /* relación señal/ruido de la detección (5) */
    double band_A;           /* ancho de banda efectivo de la cámara (Å), 1500 */
    double eyepiece_afov;    /* campo aparente de los oculares (°), 52 */
} TsSheetIn;

typedef struct { const char *name; double diam_km, diam_as; } TsPlanetRef;
extern const TsPlanetRef TS_PLANETS[SH_NPLAN];   /* Luna, Mercurio … Neptuno, con un diámetro aparente típico bueno */

typedef struct {
    double N, lam;                       /* relación focal; λ en m */
    double area_cm2, clear;              /* área de la abertura; fracción libre (sin obstrucción ni araña) */
    double obs_area, spider_area;        /* fracciones tapadas */
    double T, T_vis;                     /* transmisión del telescopio; con el diagonal (visual) */
    double D_eq;                         /* abertura libre equivalente (mm) con lo que se pierde */
    double gain, gain_mag;               /* luz respecto del ojo (×, magnitudes) */
    /* resolución */
    double rayleigh, dawes, sparrow;     /* ″ */
    double airy_as, airy_um;             /* radio del primer anillo oscuro: ″ y µm en el foco */
    double ee_core;                      /* fracción de la energía dentro del primer anillo oscuro */
    double ring1;                        /* brillo del primer anillo brillante / pico */
    double peak_rel;                     /* pico respecto de la misma abertura sin obstrucción, (1 − ε²)² para ε… */
    double first_zero;                   /* radio del primer cero, en λ/D */
    /* luz y magnitudes */
    double mlim_vis, mlim_vis_trained;
    double cam_pixel, cam_scale;         /* µm, ″/px */
    int    cam_assumed;                  /* el píxel no es el del instrumento */
    double mlim_ccd[SH_NEXP];
    double fwhm_eff;                     /* ″, seeing con la difracción */
    /* muestreo */
    double px_per_lod;                   /* píxeles por λ/D */
    double N_nyquist;                    /* f/ para el muestreo de Nyquist con ese píxel */
    double barlow_nyquist;
    /* aumentos */
    double mag_min, mag_res_lo, mag_res_hi, mag_max, mag_doubles, mag_extreme;   /* máximo: 2, 3 y 4 por mm */
    double eye_f[SH_NEYE], eye_mag[SH_NEYE], eye_pupil[SH_NEYE], eye_field[SH_NEYE];   /* campo real en ′ */
    /* detalle */
    double moon_km, moon_km_seeing;      /* elemento de resolución en la Luna (Dawes; con el seeing) */
    double plan_elems[SH_NPLAN], plan_km[SH_NPLAN];
    /* otros */
    double ca_index;                     /* acromáticos: relación focal / abertura en pulgadas */
    int    ca_grade;                     /* ts_ca_grade */
    double diag_reflect;                 /* lo que deja el diagonal (1 sin diagonal o en un newtoniano) */
    double coma_field_mm;                /* newtonianos: diámetro del campo limitado por difracción, N³/90 mm */
    double plate_scale;                  /* ″/mm */
} TsSheet;

void ts_sheet_in_default(TsSheetIn *in);
void ts_sheet_compute(const TsScope *s, const TsSheetIn *in, TsSheet *out);

/* La imagen ideal de una abertura con obstrucción ε (intensidad, pico 1 sin obstrucción para v = 0), v = πDθ/λ. */
double ts_airy_annular(double v, double eps);
/* La MTF ideal de una abertura con obstrucción ε en ν (fracción del corte D/λ), con la normalización usual (1 en 0). */
double ts_mtf_annular(double nu, double eps);

#endif
