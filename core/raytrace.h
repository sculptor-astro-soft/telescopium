/* Telescopium — sistemas ópticos con trazado de rayos: superficies cónicas y asféricas, lentes y espejos, el foco,
 * los diagramas de puntos, la aberración longitudinal, el foco contra la longitud de onda, los abanicos de rayos y el
 * frente de onda (con sus Zernike de Noll y el Strehl).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Convenciones (las de OSLO y Zemax): las superficies se listan desde el cielo; la luz entra en +z; el radio es
 * positivo si el centro de curvatura está hacia +z (un espejo cóncavo que recibe la luz tiene radio negativo); el
 * espesor es la distancia a la superficie siguiente, negativa después de un número impar de espejos; el vidrio es
 * el medio que sigue a la superficie ("" el aire, "MIRROR" un espejo). El objeto está en el infinito y la pupila de
 * entrada es la primera superficie (la abertura); la obstrucción central tapa los rayos con ρ < ε. Sin GTK ni GLib.
 */
#ifndef TS_RAYTRACE_H
#define TS_RAYTRACE_H

#define RT_MAXS 24       /* superficies */
#define RT_MAXW 5        /* longitudes de onda */
#define RT_NZ   37       /* Zernike de Noll, 1 … 37 */

typedef struct {
    double r;            /* radio, mm (0 = plana) */
    double k;            /* cónica */
    double a[4];         /* asféricos de r⁴, r⁶, r⁸, r¹⁰ */
    double t;            /* espesor hasta la superficie siguiente (la última: hasta el plano imagen) */
    char   glass[32];    /* "" aire, "MIRROR" espejo, o el nombre del vidrio */
    double sd;           /* semidiámetro libre (0 = el que usan los rayos) */
    char   note[48];     /* «primario», «secundario», «corrector»… */
} RtSurf;

enum { RT_FOCUS_BEST, RT_FOCUS_PARAXIAL, RT_FOCUS_FIXED };

typedef struct {
    char   name[96];
    int    n;                    /* superficies */
    RtSurf s[RT_MAXS];
    double aperture;             /* diámetro de la pupila de entrada, mm */
    double obstruction;          /* diámetro de la obstrucción / abertura */
    double field_deg;            /* el campo máximo (semiángulo), grados */
    int    nw;
    double wl[RT_MAXW];          /* µm; wl[0] es la principal */
    double wt[RT_MAXW];          /* pesos para lo policromático */
    int    focus;                /* RT_FOCUS_*: cómo se pone el plano imagen */
    double focus_shift;          /* mm, sumados al foco elegido */
} RtSystem;

typedef struct {
    double x, y, z, l, m, n;     /* posición y cosenos directores */
    double opl;                  /* camino óptico desde el frente de onda de entrada, mm */
    int    ok;
} RtRay;

/* El sistema vacío con las longitudes de onda visuales (e principal; F, C, g) y foco óptimo. */
void rt_system_init(RtSystem *s);
int  rt_system_valid(const RtSystem *s, char *err, int n);      /* vidrios conocidos, radios posibles… */
double rt_z_of(const RtSystem *s, int i);                       /* z del vértice de la superficie i (la primera en 0) */
double rt_image_z(const RtSystem *s);                           /* z del plano imagen tal como está en la tabla */

/* La sagita de una superficie a la altura r (mm); 0 si r está fuera de la cónica. */
int  rt_sag(const RtSurf *f, double r, double *z);
double rt_zernike(int j, double rho, double theta);   /* Noll, normalizado a RMS 1 */

/* Traza un rayo desde la pupila de entrada: coordenadas normalizadas (px, py) en el círculo unidad, campo hy en
 * fracciones del máximo (en y), longitud de onda λ (µm). Termina en el plano z = zimg. Guarda en path (si no es NULL)
 * los puntos de cada superficie: path[0] la entrada, path[i + 1] la superficie i, path[n + 1] el plano imagen. */
int  rt_trace(const RtSystem *s, double px, double py, double hy, double lam, double zimg, RtRay *out, double (*path)[3]);

/* Paraxial (con rayos reales muy cerca del eje): focal efectiva, foco (z), tiraje desde la última superficie, la
 * pupila de salida (z) y la relación focal. */
typedef struct {
    double efl, f_number, focus_z, bfl, xp_z;
} RtParax;
int  rt_paraxial(const RtSystem *s, double lam, RtParax *p);

/* El plano imagen: el foco paraxial de la λ principal, el de mejor frente de onda (policromático) o el de la tabla. */
double rt_focus_z(const RtSystem *s);

/* El frente de onda en la pupila de salida para un campo y una λ, respecto de la esfera de referencia centrada en
 * el rayo principal sobre el plano zimg (o en el mejor foco si best != 0): coeficientes de Noll (ondas), RMS (sin
 * pistón ni inclinaciones), P-V, Strehl (|⟨e^{2πiW}⟩|²) y la posición del centro de la referencia. */
typedef struct {
    double z[RT_NZ + 1];         /* z[1] … z[37], ondas RMS */
    double rms, pv, strehl;
    double cx, cy, cz;           /* centro de la esfera de referencia */
    int    ok;
} RtWave;
int  rt_wavefront(const RtSystem *s, double hy, double lam, double zimg, RtWave *w);
/* Lo mismo en una malla n × n (ondas, NAN fuera de la pupila), para dibujar o pasar al simulador. */
int  rt_wave_map(const RtSystem *s, double hy, double lam, double zimg, int n, float *map);

/* Diagrama de puntos: hasta nmax puntos (x, y en mm respecto del rayo principal de la λ principal) de anillos
 * hexapolares, en el plano zimg. Devuelve cuántos; rms (mm) y el radio geométrico. */
int  rt_spot(const RtSystem *s, double hy, double lam, double zimg, int rings, double *xy, int nmax, double cxy[2],
             double *rms, double *rgeo);

/* Aberración longitudinal: dónde cruza el eje un rayo meridional de altura h (0 – 1), en mm respecto de zref. */
double rt_longitudinal(const RtSystem *s, double h, double lam, double zref);
/* Abanicos: el error transversal (mm) en y del rayo (0, py) y en x del rayo (px, 0), respecto del principal. */
int  rt_fan(const RtSystem *s, double hy, double lam, double zimg, double p, double *ey, double *ex);

/* Las propiedades policromáticas en el plano zimg: Strehl ponderado y RMS de los puntos. */
typedef struct {
    RtParax par;                 /* a la λ principal */
    double zimg;
    double strehl[RT_MAXW], rms_w[RT_MAXW];   /* en el eje, por λ */
    double strehl_poly;          /* ponderado con los pesos */
    double spot_rms[RT_MAXW], spot_geo[RT_MAXW];
    double airy_um;              /* radio del disco de Airy a la λ principal, µm */
    double focus_lam[RT_MAXW];   /* foco paraxial por λ, mm respecto del de la principal */
    double sec_spectrum;         /* el foco más lejos menos el más cerca entre F, e y C (si están), mm */
} RtSummary;
int  rt_summary(const RtSystem *s, RtSummary *u);

/* Las plantillas: arman el sistema y lo resuelven (radios, cónicas o asféricos) para que dé la focal pedida y quede
 * corregido. glass1/glass2: los vidrios de un doblete ("" = los de siempre). */
enum { RT_T_SINGLET, RT_T_DOUBLET, RT_T_DOUBLET_AIR, RT_T_ED, RT_T_SPHERE, RT_T_NEWTON, RT_T_CASS, RT_T_RC, RT_T_DK,
       RT_T_SCT, RT_T_MAK, RT_T_SCHMIDT, RT_T_N };
extern const char *const RT_TEMPLATE_KEYS[RT_T_N];
extern const char *const RT_TEMPLATE_NAMES[RT_T_N];   /* N_() */
int  rt_template(RtSystem *s, int t, double aperture, double focal, const char *glass1, const char *glass2,
                 char *err, int nerr);

/* Optimización por mínimos cuadrados amortiguados (Levenberg-Marquardt) de algunas variables para unos objetivos. */
enum { RT_V_R, RT_V_K, RT_V_A4, RT_V_A6, RT_V_T };
typedef struct { int surf, what, tie; } RtVar;   /* tie: otra superficie con el mismo valor (−1 ninguna) */
enum { RT_O_EFL, RT_O_Z, RT_O_CHROM, RT_O_COMA, RT_O_BFL };
typedef struct { int what; double target, weight; int j; } RtGoal;  /* j: el Zernike para RT_O_Z */
double rt_optimize(RtSystem *s, const RtVar *v, int nv, const RtGoal *g, int ng, int iters);

#endif
