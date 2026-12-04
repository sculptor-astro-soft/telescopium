/* Telescopium — el análisis del star test (ver stfit.h). Pasado a C desde startest_fit.py de startest-android.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "stfit.h"

#include <math.h>
#include <stdio.h>
#include <pthread.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

/* Los términos de 4.º y 5.º orden (astigmatismo y coma secundarios, cuadrifolio) van en el ajuste aunque casi siempre
 * son chicos: sin ellos el ajuste los pasa a sus parientes de orden bajo, y amplificados (5 nm de astigmatismo
 * secundario salían como 15 nm de astigmatismo; lo mostró el banco de pruebas de Roddier Test, de F. Mauri). */
const int ST_ZKEYS[ST_NZ] = { 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 22, 37 };
const char *const ST_PNAMES[ST_NP] = { "W20 extra", "W20 intra", "dx extra", "dy extra", "dx intra", "dy intra",
                                       "blur", "escala", "gamma", "Z5", "Z6", "Z7", "Z8", "Z9", "Z10", "Z11", "Z12", "Z13", "Z14", "Z15",
                                       "Z16", "Z17", "Z22", "Z37" };
enum { P_W20E, P_W20I, P_DXE, P_DYE, P_DXI, P_DYI, P_BLUR, P_SCALE, P_GAMMA, P_Z };
#define ZI(noll) (P_Z + zindex(noll))

static int zindex(int noll)
{
    for (int k = 0; k < ST_NZ; k++) if (ST_ZKEYS[k] == noll) return k;
    return -1;
}

void ts_st_opts_default(TsStOpts *o)
{
    memset(o, 0, sizeof *o);
    o->aperture = 80;
    o->focal = 1200;
    o->lambda_nm = 540;
    o->fix_scale = 1;
    o->fit_gamma = 1;
    o->fit_z37 = 1;
    o->max_nfev = 60;
    o->nstarts = 2;
    o->starts[0] = 0.05;
    o->starts[1] = -0.05;
}

void ts_st_result_free(TsStResult *r)
{
    free(r->dex); free(r->din); free(r->mex); free(r->min);
    r->dex = r->din = r->mex = r->min = NULL;
}

int ts_st_choose_bin(double pixel_um, double lambda_nm, double N)
{
    double q = lambda_nm * 1e-3 * N / pixel_um;
    int b = (int)lround(q / 2.8);
    return b < 1 ? 1 : b > 8 ? 8 : b;
}

double ts_st_distance_sa_nm(double D, double f, double s_m)
{
    /* W040 de un espejo de focal f con el objeto a s (la cónica se cancela entre el infinito y s): y⁴/(4R³)·
     * [((m+1)/(m−1))² − 1], con R = 2f, y = D/2 y m el aumento; negativo = sobrecorrección. Z11 = W040/(6√5) */
    double s = s_m * 1000;
    if (!(s > f) || !(f > 0)) return 0;
    double Rm = 2 * f, v = f * s / (s - f), mag = -v / s;
    double w040 = pow(D / 2, 4) / (4 * Rm * Rm * Rm) * (-1 + pow((mag + 1) / (mag - 1), 2));
    return w040 / (6 * sqrt(5.0)) * 1e6;
}

double ts_st_z(const TsStResult *r, int noll)
{
    int k = zindex(noll);
    return k >= 0 ? r->p[P_Z + k] : 0;
}

/* ---------- FFT con tablas: la usa muchas veces el ajuste ---------- */

typedef struct {
    int n;
    int *rev;
    float *tw;          /* e^{-2πik/n}, k < n/2 */
} Plan;

static int plan_make(Plan *p, int n)
{
    p->n = n;
    p->rev = malloc(sizeof(int) * (size_t)n);
    p->tw = malloc(sizeof(float) * (size_t)n);
    if (!p->rev || !p->tw) return -1;
    int bits = 0;
    while ((1 << bits) < n) bits++;
    for (int i = 0; i < n; i++) {
        int r = 0;
        for (int b = 0; b < bits; b++) if (i & (1 << b)) r |= 1 << (bits - 1 - b);
        p->rev[i] = r;
    }
    for (int k = 0; k < n / 2; k++) {
        p->tw[2 * k] = (float)cos(2 * M_PI * k / n);
        p->tw[2 * k + 1] = (float)-sin(2 * M_PI * k / n);
    }
    return 0;
}

static void plan_free(Plan *p) { free(p->rev); free(p->tw); }

static void fft_line(const Plan *p, float *d)
{
    int n = p->n;
    for (int i = 0; i < n; i++) {
        int j = p->rev[i];
        if (i < j) {
            float t = d[2 * i]; d[2 * i] = d[2 * j]; d[2 * j] = t;
            t = d[2 * i + 1]; d[2 * i + 1] = d[2 * j + 1]; d[2 * j + 1] = t;
        }
    }
    for (int len = 2; len <= n; len <<= 1) {
        int step = n / len, h = len / 2;
        for (int i = 0; i < n; i += len)
            for (int k = 0; k < h; k++) {
                float c = p->tw[2 * k * step], s = p->tw[2 * k * step + 1];
                float *a = d + 2 * (i + k), *b = d + 2 * (i + k + h);
                float br = b[0] * c - b[1] * s, bi = b[0] * s + b[1] * c;
                b[0] = a[0] - br; b[1] = a[1] - bi;
                a[0] += br; a[1] += bi;
            }
    }
}

/* ---------- el modelo ---------- */

typedef struct {
    int ng, crop;
    int os;                      /* submuestreo del modelo: cada píxel de la cámara son os × os de la malla (λN/píxel < 1) */
    double R0, obs;
    Plan plan;
    float *rr, *th;              /* radio y ángulo de cada píxel de la malla, centrada en ng/2 */
} Model;

typedef struct {                 /* lo que necesita cada hilo */
    float *field;                /* 2·ng² */
    float *col;                  /* 2·ng */
    float *img;                  /* crop² */
    float *tmp;                  /* crop² */
    double Rcache;
    float *P, *Z[ST_NZ];         /* pupila y mapas de Zernike para el radio Rcache */
    int y0, y1;                  /* filas de la malla que tienen pupila */
} Work;

static void zernike_all(double r, double t, float out[ST_NZ])
{
    double r2 = r * r, r3 = r2 * r, r4 = r2 * r2, r6 = r4 * r2, r8 = r4 * r4;
    out[0] = (float)(sqrt(6.0) * r2 * sin(2 * t));
    out[1] = (float)(sqrt(6.0) * r2 * cos(2 * t));
    out[2] = (float)(sqrt(8.0) * (3 * r3 - 2 * r) * sin(t));
    out[3] = (float)(sqrt(8.0) * (3 * r3 - 2 * r) * cos(t));
    out[4] = (float)(sqrt(8.0) * r3 * sin(3 * t));
    out[5] = (float)(sqrt(8.0) * r3 * cos(3 * t));
    out[6] = (float)(sqrt(5.0) * (6 * r4 - 6 * r2 + 1));
    double a4 = sqrt(10.0) * (4 * r4 - 3 * r2), c5 = sqrt(12.0) * (10 * r4 * r - 12 * r3 + 3 * r);
    out[7] = (float)(a4 * cos(2 * t));                       /* Z12, Z13: astigmatismo secundario */
    out[8] = (float)(a4 * sin(2 * t));
    out[9] = (float)(sqrt(10.0) * r4 * cos(4 * t));          /* Z14, Z15: cuadrifolio */
    out[10] = (float)(sqrt(10.0) * r4 * sin(4 * t));
    out[11] = (float)(c5 * cos(t));                          /* Z16, Z17: coma secundaria */
    out[12] = (float)(c5 * sin(t));
    out[13] = (float)(sqrt(7.0) * (20 * r6 - 30 * r4 + 12 * r2 - 1));
    out[14] = (float)(3.0 * (70 * r8 - 140 * r6 + 90 * r4 - 20 * r2 + 1));
}

static int work_init(Work *w, const Model *m)
{
    memset(w, 0, sizeof *w);
    size_t n2 = (size_t)m->ng * m->ng, cm = (size_t)m->crop * m->os, c2 = cm * cm;
    w->field = malloc(sizeof(float) * 2 * n2);
    w->col = malloc(sizeof(float) * 2 * (size_t)m->ng);
    w->img = malloc(sizeof(float) * c2);
    w->tmp = malloc(sizeof(float) * (c2 > (size_t)m->ng * 2 ? c2 : (size_t)m->ng * 2));
    w->P = malloc(sizeof(float) * n2);
    for (int k = 0; k < ST_NZ; k++) w->Z[k] = malloc(sizeof(float) * n2);
    if (!w->field || !w->col || !w->img || !w->tmp || !w->P) return -1;
    for (int k = 0; k < ST_NZ; k++) if (!w->Z[k]) return -1;
    w->Rcache = -1;
    return 0;
}

static void work_free(Work *w)
{
    free(w->field); free(w->col); free(w->img); free(w->tmp); free(w->P);
    for (int k = 0; k < ST_NZ; k++) free(w->Z[k]);
}

/* La pupila con borde suave y los Zernike para un radio R (se recalculan solo si cambia). */
static void work_radius(Work *w, const Model *m, double R)
{
    if (R == w->Rcache) return;
    int ng = m->ng;
    w->y0 = ng; w->y1 = -1;
    for (int y = 0; y < ng; y++)
        for (int x = 0; x < ng; x++) {
            size_t k = (size_t)y * ng + x;
            double rr = m->rr[k];
            double P = R - rr + 0.5;
            P = P < 0 ? 0 : P > 1 ? 1 : P;
            if (m->obs > 0) {
                double q = rr - m->obs * R + 0.5;
                P *= q < 0 ? 0 : q > 1 ? 1 : q;
            }
            w->P[k] = (float)P;
            if (P > 0) {
                if (y < w->y0) w->y0 = y;
                if (y > w->y1) w->y1 = y;
                float z[ST_NZ];
                double r = rr / R;
                zernike_all(r < 1 ? r : 1, m->th[k], z);
                for (int j = 0; j < ST_NZ; j++) w->Z[j][k] = z[j];
            }
        }
    w->Rcache = R;
}

/* La imagen de la estrella en la malla, recortada a crop × crop alrededor del centro: |FFT(P e^{2πiW})|². */
static void psf_crop(Work *w, const Model *m, double R, double w20, const double *a, double sx, double sy, float *out,
                     int crop)
{
    work_radius(w, m, R);
    int ng = m->ng, h = ng / 2;
    memset(w->field, 0, sizeof(float) * 2 * (size_t)ng * ng);
    for (int y = w->y0; y <= w->y1; y++) {
        int yy = (y - h + ng) % ng;                       /* ifftshift: el centro de la malla al índice 0 */
        for (int x = 0; x < ng; x++) {
            size_t k = (size_t)y * ng + x;
            float P = w->P[k];
            if (P <= 0) continue;
            double r = m->rr[k] / R;
            double W = w20 * r * r + (sx * (x - h) + sy * (y - h)) / ng;
            for (int j = 0; j < ST_NZ; j++) if (a[j] != 0) W += a[j] * w->Z[j][k];
            double ph = 2 * M_PI * W;
            int xx = (x - h + ng) % ng;
            float *f = w->field + 2 * ((size_t)yy * ng + xx);
            f[0] = (float)(P * cos(ph));
            f[1] = (float)(P * sin(ph));
        }
    }
    /* filas: solo las que tienen pupila (las demás son cero y su FFT también) */
    for (int y = w->y0; y <= w->y1; y++) {
        int yy = (y - h + ng) % ng;
        fft_line(&m->plan, w->field + 2 * (size_t)yy * ng);
    }
    /* columnas: solo las que caen en el recorte después del fftshift */
    int c0 = h - crop / 2;
    for (int cx = 0; cx < crop; cx++) {
        int x = (c0 + cx + h) % ng;                       /* columna antes del fftshift */
        for (int y = 0; y < ng; y++) {
            w->col[2 * y] = w->field[2 * ((size_t)y * ng + x)];
            w->col[2 * y + 1] = w->field[2 * ((size_t)y * ng + x) + 1];
        }
        fft_line(&m->plan, w->col);
        for (int cy = 0; cy < crop; cy++) {
            int y = (c0 + cy + h) % ng;
            float re = w->col[2 * y], im = w->col[2 * y + 1];
            out[(size_t)cy * crop + cx] = re * re + im * im;
        }
    }
}

/* El máximo de la imagen completa (para el Strehl): todas las columnas. */
static double psf_peak(Work *w, const Model *m, double R, double w20, const double *a)
{
    int ng = m->ng;
    /* el pico está cerca del centro: alcanza con un recorte de 64 */
    int c = ng < 64 ? ng : 64;
    float *buf = malloc(sizeof(float) * (size_t)c * c);
    if (!buf) return 0;
    psf_crop(w, m, R, w20, a, 0, 0, buf, c);
    double mx = 0;
    for (int k = 0; k < c * c; k++) if (buf[k] > mx) mx = buf[k];
    free(buf);
    return mx;
}

/* Desenfoque gaussiano separable, como scipy.ndimage.gaussian_filter (truncado a 4σ, borde reflejado). */
static void gauss_blur(float *img, float *tmp, int n, double sigma)
{
    int rad = (int)(4 * sigma + 0.5);
    if (rad < 1) return;
    double *k = malloc(sizeof(double) * (size_t)(2 * rad + 1)), s = 0;
    if (!k) return;
    for (int i = -rad; i <= rad; i++) { k[i + rad] = exp(-0.5 * i * i / (sigma * sigma)); s += k[i + rad]; }
    for (int i = 0; i <= 2 * rad; i++) k[i] /= s;
#define REFL(i) ((i) < 0 ? -(i) - 1 : (i) >= n ? 2 * n - (i) - 1 : (i))
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            double acc = 0;
            for (int i = -rad; i <= rad; i++) {
                int xi = x + i;
                while (xi < 0 || xi >= n) xi = REFL(xi);
                acc += k[i + rad] * img[(size_t)y * n + xi];
            }
            tmp[(size_t)y * n + x] = (float)acc;
        }
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            double acc = 0;
            for (int i = -rad; i <= rad; i++) {
                int yi = y + i;
                while (yi < 0 || yi >= n) yi = REFL(yi);
                acc += k[i + rad] * tmp[(size_t)yi * n + x];
            }
            img[(size_t)y * n + x] = (float)acc;
        }
#undef REFL
    free(k);
}

typedef struct {
    Model m;
    const float *dex, *din;
    int sym;
} Problem;

/* El modelo de una de las dos imágenes (extra si which = 0) con los parámetros p, en w->img. */
static void render(Work *w, const Problem *pb, const double *p, int which)
{
    const Model *m = &pb->m;
    double R = m->R0 * p[P_SCALE];
    double w20 = which == 0 ? p[P_W20E] : -(pb->sym ? p[P_W20E] : p[P_W20I]);
    double sx = which == 0 ? p[P_DXE] : p[P_DXI], sy = which == 0 ? p[P_DYE] : p[P_DYI];
    int os = m->os, cm = m->crop * os;
    /* el corrimiento y el desenfoque gaussiano van en píxeles de la cámara */
    psf_crop(w, m, R, w20, p + P_Z, sx * os, sy * os, w->img, cm);
    if (p[P_BLUR] > 0.05) gauss_blur(w->img, w->tmp, cm, p[P_BLUR] * os);
    if (os > 1) {
        /* cada píxel de la cámara integra os × os puntos de la malla */
        int c = m->crop;
        for (int y = 0; y < c; y++)
            for (int x = 0; x < c; x++) {
                double acc = 0;
                for (int v = 0; v < os; v++) {
                    const float *row = w->img + (size_t)(y * os + v) * cm + (size_t)x * os;
                    for (int u = 0; u < os; u++) acc += row[u];
                }
                w->tmp[(size_t)y * c + x] = (float)acc;
            }
        memcpy(w->img, w->tmp, sizeof(float) * (size_t)c * c);
    }
    size_t c2 = (size_t)m->crop * m->crop;
    double mx = 0;
    for (size_t k = 0; k < c2; k++) if (w->img[k] > mx) mx = w->img[k];
    if (mx <= 0) mx = 1;
    double g = p[P_GAMMA];
    for (size_t k = 0; k < c2; k++) {
        double v = w->img[k] / mx;
        w->img[k] = (float)(v > 0 ? pow(v, g) : 0);
    }
}

/* Brillo y fondo por mínimos cuadrados: dato ≈ a·sim + b. Escribe el residuo (a·sim + b − dato) en res. */
static void fit_amp_bg(const float *sim, const float *dat, size_t n, double *res, float *model_out)
{
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (size_t k = 0; k < n; k++) { sx += sim[k]; sy += dat[k]; sxx += (double)sim[k] * sim[k]; sxy += (double)sim[k] * dat[k]; }
    double den = n * sxx - sx * sx;
    double a = den != 0 ? (n * sxy - sx * sy) / den : 0, b = (sy - a * sx) / n;
    for (size_t k = 0; k < n; k++) {
        double v = a * sim[k] + b;
        if (res) res[k] = v - dat[k];
        if (model_out) model_out[k] = (float)v;
    }
}

static size_t nres(const Problem *pb) { return 2 * (size_t)pb->m.crop * pb->m.crop + ST_NZ; }

static void residuals(Work *w, const Problem *pb, const double *p, double *res)
{
    size_t c2 = (size_t)pb->m.crop * pb->m.crop;
    render(w, pb, p, 0);
    fit_amp_bg(w->img, pb->dex, c2, res, NULL);
    render(w, pb, p, 1);
    fit_amp_bg(w->img, pb->din, c2, res + c2, NULL);
    for (int k = 0; k < ST_NZ; k++) res[2 * c2 + k] = 0.02 * p[P_Z + k];   /* regularización suave */
}

/* ---------- Levenberg–Marquardt con cotas ---------- */

typedef struct {
    const Problem *pb;
    Work *works;
    int nthreads;
    double lo[ST_NP], hi[ST_NP], xs[ST_NP];
    int free_[ST_NP], nfree;
    double *J;                   /* m × nfree, por columnas */
    const double *r0;
    const double *x;
    int next;                    /* próxima columna a calcular (los hilos la toman) */
    pthread_mutex_t mu;
} Fitter;

static double step_for(const Fitter *F, int i, double x)
{
    double h = 1e-3 * (fabs(x) > 1 ? fabs(x) : 1);
    if (x + h > F->hi[i]) h = -h;                         /* hacia adentro de la cota */
    return h;
}

typedef struct { Fitter *F; int t; } Job;

static void *jac_worker(void *arg)
{
    Job *jb = arg;
    Fitter *F = jb->F;
    size_t m = nres(F->pb);
    double *res = malloc(sizeof(double) * m);
    double p[ST_NP];
    for (;;) {
        pthread_mutex_lock(&F->mu);
        int c = F->next++;
        pthread_mutex_unlock(&F->mu);
        if (c >= F->nfree || !res) break;
        int i = F->free_[c];
        memcpy(p, F->x, sizeof p);
        double h = step_for(F, i, p[i]);
        p[i] += h;
        if (F->pb->sym) p[P_W20I] = p[P_W20E];
        residuals(&F->works[jb->t], F->pb, p, res);
        double *col = F->J + (size_t)c * m;
        for (size_t k = 0; k < m; k++) col[k] = (res[k] - F->r0[k]) / h;
    }
    free(res);
    return NULL;
}

static void jacobian(Fitter *F, const double *x, const double *r0)
{
    F->x = x;
    F->r0 = r0;
    F->next = 0;
    pthread_t th[8];
    Job jobs[8];
    int nt = F->nthreads;
    for (int t = 1; t < nt; t++) {
        jobs[t].F = F; jobs[t].t = t;
        if (pthread_create(&th[t], NULL, jac_worker, &jobs[t])) { nt = t; break; }
    }
    jobs[0].F = F; jobs[0].t = 0;
    jac_worker(&jobs[0]);
    for (int t = 1; t < nt; t++) pthread_join(th[t], NULL);
}

static double sumsq(const double *r, size_t m)
{
    double s = 0;
    for (size_t k = 0; k < m; k++) s += r[k] * r[k];
    return s;
}

/* Resuelve A x = b (n × n simétrica definida positiva) por Cholesky; 0 si salió bien. */
static int chol_solve(double *A, double *b, int n)
{
    for (int j = 0; j < n; j++) {
        double s = A[j * n + j];
        for (int k = 0; k < j; k++) s -= A[j * n + k] * A[j * n + k];
        if (s <= 0) return -1;
        A[j * n + j] = sqrt(s);
        for (int i = j + 1; i < n; i++) {
            double t = A[i * n + j];
            for (int k = 0; k < j; k++) t -= A[i * n + k] * A[j * n + k];
            A[i * n + j] = t / A[j * n + j];
        }
    }
    for (int i = 0; i < n; i++) {
        double t = b[i];
        for (int k = 0; k < i; k++) t -= A[i * n + k] * b[k];
        b[i] = t / A[i * n + i];
    }
    for (int i = n - 1; i >= 0; i--) {
        double t = b[i];
        for (int k = i + 1; k < n; k++) t -= A[k * n + i] * b[k];
        b[i] = t / A[i * n + i];
    }
    return 0;
}

typedef struct {
    void (*progress)(double, void *);
    void *ud;
    volatile int *cancel;
    double f0, f1;               /* el tramo de la barra que le toca a este ajuste */
} Prog;

/* LM con escala x_scale, pasos recortados a las cotas. Devuelve la suma de cuadrados final; x queda en la solución. */
static double lm(Fitter *F, double *x, int max_nfev, int *nfev_out, const Prog *pr)
{
    const Problem *pb = F->pb;
    size_t m = nres(pb);
    int n = F->nfree;
    double *r = malloc(sizeof(double) * m), *rt = malloc(sizeof(double) * m);
    double A[ST_NP * ST_NP], A2[ST_NP * ST_NP], g[ST_NP], d[ST_NP], xt[ST_NP];
    if (!r || !rt) { free(r); free(rt); return INFINITY; }
    residuals(&F->works[0], pb, x, r);
    double cost = sumsq(r, m);
    int nfev = 1;
    double lambda = 1e-3;
    int need_jac = 1;
    while (nfev < max_nfev) {
        if (pr->cancel && *pr->cancel) break;
        if (need_jac) {
            jacobian(F, x, r);
            /* A = JᵀJ y g = Jᵀr, en las variables escaladas (x = xs·u) */
            for (int i = 0; i < n; i++) {
                const double *ci = F->J + (size_t)i * m;
                double si = F->xs[F->free_[i]];
                double gi = 0;
                for (size_t k = 0; k < m; k++) gi += ci[k] * r[k];
                g[i] = gi * si;
                for (int j = 0; j <= i; j++) {
                    const double *cj = F->J + (size_t)j * m;
                    double s = 0;
                    for (size_t k = 0; k < m; k++) s += ci[k] * cj[k];
                    A[i * n + j] = A[j * n + i] = s * si * F->xs[F->free_[j]];
                }
            }
            need_jac = 0;
        }
        /* paso de Marquardt */
        memcpy(A2, A, sizeof(double) * n * n);
        for (int i = 0; i < n; i++) { A2[i * n + i] += lambda * (A[i * n + i] + 1e-12); d[i] = -g[i]; }
        if (chol_solve(A2, d, n)) { lambda *= 10; if (lambda > 1e12) break; continue; }
        memcpy(xt, x, sizeof xt);
        double dxmax = 0;
        for (int i = 0; i < n; i++) {
            int k = F->free_[i];
            double v = x[k] + d[i] * F->xs[k];
            v = v < F->lo[k] ? F->lo[k] : v > F->hi[k] ? F->hi[k] : v;
            double rel = fabs(v - x[k]) / (F->xs[k] * (1 + fabs(x[k]) / F->xs[k]));
            if (rel > dxmax) dxmax = rel;
            xt[k] = v;
        }
        if (pb->sym) xt[P_W20I] = xt[P_W20E];
        residuals(&F->works[0], pb, xt, rt);
        nfev++;
        double ct = sumsq(rt, m);
        if (pr->progress) pr->progress(pr->f0 + (pr->f1 - pr->f0) * nfev / (double)max_nfev, pr->ud);
        if (ct < cost) {
            double rel = (cost - ct) / cost;
            memcpy(x, xt, sizeof xt);
            double *t = r; r = rt; rt = t;
            cost = ct;
            lambda = lambda / 3 > 1e-9 ? lambda / 3 : 1e-9;
            need_jac = 1;
            if (rel < 1e-8 || dxmax < 1e-8) break;
        } else {
            lambda *= 4;
            if (lambda > 1e10) break;
        }
    }
    free(r);
    free(rt);
    if (nfev_out) *nfev_out += nfev;
    return cost;
}

/* ---------- preparar las imágenes ---------- */

static double median(float *v, size_t n)
{
    if (!n) return 0;
    /* selección rápida (Hoare) */
    size_t lo = 0, hi = n - 1, k = n / 2;
    while (lo < hi) {
        float piv = v[(lo + hi) / 2];
        size_t i = lo, j = hi;
        while (i <= j) {
            while (v[i] < piv) i++;
            while (v[j] > piv) j--;
            if (i <= j) { float t = v[i]; v[i] = v[j]; v[j] = t; i++; if (j == 0) break; j--; }
        }
        if (k <= j) hi = j;
        else if (k >= i) lo = i;
        else break;
    }
    double m = v[k];
    if (!(n & 1)) {   /* la mediana de numpy con n par: el promedio de los dos del medio */
        float mx = -INFINITY;
        for (size_t t = 0; t < k; t++) if (v[t] > mx) mx = v[t];
        m = 0.5 * (m + mx);
    }
    return m;
}

static int cmpf(const void *a, const void *b)
{
    float x = *(const float *)a, y = *(const float *)b;
    return x < y ? -1 : x > y;
}

/* Como preprocess() de startest_fit.py: fondo (mediana del borde de 20 px) restado, recorte centrado en el centroide,
 * normalizado al máximo; y el diámetro equivalente del disco. */
static float *prepare(const TsImage *g, int crop, double *diam)
{
    int w = g->w, h = g->h;
    size_t nb = 0;
    int bw = 20 < h ? 20 : h, bh = 20 < w ? 20 : w;
    float *border = malloc(sizeof(float) * (size_t)(2 * bw * w + 2 * bh * h));
    float *out = calloc((size_t)crop * crop, sizeof(float));
    if (!border || !out) { free(border); free(out); return NULL; }
    for (int y = 0; y < bw; y++) for (int x = 0; x < w; x++) border[nb++] = g->px[(size_t)y * w + x];
    for (int y = h - bw; y < h; y++) for (int x = 0; x < w; x++) border[nb++] = g->px[(size_t)y * w + x];
    for (int y = 0; y < h; y++) for (int x = 0; x < bh; x++) border[nb++] = g->px[(size_t)y * w + x];
    for (int y = 0; y < h; y++) for (int x = w - bh; x < w; x++) border[nb++] = g->px[(size_t)y * w + x];
    double bg = median(border, nb);
    free(border);
    double s = 0, sx = 0, sy = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double v = g->px[(size_t)y * w + x] - bg;
            if (v < 0) v = 0;
            s += v; sx += v * x; sy += v * y;
        }
    if (s <= 0) { free(out); return NULL; }
    int cx = (int)lround(sx / s), cy = (int)lround(sy / s), h2 = crop / 2;
    for (int j = 0; j < crop; j++)
        for (int i = 0; i < crop; i++) {
            int x = cx - h2 + i, y = cy - h2 + j;
            if (x < 0 || y < 0 || x >= w || y >= h) continue;
            double v = g->px[(size_t)y * w + x] - bg;
            out[(size_t)j * crop + i] = (float)(v > 0 ? v : 0);
        }
    size_t c2 = (size_t)crop * crop;
    float *sorted = malloc(sizeof(float) * c2);
    double mx = 0;
    for (size_t k = 0; k < c2; k++) if (out[k] > mx) mx = out[k];
    if (sorted) {
        memcpy(sorted, out, sizeof(float) * c2);
        qsort(sorted, c2, sizeof(float), cmpf);
        /* percentil 99 con interpolación lineal, como numpy */
        double pos = 0.99 * (c2 - 1);
        size_t i0 = (size_t)pos;
        double p99 = sorted[i0] + (pos - i0) * ((i0 + 1 < c2 ? sorted[i0 + 1] : sorted[i0]) - sorted[i0]);
        size_t cnt = 0;
        for (size_t k = 0; k < c2; k++) cnt += out[k] > 0.4 * p99;
        *diam = 2 * sqrt(cnt / M_PI);
        free(sorted);
    }
    if (mx <= 0) mx = 1;
    for (size_t k = 0; k < c2; k++) out[k] = (float)(out[k] / mx);
    return out;
}

/* ---------- Strehl, RMS y P-V en el mejor foco ---------- */

static void stats(Work *w, const Model *m, const double *p, const int *drop, int ndrop, TsStStats *st, double *wbest)
{
    double a[ST_NZ];
    memcpy(a, p + P_Z, sizeof a);
    for (int i = 0; i < ndrop; i++) a[zindex(drop[i])] = 0;
    double R = m->R0 * p[P_SCALE];
    double zero[ST_NZ] = { 0 };
    double ideal = psf_peak(w, m, R, 0, zero);
    /* el mejor foco: el pico más alto entre −0,6 y +0,6 ondas (búsqueda de sección áurea) */
    double lo = -0.6, hi = 0.6, gr = (sqrt(5.0) - 1) / 2;
    double x1 = hi - gr * (hi - lo), x2 = lo + gr * (hi - lo);
    double f1 = psf_peak(w, m, R, x1, a), f2 = psf_peak(w, m, R, x2, a);
    for (int it = 0; it < 32; it++) {
        if (f1 > f2) { hi = x2; x2 = x1; f2 = f1; x1 = hi - gr * (hi - lo); f1 = psf_peak(w, m, R, x1, a); }
        else { lo = x1; x1 = x2; f1 = f2; x2 = lo + gr * (hi - lo); f2 = psf_peak(w, m, R, x2, a); }
    }
    double wb = f1 > f2 ? x1 : x2, peak = f1 > f2 ? f1 : f2;
    st->strehl = ideal > 0 ? peak / ideal : 0;
    /* RMS y P-V del frente de onda en la parte iluminada */
    int ng = m->ng;
    double s = 0, s2 = 0, mn = 1e300, mxv = -1e300;
    long cnt = 0;
    for (size_t k = 0; k < (size_t)ng * ng; k++) {
        double r = m->rr[k] / R;
        if (r > 1 || r < m->obs) continue;
        float z[ST_NZ];
        zernike_all(r, m->th[k], z);
        double W = wb * r * r;
        for (int j = 0; j < ST_NZ; j++) W += a[j] * z[j];
        s += W; s2 += W * W; cnt++;
        if (W < mn) mn = W;
        if (W > mxv) mxv = W;
    }
    double mean = cnt ? s / cnt : 0;
    st->rms = cnt ? sqrt(fabs(s2 / cnt - mean * mean)) : 0;
    st->pv = cnt ? mxv - mn : 0;
    st->marechal = exp(-pow(2 * M_PI * st->rms, 2));
    if (wbest) *wbest = wb;
}

/* ---------- avisos ---------- */

static void warn(TsStResult *r, int code, double a, double b, double c, const char *what)
{
    if (r->nwarn >= ST_MAXWARN) return;
    TsStWarn *w = &r->warn[r->nwarn++];
    w->code = code; w->a = a; w->b = b; w->c = c;
    snprintf(w->what, sizeof w->what, "%s", what ? what : "");
}

/* ---------- inversa (pseudo) de una matriz simétrica por Jacobi ---------- */

static void sym_pinv(double *A, int n)
{
    double V[ST_NP * ST_NP];
    for (int i = 0; i < n * n; i++) V[i] = 0;
    for (int i = 0; i < n; i++) V[i * n + i] = 1;
    for (int sweep = 0; sweep < 60; sweep++) {
        double off = 0;
        for (int i = 0; i < n; i++) for (int j = i + 1; j < n; j++) off += A[i * n + j] * A[i * n + j];
        if (off < 1e-30) break;
        for (int p = 0; p < n; p++)
            for (int q = p + 1; q < n; q++) {
                double apq = A[p * n + q];
                if (fabs(apq) < 1e-300) continue;
                double th = (A[q * n + q] - A[p * n + p]) / (2 * apq);
                double t = (th >= 0 ? 1 : -1) / (fabs(th) + sqrt(th * th + 1));
                double c = 1 / sqrt(t * t + 1), s = t * c;
                for (int k = 0; k < n; k++) {
                    double akp = A[k * n + p], akq = A[k * n + q];
                    A[k * n + p] = c * akp - s * akq;
                    A[k * n + q] = s * akp + c * akq;
                }
                for (int k = 0; k < n; k++) {
                    double apk = A[p * n + k], aqk = A[q * n + k];
                    A[p * n + k] = c * apk - s * aqk;
                    A[q * n + k] = s * apk + c * aqk;
                }
                for (int k = 0; k < n; k++) {
                    double vkp = V[k * n + p], vkq = V[k * n + q];
                    V[k * n + p] = c * vkp - s * vkq;
                    V[k * n + q] = s * vkp + c * vkq;
                }
            }
    }
    double ev[ST_NP], emax = 0;
    for (int i = 0; i < n; i++) { ev[i] = A[i * n + i]; if (fabs(ev[i]) > emax) emax = fabs(ev[i]); }
    for (int i = 0; i < n; i++)
        for (int j = 0; j < n; j++) {
            double s = 0;
            for (int k = 0; k < n; k++) if (fabs(ev[k]) > 1e-15 * emax) s += V[i * n + k] * V[j * n + k] / ev[k];
            A[i * n + j] = s;
        }
}

/* números normales deterministas (Box–Muller sobre un generador congruencial) */
static double gauss_rand(unsigned long long *s)
{
    double u1, u2;
    *s = *s * 6364136223846793005ULL + 1442695040888963407ULL;
    u1 = ((*s >> 11) + 0.5) / 9007199254740992.0;
    *s = *s * 6364136223846793005ULL + 1442695040888963407ULL;
    u2 = ((*s >> 11) + 0.5) / 9007199254740992.0;
    return sqrt(-2 * log(u1)) * cos(2 * M_PI * u2);
}

static int cmpd(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

static double pct(const double *v, int n, double p)
{
    double pos = p / 100 * (n - 1);
    int i = (int)pos;
    return i + 1 < n ? v[i] + (pos - i) * (v[i + 1] - v[i]) : v[n - 1];
}

/* ---------- el ajuste completo ---------- */

static int next_pow2(int n)
{
    int p = 64;
    while (p < n) p <<= 1;
    return p;
}

int ts_st_fit(const TsImage *extra, const TsImage *intra, const TsStOpts *o, TsStResult *r,
              void (*progress)(double, void *), void *ud, volatile int *cancel)
{
    memset(r, 0, sizeof *r);
    if (!extra || !intra || !extra->px || !intra->px) { snprintf(r->err, sizeof r->err, "faltan las imágenes"); return -1; }
    if (!(o->pixel_um > 0) || !(o->aperture > 0) || !(o->focal > 0)) { snprintf(r->err, sizeof r->err, "faltan el píxel, la abertura o la focal"); return -1; }
    double lam = o->lambda_nm * 1e-3;                     /* µm */
    /* estrella artificial a una distancia s: la imagen se forma F²/(s − F) detrás del foco y el haz llega con la focal
     * efectiva F + F²/(s − F); además agrega esférica (Roddier Test 2.14, F. Mauri, manual técnico 2.15) */
    double Fo = o->focal;
    r->focal_eff = Fo;
    if (o->star_distance_m > 0) {
        double s = o->star_distance_m * 1000;
        if (s <= 3 * Fo) {
            snprintf(r->err, sizeof r->err, "la estrella artificial a %.4g m está demasiado cerca para una focal de %.0f mm",
                     o->star_distance_m, Fo);
            return -1;
        }
        r->focal_eff = Fo + Fo * Fo / (s - Fo);
        double f = o->mirror_focal_mm > 0 ? o->mirror_focal_mm : Fo;
        r->sa_distance = ts_st_distance_sa_nm(o->aperture, f, o->star_distance_m) / o->lambda_nm;
        r->sa_removed = o->mirror_focal_mm > 0;
        if (!r->sa_removed) warn(r, STW_DISTANCE_SA, fabs(r->sa_distance) * o->lambda_nm, o->star_distance_m, 0, NULL);
    }
    double N = r->focal_eff / o->aperture;
    r->N = N;
    r->q = lam * N / o->pixel_um;
    if (r->q < 1) warn(r, STW_SAMPLING_LOW, r->q, 0, 0, NULL);
    else if (r->q < 2) warn(r, STW_SAMPLING_TIGHT, r->q, 0, 0, NULL);
    int bin = o->bin > 0 ? o->bin : ts_st_choose_bin(o->pixel_um, o->lambda_nm, N);
    const TsImage *src[2] = { extra, intra };
    const char *names[2] = { "extra", "intra" };
    float *prep[2] = { NULL, NULL };
    double diam[2] = { 0, 0 };

    /* el disco medido en toda la imagen: con desenfoques grandes no entra en el recorte de siempre */
    double dmax = 0;
    for (int i = 0; i < 2; i++) {
        TsImage b;
        if (ts_image_bin(src[i], bin, &b)) { snprintf(r->err, sizeof r->err, "sin memoria"); goto fail; }
        int side = (b.w < b.h ? b.w : b.h) & ~1;
        double d = 0;
        float *t = prepare(&b, side, &d);
        ts_image_free(&b);
        if (!t) { snprintf(r->err, sizeof r->err, "no se encontró la estrella en la imagen %s", names[i]); goto fail; }
        free(t);
        if (d * bin > dmax) dmax = d * bin;
    }
    /* el desenfoque más grande que puede tomar el ajuste (las cotas son ±30 %) */
    double wmax = 1.3 * dmax * o->pixel_um * N / 1e3 / (8 * N * N * lam * 1e-3);
    /* con discos grandes, más binning (el disco binneado de unos 320 px, sin bajar de 0,8 de λN/píxel) */
    if (o->bin <= 0 && dmax / bin > 320) {
        double q = lam * N / o->pixel_um;
        int want = (int)ceil(dmax / 320), lim = (int)floor(q / 0.8);
        if (want > lim) want = lim;
        if (want > bin) bin = want > 8 ? 8 : want;
    }
    r->bin = bin;
    double pix = o->pixel_um * bin;
    r->pix_eff = pix;
    /* la malla: 128 λN/píxel, o más con desenfoque grande: la pupila tiene que muestrear la fase (radio > 5,5 W20 px)
     * y el disco tiene que entrar con margen (unas 11 W20 λN/píxel); hasta 1024 por la memoria. Con λN/píxel < 1 la
     * imagen está submuestreada: el modelo se calcula os veces más fino y se integra en cada píxel */
    double cg = 128;
    if (11 * wmax > cg) cg = 11 * wmax;
    int os = 1;
    if (lam * N / pix < 0.95) os = (int)ceil(1.5 / (lam * N / pix));
    if (os > 4) os = 4;
    int ng = next_pow2((int)ceil(cg * lam * N / (pix / os)));
    while (ng > 1024 && os > 1) { os--; ng = next_pow2((int)ceil(cg * lam * N / (pix / os))); }
    while (ng > 1024 && o->bin <= 0 && bin < 8) {
        bin++;
        pix = o->pixel_um * bin;
        ng = next_pow2((int)ceil(cg * lam * N / (pix / os)));
    }
    if (ng > 1024) ng = 1024;
    r->bin = bin;
    r->pix_eff = pix;
    int crop = 384 / bin, need = (int)ceil(1.25 * dmax / bin);
    if (need > crop) crop = need;
    if (crop * os > ng) crop = ng / os;
    crop -= crop % 2;
    r->crop = crop;
    r->ng = ng;

    /* saturación, binning y preparación */
    for (int i = 0; i < 2; i++) {
        double mx = ts_image_max(src[i]);
        double full = src[i]->maxval > 0 ? src[i]->maxval : (mx <= 255 ? 255 : 65535);
        if (mx >= 0.995 * full) warn(r, STW_SATURATED, mx, 0, 0, names[i]);
        TsImage b;
        if (ts_image_bin(src[i], bin, &b)) { snprintf(r->err, sizeof r->err, "sin memoria"); goto fail; }
        prep[i] = prepare(&b, crop, &diam[i]);
        int small = (b.w < b.h ? b.w : b.h) * bin < 1.15 * diam[i] * bin;
        ts_image_free(&b);
        if (!prep[i]) { snprintf(r->err, sizeof r->err, "no se encontró la estrella en la imagen %s", names[i]); goto fail; }
        if (small) warn(r, STW_CROP_SMALL, 0, 0, 0, names[i]);
    }
    r->disk_extra = diam[0] * bin;
    r->disk_intra = diam[1] * bin;
    /* desenfoque: del disco (lo que hace la app) o, si se dio, el medido; se compara uno con el otro */
    double dzd[2] = { diam[0] * pix * N / 1e3, diam[1] * pix * N / 1e3 };
    double dzt[2] = { o->dz_extra_mm, o->dz_intra_mm };
    for (int i = 0; i < 2; i++)
        if (dzt[i] > 0) {
            double expected = dzt[i] / N / (o->pixel_um * 1e-3);
            double ratio = diam[i] * bin / expected;
            if (fabs(ratio - 1) > 0.15) warn(r, STW_DISK_MISMATCH, dzt[i], dzd[i], ratio, names[i]);
        }
    double dfd = fabs(dzd[0] - dzd[1]) / ((dzd[0] + dzd[1]) / 2);
    if (dfd > 0.20) warn(r, STW_UNEQUAL, 100 * dfd, dzd[0], dzd[1], NULL);
    r->dz_extra = dzd[0];
    r->dz_intra = dzd[1];
    double mmw = 8 * N * N * lam * 1e-3;                   /* mm por onda de W20 */
    r->w20e0 = dzd[0] / mmw;
    r->w20i0 = dzd[1] / mmw;
    for (int i = 0; i < 2; i++) {
        double w = i ? r->w20i0 : r->w20e0;
        if (w < 1 || w > 40) warn(r, STW_DEFOCUS_RANGE, w, 0, 0, names[i]);
    }

    /* el modelo */
    Problem pb;
    memset(&pb, 0, sizeof pb);
    Model *m = &pb.m;
    m->ng = ng;
    m->crop = crop;
    m->obs = o->obstruction;
    m->os = os;
    m->R0 = ng * (pix / os) / (lam * N) / 2.0;
    r->R0 = m->R0;
    pb.dex = prep[0];
    pb.din = prep[1];
    pb.sym = o->sym_defocus;
    m->rr = malloc(sizeof(float) * (size_t)ng * ng);
    m->th = malloc(sizeof(float) * (size_t)ng * ng);
    if (!m->rr || !m->th || plan_make(&m->plan, ng)) { snprintf(r->err, sizeof r->err, "sin memoria"); goto fail_model; }
    for (int y = 0; y < ng; y++)
        for (int x = 0; x < ng; x++) {
            double X = x - ng / 2, Y = y - ng / 2;
            m->rr[(size_t)y * ng + x] = (float)hypot(X, Y);
            /* θ medido como en la imagen intrafocal con y hacia arriba (la convención de los bancos interferométricos
             * y de Roddier Test): la malla del modelo, con la fase exp(+2πiW), está orientada como la extrafocal */
            m->th[(size_t)y * ng + x] = (float)atan2(Y, -X);
        }

    Fitter F;
    memset(&F, 0, sizeof F);
    pthread_mutex_init(&F.mu, NULL);
    F.pb = &pb;
    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    F.nthreads = o->threads > 0 ? o->threads : (int)(ncpu > 4 ? 4 : ncpu < 1 ? 1 : ncpu);
    F.works = calloc((size_t)F.nthreads, sizeof(Work));
    if (!F.works) { snprintf(r->err, sizeof r->err, "sin memoria"); goto fail_model; }
    for (int t = 0; t < F.nthreads; t++)
        if (work_init(&F.works[t], m)) { F.nthreads = t; break; }
    if (F.nthreads < 1) { snprintf(r->err, sizeof r->err, "sin memoria"); goto fail_fit; }

    /* cotas, escalas y qué se ajusta */
    double lo[ST_NP] = { r->w20e0 * 0.7, r->w20i0 * 0.7, -15, -15, -15, -15, 0, 0.8, 0.5 };
    double hi[ST_NP] = { r->w20e0 * 1.3, r->w20i0 * 1.3, 15, 15, 15, 15, 8, 1.2, 2.0 };
    double xs[ST_NP] = { 1, 1, 3, 3, 3, 3, 1, 0.05, 0.2 };
    for (int k = 0; k < ST_NZ; k++) { lo[P_Z + k] = -0.6; hi[P_Z + k] = 0.6; xs[P_Z + k] = 0.05; }
    memcpy(F.lo, lo, sizeof lo);
    memcpy(F.hi, hi, sizeof hi);
    memcpy(F.xs, xs, sizeof xs);
    for (int k = 0; k < ST_NP; k++) {
        int fixed = (k == P_SCALE && o->fix_scale) || (k == P_GAMMA && !o->fit_gamma) ||
                    (k == ZI(37) && !o->fit_z37) || (k == P_W20I && o->sym_defocus);
        if (!fixed) F.free_[F.nfree++] = k;
    }
    size_t mres = nres(&pb);
    F.J = malloc(sizeof(double) * mres * (size_t)F.nfree);
    if (!F.J) { snprintf(r->err, sizeof r->err, "sin memoria"); goto fail_fit; }

    /* varios inicios de Z11; queda el de menor residuo */
    int nst = o->nstarts > 0 ? o->nstarts : 1;
    double best = INFINITY, xb[ST_NP];
    for (int s = 0; s < nst; s++) {
        double x[ST_NP] = { r->w20e0, o->sym_defocus ? r->w20e0 : r->w20i0, 0, 0, 0, 0, 1.0, 1.0, 1.0 };
        for (int k = 0; k < ST_NZ; k++) x[P_Z + k] = 0;
        x[ZI(11)] = o->nstarts > 0 ? o->starts[s] : 0.05;
        Prog pr = { progress, ud, cancel, 0.02 + 0.85 * s / nst, 0.02 + 0.85 * (s + 1) / nst };
        double c = lm(&F, x, o->max_nfev > 0 ? o->max_nfev : 60, &r->nfev, &pr);
        if (cancel && *cancel) { snprintf(r->err, sizeof r->err, "cancelado"); goto fail_fit; }
        if (c < best) { best = c; memcpy(xb, x, sizeof xb); }
    }
    memcpy(r->p, xb, sizeof xb);
    if (o->sym_defocus) r->p[P_W20I] = r->p[P_W20E];
    if (progress) progress(0.9, ud);

    /* el residuo (sin la regularización) y el modelo ajustado */
    size_t c2 = (size_t)crop * crop;
    double *res = malloc(sizeof(double) * mres);
    r->mex = malloc(sizeof(float) * c2);
    r->min = malloc(sizeof(float) * c2);
    if (!res || !r->mex || !r->min) { free(res); snprintf(r->err, sizeof r->err, "sin memoria"); goto fail_fit; }
    residuals(&F.works[0], &pb, r->p, res);
    r->residual = sqrt(sumsq(res, 2 * c2) / (2 * c2));
    render(&F.works[0], &pb, r->p, 0);
    fit_amp_bg(F.works[0].img, pb.dex, c2, NULL, r->mex);
    render(&F.works[0], &pb, r->p, 1);
    fit_amp_bg(F.works[0].img, pb.din, c2, NULL, r->min);

    /* incertidumbres formales: cov = s² (JᵀJ)⁺ · 4π(σ² + 1) */
    jacobian(&F, r->p, res);
    {
        int n = F.nfree;
        double A[ST_NP * ST_NP];
        for (int i = 0; i < n; i++)
            for (int j = 0; j <= i; j++) {
                const double *ci = F.J + (size_t)i * mres, *cj = F.J + (size_t)j * mres;
                double s = 0;
                for (size_t k = 0; k < mres; k++) s += ci[k] * cj[k];
                A[i * n + j] = A[j * n + i] = s;
            }
        sym_pinv(A, n);
        double s2 = sumsq(res, mres) / (double)(mres > (size_t)n ? mres - n : 1);
        double infl = 4 * M_PI * (r->p[P_BLUR] * r->p[P_BLUR] + 1);
        for (int i = 0; i < n; i++) r->sig[F.free_[i]] = sqrt(fabs(A[i * n + i] * s2 * infl));
        /* la esférica de la distancia de la estrella artificial, fuera: todo lo que sigue es para una estrella en el
         * infinito (las imágenes del ajuste ya se dibujaron con lo medido) */
        if (r->sa_removed) r->p[ZI(11)] -= r->sa_distance;
        /* Monte Carlo del RMS y del Strehl (Maréchal) con la covarianza de los Zernike */
        int zi[ST_NZ], nz = 0;
        for (int i = 0; i < n; i++) if (F.free_[i] >= P_Z) zi[nz++] = i;
        double C[ST_NZ * ST_NZ], L[ST_NZ * ST_NZ];
        for (int i = 0; i < nz; i++)
            for (int j = 0; j < nz; j++) C[i * nz + j] = A[zi[i] * n + zi[j]] * s2 * infl;
        /* Cholesky con un poco de diagonal si hace falta */
        int okc = 0;
        for (double jit = 0; jit < 1 && !okc; jit = jit ? jit * 10 : 1e-12) {
            memcpy(L, C, sizeof(double) * nz * nz);
            okc = 1;
            for (int j = 0; j < nz && okc; j++) {
                double s = L[j * nz + j] + jit;
                for (int k = 0; k < j; k++) s -= L[j * nz + k] * L[j * nz + k];
                if (s <= 0) { okc = 0; break; }
                L[j * nz + j] = sqrt(s);
                for (int i = j + 1; i < nz; i++) {
                    double t = L[i * nz + j];
                    for (int k = 0; k < j; k++) t -= L[i * nz + k] * L[j * nz + k];
                    L[i * nz + j] = t / L[j * nz + j];
                }
            }
        }
        enum { NMC = 2000 };
        double *rms = malloc(sizeof(double) * NMC), *st = malloc(sizeof(double) * NMC);
        if (rms && st && okc) {
            unsigned long long seed = 12345;
            for (int t = 0; t < NMC; t++) {
                double zz[ST_NZ], a[ST_NZ];
                for (int i = 0; i < nz; i++) zz[i] = gauss_rand(&seed);
                double s = 0;
                for (int k = 0; k < ST_NZ; k++) a[k] = r->p[P_Z + k];
                for (int i = 0; i < nz; i++) {
                    double v = 0;
                    for (int k = 0; k <= i; k++) v += L[i * nz + k] * zz[k];
                    a[F.free_[zi[i]] - P_Z] += v;
                }
                for (int k = 0; k < ST_NZ; k++) s += a[k] * a[k];
                rms[t] = sqrt(s);
                st[t] = exp(-pow(2 * M_PI * rms[t], 2));
            }
            qsort(rms, NMC, sizeof(double), cmpd);
            qsort(st, NMC, sizeof(double), cmpd);
            r->rms_lo = pct(rms, NMC, 16); r->rms_hi = pct(rms, NMC, 84);
            r->st_lo = pct(st, NMC, 16); r->st_hi = pct(st, NMC, 84);
        }
        free(rms);
        free(st);
    }
    free(res);
    if (progress) progress(0.95, ud);

    /* Strehl, RMS y P-V: completo, sin coma, sin coma ni astigmatismo */
    stats(&F.works[0], m, r->p, NULL, 0, &r->all, &r->w_best);
    int dc[2] = { 7, 8 }, dca[4] = { 5, 6, 7, 8 };
    stats(&F.works[0], m, r->p, dc, 2, &r->nocoma, NULL);
    stats(&F.works[0], m, r->p, dca, 4, &r->nocoma_astig, NULL);

    /* avisos del resultado */
    {
        char edge[64] = "";
        for (int k = 0; k < 2; k++) {
            double a = lo[k], b = hi[k];
            if (r->p[k] < a + 0.02 * (b - a) || r->p[k] > b - 0.02 * (b - a)) {
                if (edge[0]) strcat(edge, ", ");
                strcat(edge, ST_PNAMES[k]);
            }
        }
        if (!o->fix_scale && (r->p[P_SCALE] < 0.81 || r->p[P_SCALE] > 1.19)) strcat(edge, edge[0] ? ", escala" : "escala");
        if (o->fit_gamma && (r->p[P_GAMMA] < 0.51 || r->p[P_GAMMA] > 1.99)) strcat(edge, edge[0] ? ", gamma" : "gamma");
        if (edge[0]) warn(r, STW_BOUNDS, 0, 0, 0, edge);
        if (r->residual > 0.03) warn(r, STW_RESIDUAL, r->residual, 0, 0, NULL);
        double coma = hypot(ts_st_z(r, 7), ts_st_z(r, 8));
        if (coma > 0.035) warn(r, STW_COMA, coma * o->lambda_nm, coma > 0 ? 1 / coma : 0, 0, NULL);
    }
    r->dex = prep[0];
    r->din = prep[1];
    prep[0] = prep[1] = NULL;
    r->ok = 1;
    if (progress) progress(1.0, ud);

fail_fit:
    for (int t = 0; t < F.nthreads; t++) work_free(&F.works[t]);
    free(F.works);
    free(F.J);
    pthread_mutex_destroy(&F.mu);
fail_model:
    free(m->rr);
    free(m->th);
    plan_free(&m->plan);
fail:
    free(prep[0]);
    free(prep[1]);
    if (!r->ok) ts_st_result_free(r);
    return r->ok ? 0 : -1;
}
