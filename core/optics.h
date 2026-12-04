/* Telescopium — la óptica del telescopio: la pupila (abertura, obstrucción central, araña), el frente de onda con
 * sus aberraciones de Zernike, la imagen de una estrella en foco y fuera de foco, la MTF y la energía encerrada.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Sin GTK ni GLib: lo usan la ventana, la línea de comandos y las pruebas.
 *
 * Unidades. Las aberraciones se dan en ondas RMS a la longitud de onda de trabajo, con los polinomios de Zernike
 * normalizados (Noll): cada término con coeficiente 1 tiene RMS 1 sobre el disco entero. ts_term_pv() da el pico a
 * valle de cada término, para quien prefiere pensar en «λ/4 P-V». El desenfoque del star test se da aparte, como el
 * término clásico W020·ρ² (ondas P-V en el borde), que es lo que se mide con el enfocador: Δz = 8·N²·λ·W020.
 *
 * La imagen de la estrella se calcula con la FFT de la pupila (difracción de Fraunhofer). En una grilla de n×n con
 * una pupila de dp píxeles de diámetro, un píxel de la imagen mide dp/n en unidades de λ/D, y la imagen se normaliza
 * al pico de la imagen perfecta de la misma pupila: el máximo de la imagen en foco es la razón de Strehl.
 */
#ifndef TS_OPTICS_H
#define TS_OPTICS_H

/* Tipos de telescopio. El tipo propone la obstrucción y la araña; en la 0.2 también el cromatismo. */
typedef enum { TS_ACHRO, TS_APO, TS_NEWTON, TS_CASS, TS_RC, TS_SCT, TS_MAK, TS_OTHER, TS_NTYPES } TsType;
extern const char *const TS_TYPE_KEYS[TS_NTYPES];    /* "achromat", "apochromat", "newtonian"… (archivos) */
extern const char *const TS_TYPE_NAMES[TS_NTYPES];   /* en español, marcados con N_() */

typedef struct {
    char   id[48];          /* el id del equipo en el perfil compartido; vacío si no está ahí */
    char   name[96];
    int    type;            /* TsType */
    double aperture, focal; /* mm */
    double obstruction;     /* diámetro de la obstrucción central / diámetro de la abertura (0 – 0,9) */
    int    vanes;           /* brazos de la araña: 0, 1, 2 (una barra), 3 o 4 */
    double vane_mm;         /* grosor de cada brazo */
    double vane_angle;      /* ángulo del primer brazo, en grados */
    char   camera[64];      /* la cámara que se usa con este telescopio (para la escala de placa) */
    double pixel_um;        /* tamaño del píxel; 0 si no hay cámara */
    /* la luz que llega: espejos (con su reflectividad) y superficies vidrio-aire (con su transmisión) */
    int    mirrors;         /* espejos en el camino (sin el diagonal) */
    double reflect;         /* reflectividad de cada espejo (0,89 aluminio común; 0,94–0,97 mejorado; 0,99 dieléctrico) */
    int    glass;           /* superficies vidrio-aire (lentes, placa correctora, menisco) */
    double transmit;        /* transmisión de cada una (0,955 sin tratamiento; 0,985 simple; 0,995 multicapa) */
} TsScope;

/* Un telescopio de 80 mm f/15 sin nombre, refractor acromático. */
void ts_scope_init(TsScope *s);
/* Obstrucción y araña típicas de un tipo, sin tocar el resto. */
void ts_scope_type_defaults(TsScope *s, int type);

/* Las aberraciones, en el orden de los controles. */
enum { TS_AB_DEFOCUS, TS_AB_SPHERICAL, TS_AB_SPHERICAL2, TS_AB_SPHERICAL3, TS_AB_ASTIG, TS_AB_COMA, TS_AB_TREFOIL, TS_AB_TDE, TS_AB_N };
extern const char *const TS_AB_KEYS[TS_AB_N];        /* "defocus", "spherical"… (archivos, línea de comandos) */
extern const char *const TS_AB_NAMES[TS_AB_N];       /* en español, N_() */
extern const int TS_AB_HAS_ANGLE[TS_AB_N];           /* astigmatismo, coma y trébol tienen orientación */

typedef struct {
    double c[TS_AB_N];      /* ondas RMS */
    double angle[TS_AB_N];  /* grados */
    double tde_start;       /* radio donde empieza el borde caído (fracción del radio, 0,5 – 0,98) */
} TsAberr;

void ts_aberr_zero(TsAberr *a);

/* El valor del término k (normalizado a RMS 1) en el punto (ρ, θ) de la pupila; ρ de 0 a 1, θ en radianes. */
double ts_term(int k, double rho, double theta, double angle_deg, double tde_start);
/* Pico a valle del término k con RMS 1, sobre el disco entero. */
double ts_term_pv(int k, double tde_start);

/* La pupila muestreada: amplitud (con antialias, así una araña fina se ve igual) y frente de onda (ondas, sin pistón).
 * dp: diámetro en píxeles. */
typedef struct {
    int    dp;
    float *amp;             /* dp×dp, 0 – 1 */
    float *wave;            /* dp×dp, ondas, media cero sobre la pupila */
    double sum;             /* Σ amplitud: el pico de la imagen perfecta es sum² */
    double rms, pv;         /* error del frente de onda, ondas */
} TsPupil;

int  ts_pupil_make(TsPupil *p, const TsScope *s, const TsAberr *a, int dp);
void ts_pupil_free(TsPupil *p);
/* Estimación de Maréchal del Strehl, exp(−(2π·RMS)²). */
double ts_marechal(double rms);

/* La imagen de una estrella, n×n (n potencia de 2, n ≥ 2·dp), con el centro óptico en (n/2, n/2), más un desenfoque
 * w020 en ondas P-V. perfect: sin las aberraciones (solo la pupila y el desenfoque). Normalizada al pico de la imagen
 * perfecta en foco. 0 si salió bien. */
int ts_psf(const TsPupil *p, double w020, int perfect, int n, float *out);
/* El máximo de una imagen: en foco, la razón de Strehl. */
double ts_peak(const float *img, int n);

/* La MTF de una imagen hecha con ts_psf, en las direcciones x e y, en nf frecuencias de 0 a la de corte (D/λ),
 * más el promedio azimutal. Cualquiera de los tres puede ser NULL. */
int ts_mtf(const float *psf, int n, int dp, int nf, double *mx, double *my, double *mavg);
/* MTF de una abertura circular perfecta sin obstrucción, ν de 0 a 1 de la frecuencia de corte. */
double ts_mtf_clear(double nu);

/* Energía encerrada en círculos centrados en el centroide, en nr radios de 0 a rmax (λ/D). */
void ts_encircled(const float *psf, int n, int dp, double rmax, int nr, double *ee);

/* Escalas. */
double ts_lambda_d_arcsec(double lambda_nm, double aperture_mm);        /* λ/D en segundos de arco */
double ts_focus_shift_mm(double w020, double fratio, double lambda_nm); /* desplazamiento del enfocador */
double ts_plate_scale(double pixel_um, double focal_mm);                /* ″ por píxel */
double ts_nyquist_fratio(double pixel_um, double lambda_nm);            /* f/ que muestrea a 2 px por λ·N */

#endif
