/* Telescopium — la medición del seeing con un video corto de una estrella: el movimiento de la imagen (tip-tilt)
 * cuadro a cuadro, sin la deriva, comparado con un modelo físico de la turbulencia.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. Sin GTK ni GLib.
 *
 * Es seeing_tau0.py de seeing-android (versión 2.5) pasado a C:
 *   - la estrella se sigue cuadro a cuadro (centroide con umbral en una apertura de 3,5 λ/D);
 *   - se descartan los cuadros sin estrella, los saltos del seguimiento y la oscilación del principio;
 *   - se quita la deriva (polinomio por tramo y, si se pide, un pasa-altos);
 *   - si el movimiento es anisótropo (la montura) se usa el eje de menor movimiento, y sin seguimiento la dirección
 *     perpendicular a la deriva; posiciones rechazadas a N sigma con la corrección del recorte;
 *   - r0 por tres caminos: A) varianza con la fórmula clásica (Kolmogorov); B) varianza con el modelo completo
 *     (G-tilt de von Kármán con L0, exposición, deriva y pasa-altos, con el mismo tratamiento que los datos: el
 *     resultado principal); C) ajuste de la función de estructura temporal, que da también la velocidad del viento V;
 *     y D) una comprobación con la MTF de los apilados de exposición corta y larga;
 *   - seeing a la longitud de onda, a 500 nm y al cenit; Antoniadi y Pickering; τ0 = 0,314 r0/V; Strehl instantáneo;
 *     espectro del movimiento con los picos (vibraciones).
 * Afuera: el modo de dos exposiciones (método E: Telescopium no maneja la cámara; con ≳ 8/D fps, V y τ0 salen del
 * método C con un solo video). Falta el GIF.
 */
#ifndef TS_SEEING_H
#define TS_SEEING_H

#include "image.h"

/* Los cuadros, de un SER o de una carpeta de imágenes (la ventana arma la segunda con sus lectores). */
typedef struct {
    int     n;
    double *t;               /* segundos desde el primero (marcas de tiempo), o NULL */
    int    *frame_number;    /* número de cuadro (del nombre del archivo), o NULL */
    double *offx, *offy;     /* desplazamiento de la ventana de grabación por cuadro, o NULL */
    double  maxval;          /* saturación del formato */
    double  start_jd;        /* fecha del primer cuadro (UTC), 0 si no se sabe */
    int     bayer;           /* los cuadros vienen de una matriz de Bayer (cada 2×2 es un píxel) */
    int   (*get)(void *ud, int i, int channel, TsImage *im);   /* 0 si salió bien */
    void   *ud;
} TsFrames;

enum { SE_AXIS_AUTO, SE_AXIS_BOTH, SE_AXIS_MINOR, SE_AXIS_X, SE_AXIS_Y };
enum { SE_SCALE_AUTO, SE_SCALE_YES, SE_SCALE_NO };

typedef struct {
    double D_mm, lambda_nm;
    double scale_as;         /* ″ por píxel del sensor */
    double exp_ms;           /* 0 si no se sabe */
    double fps;              /* si el video no trae marcas de tiempo; 0 si no se sabe */
    double altitude;         /* grados; 0 = calcularla con la estrella, el lugar y la hora (o no corregir) */
    double lat, lon;         /* NAN si no se saben */
    double L0;               /* escala externa, m (25; 0 = infinita) */
    double rejection;        /* rechazo a N sigma (3; 0 = no) */
    double hp_sec;           /* pasa-altos (s); 0 = no */
    double from_s, to_s;     /* recorte; NAN = todo */
    double r_ap_as;          /* radio de la apertura del centroide (″); 0 = 3,5 λ/D */
    double saturation;       /* ADU; 0 = el 98 % del máximo del formato */
    int    deg;              /* grado del polinomio de la deriva (2) */
    int    axis;             /* SE_AXIS_* */
    int    drift_scale;      /* calibrar la escala con la deriva sidérea: SE_SCALE_* */
    int    channel;          /* TS_CH_* */
    int    no_cuts;          /* no buscar saltos ni la oscilación del principio */
    int    max_frames;       /* 0 = todos */
    char   star[48];         /* nombre de la estrella (para la altura y la escala por la deriva) */
    int    threads;          /* 0 = los núcleos que haya (hasta 4) */
} TsSeeOpts;

#define SE_MAXWARN 16
#define SE_MAXEXCL 16

/* Lo que se dibuja (también se guarda con el estudio). */
typedef struct {
    int     nv;              /* cuadros válidos */
    float  *t, *x, *y;       /* tiempo (s, o número de cuadro sin fps) y posición (px) */
    float  *xt, *yt;         /* la deriva ajustada (px) */
    float  *flux, *strehl;
    int     nsf;             /* función de estructura: desfases (s), medida y modelo (″² por eje) */
    float  *sf_tau, *sf_D, *sf_model;
    int     npsd;            /* espectro: Hz y ″²/Hz (promedio, x, y) */
    float  *psd_f, *psd_P, *psd_Px, *psd_Py;
    int     nstack;          /* apilados de exposición corta (centrados en cada cuadro) y larga, nstack² */
    float  *saa, *le;
    int     nmtf;            /* MTF radial de los dos (frecuencia en ciclos por píxel) */
    float  *mtf_f, *mtf_saa, *mtf_le;
} TsSeePlot;

typedef struct {
    int    ok;
    char   err[256];
    /* el video */
    int    N, nvalid;
    double fps, dt, duration;
    int    times;            /* 0 sin tiempos, 1 marcas del SER, 2 --fps y orden, 3 --fps y número del nombre */
    double scale_as, scale_nominal, scale_rad, lod_px, r_ap;
    int    scale_from_drift, tracking;   /* tracking: −1 no se sabe, 0 no, 1 sí */
    double sat_pct;
    double start_jd;
    char   star[48];
    double star_dec, alt_calc, altitude;
    int    nexcl;
    double excl[SE_MAXEXCL][2];
    /* el movimiento */
    double vdx, vdy;         /* deriva, ″/s (NAN sin fps) */
    double sigma_x, sigma_y, sigma_used, sigma_raw;   /* ″ */
    double noise_as;         /* ruido del centroide */
    double aniso, ang_min;
    int    axis_used;        /* SE_AXIS_BOTH, MINOR, X, Y */
    int    drift_axis;
    double kurt;
    int    nrej;
    /* los métodos */
    double K, frac_model;
    double r0_A, r0_B, r0_C, r0_Dle, r0_Dse;   /* m a la longitud de onda; NAN si no hay */
    double r0_B_lo, r0_B_hi;                   /* si V no se sabe: r0_B con V = 25 y 4 m/s */
    double V, V_fit, nug;                      /* NAN si no se sabe */
    int    v_limit;
    double sf_rms;
    /* el resultado */
    double r0, r0_500, eps_lam, eps_500, r0_500z, eps_500z;
    double tau0, tau0_500, tau0_500z;          /* s */
    int    antoniadi;                          /* 1 a 5 */
    int    pickering;                          /* 1 a 10 */
    double D_r0;
    double strehl_med, strehl_p90, strehl_f05;
    int    nvib;
    double vib[3];
    int    nwarn;
    char   warn[SE_MAXWARN][400];
    TsSeePlot plot;
} TsSeeResult;

void ts_see_opts_default(TsSeeOpts *o);
void ts_see_result_free(TsSeeResult *r);
void ts_see_plot_free(TsSeePlot *p);

/* El análisis completo. progress(frac, ud) de vez en cuando; *cancel = 1 lo corta. 0 si salió bien. */
int ts_see_run(const TsFrames *fr, const TsSeeOpts *o, TsSeeResult *r,
               void (*progress)(double, void *), void *ud, volatile int *cancel);

/* Los cuadros de un SER abierto (ser.h). */
void ts_frames_from_ser(TsFrames *f, void *ser);

/* Las estrellas brillantes que conoce (V ≤ 2,1): nombre, AR y Dec J2000 (°), magnitud. */
typedef struct { const char *name, *alias; double ra, dec, mag; } TsBrightStar;
extern const TsBrightStar TS_BRIGHT_STARS[];
extern const int TS_NBRIGHT;
const TsBrightStar *ts_star_by_name(const char *name);
/* Altura y acimut (°) de una estrella J2000 a un día juliano UTC, con precesión aproximada. */
void ts_star_altaz(double ra, double dec, double jd, double lat, double lon, double *alt, double *az);

/* Antoniadi (en números romanos) y su nombre, y Pickering, para un seeing a 500 nm. */
const char *ts_antoniadi_roman(int a);
const char *ts_antoniadi_name(int a);

/* El modelo de la covarianza del movimiento (expuesto para las pruebas): constante K del G-tilt con L0 infinito
 * (0,1706) y la varianza por eje para r0 = 1 m (rad²). */
double ts_tilt_K(double D, double lam);
double ts_tilt_var_unit(double D, double lam, double L0);

#endif
