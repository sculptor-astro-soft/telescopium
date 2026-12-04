/* Telescopium — una simulación (ver sim.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "sim.h"
#include "../core/turb.h"

#include <math.h>
#include <pthread.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

void sim_init(Sim *s)
{
    memset(s, 0, sizeof *s);
    ts_scope_init(&s->scope);
    ts_aberr_zero(&s->ab);
    ts_cond_default(&s->cond);
    s->lambda_nm = 550;
    s->defocus = 5;
    s->dp = 128;      /* la pupila: 128 píxeles alcanzan para una araña de 1 mm en 300 mm, con el antialias */
    s->nf = 1024;     /* en foco, 1/8 de λ/D por píxel */
    s->ns = 512;      /* fuera de foco, 1/4 de λ/D por píxel: hasta ±64 λ/D, figuras de hasta 12 ondas */
}

static void free_rgb(Sim *s)
{
    for (int i = 0; i < SI_N; i++)
        for (int c = 0; c < 3; c++) { free(s->rgb[i][c]); s->rgb[i][c] = NULL; }
}

void sim_free(Sim *s)
{
    ts_pupil_free(&s->pup);
    free(s->focus); free(s->focus_perfect);
    free(s->intra); free(s->extra); free(s->intra_perfect); free(s->extra_perfect);
    free(s->screen);
    s->focus = s->focus_perfect = s->intra = s->extra = s->intra_perfect = s->extra_perfect = s->screen = NULL;
    free_rgb(s);
    s->ok = 0;
    s->perf_spec = -1;
    s->design_key[0] = 0;
}

static double radius_at(const double *ee, int n, double rmax, double frac)
{
    for (int i = 1; i < n; i++)
        if (ee[i] >= frac) {
            double t = (frac - ee[i - 1]) / (ee[i] - ee[i - 1] + 1e-30);
            return ((i - 1) + t) * rmax / (n - 1);
        }
    return rmax;
}

static int alloc(float **p, size_t n)
{
    if (!*p) *p = malloc(sizeof(float) * n);
    return *p ? 0 : -1;
}

/* src llevada de la escala de λ a la de λ0 (scale = λ/λ0: un píxel de src mide scale píxeles de dst), en dst */
static void resample(float *dst, const float *src, int n, double scale)
{
    double c = n / 2.0, inv = 1 / scale;
    for (int y = 0; y < n; y++) {
        float *o = dst + (size_t)y * n;
        double sy = c + (y - c) * inv;
        int y0 = (int)floor(sy);
        if (y0 < 0 || y0 >= n - 1) { memset(o, 0, sizeof(float) * n); continue; }
        float ty = (float)(sy - y0);
        for (int x = 0; x < n; x++) {
            double sx = c + (x - c) * inv;
            int x0 = (int)floor(sx);
            if (x0 < 0 || x0 >= n - 1) { o[x] = 0; continue; }
            float tx = (float)(sx - x0);
            const float *p = src + (size_t)y0 * n + x0;
            o[x] = (1 - tx) * (1 - ty) * p[0] + tx * (1 - ty) * p[1] + (1 - tx) * ty * p[n] + tx * ty * p[n + 1];
        }
    }
}

static void axpy(float *y, const float *x, size_t n2, double a)
{
    float f = (float)a;
    if (f == 0) return;
    for (size_t k = 0; k < n2; k++) y[k] += f * x[k];
}

/* Las tres imágenes (en foco, intra, extra) con o sin las aberraciones, sumadas sobre el espectro. which: bits 1 en
 * foco, 2 las figuras. perf: la óptica perfecta (sin aberraciones, sin diseño, sin atmósfera). Las longitudes de onda
 * se reparten entre los núcleos: cada hilo suma las suyas en sus propios arreglos y al final se juntan. */
typedef struct {
    Sim *s;
    int perf, which, t, T, err;
    float *out[3], *col[3][3];
} Job;

static void *render_part(void *arg)
{
    Job *J = arg;
    Sim *s = J->s;
    int dp = s->dp, poly = s->spec.n > 1, perf = J->perf, which = J->which;
    size_t nf2 = (size_t)s->nf * s->nf;
    int ns[3] = { s->nf, s->ns, s->ns };
    float *wv = malloc(sizeof(float) * (size_t)dp * dp), *buf = malloc(sizeof(float) * nf2),
          *rs = poly ? malloc(sizeof(float) * nf2) : NULL;
    if (!wv || !buf || (poly && !rs)) { free(wv); free(buf); free(rs); J->err = 1; return NULL; }
    TsPupil tp = s->pup;
    tp.wave = wv;
    int atm = !perf && s->r0_mm > 0;
    double h = dp / 2.0;
    for (int i = J->t; i < s->spec.n && !J->err; i += J->T) {
        double lam = s->spec.nm[i], k0 = s->lambda_nm / lam;    /* ondas de λ0 → ondas de λ */
        for (int j = 0; j < dp; j++)
            for (int q = 0; q < dp; q++) {
                size_t k = (size_t)j * dp + q;
                double w = 0;
                if (!perf) {
                    w = s->pup.wave[k] * k0;
                    if (s->design.ok) {
                        double x = (q + 0.5 - h) / h, y = (j + 0.5 - h) / h, r = sqrt(x * x + y * y);
                        if (r > 1) r = 1;
                        const double *z = s->design.z[i];
                        w += z[0] * ts_term(TS_AB_DEFOCUS, r, 0, 0, 0) + z[1] * ts_term(TS_AB_SPHERICAL, r, 0, 0, 0) +
                             z[2] * ts_term(TS_AB_SPHERICAL2, r, 0, 0, 0) + z[3] * ts_term(TS_AB_SPHERICAL3, r, 0, 0, 0);
                    }
                    if (atm && s->screen && s->cond.exposure == TS_EXP_SHORT) w += s->screen[k] / lam;
                }
                wv[k] = (float)w;
            }
        double scale = lam / s->lambda_nm, f = 1 / (scale * scale);
        for (int m = 0; m < 3 && !J->err; m++) {
            if (!(which & (m ? 2 : 1))) continue;
            int n = ns[m];
            size_t n2 = (size_t)n * n;
            double w020 = m == 0 ? 0 : (m == 1 ? -1 : 1) * s->defocus * k0;
            if (ts_psf(&tp, w020, 0, n, buf) ||
                (atm && s->cond.exposure != TS_EXP_SHORT &&
                 ts_atm_blur(buf, n, dp, s->scope.aperture, ts_r0_at(s->r0_mm, lam), s->cond.exposure == TS_EXP_STACK))) {
                J->err = 1;
                break;
            }
            const float *src = buf;
            if (fabs(scale - 1) > 1e-9) { resample(rs, buf, n, scale); src = rs; }
            axpy(J->out[m], src, n2, f * s->spec.lum[i]);
            if (poly) for (int c = 0; c < 3; c++) axpy(J->col[m][c], src, n2, f * s->spec.rgb[i][c]);
        }
    }
    free(wv);
    free(buf);
    free(rs);
    return NULL;
}

static int ncpu(void)
{
    long n = sysconf(_SC_NPROCESSORS_ONLN);
    return n < 1 ? 1 : n > 4 ? 4 : (int)n;
}

static int render(Sim *s, int perf, int which, float *out[3], float *col[3][3])
{
    int poly = s->spec.n > 1, T = poly ? ncpu() : 1;
    if (T > s->spec.n) T = s->spec.n;
    size_t sz[3] = { (size_t)s->nf * s->nf, (size_t)s->ns * s->ns, (size_t)s->ns * s->ns };
    Job J[4];
    memset(J, 0, sizeof J);
    int err = 0;
    for (int t = 0; t < T; t++) {
        J[t].s = s; J[t].perf = perf; J[t].which = which; J[t].t = t; J[t].T = T;
        for (int m = 0; m < 3; m++) {
            if (!(which & (m ? 2 : 1))) continue;
            /* el primero suma directamente en el resultado */
            J[t].out[m] = t ? calloc(sz[m], sizeof(float)) : out[m];
            if (!J[t].out[m]) err = 1;
            else if (!t) memset(out[m], 0, sizeof(float) * sz[m]);
            if (poly)
                for (int c = 0; c < 3; c++) {
                    J[t].col[m][c] = t ? calloc(sz[m], sizeof(float)) : col[m][c];
                    if (!J[t].col[m][c]) err = 1;
                    else if (!t) memset(col[m][c], 0, sizeof(float) * sz[m]);
                }
        }
    }
    pthread_t th[4];
    int started[4] = { 0 };
    if (!err) {
        for (int t = 1; t < T; t++) started[t] = !pthread_create(&th[t], NULL, render_part, &J[t]);
        for (int t = 1; t < T; t++) if (!started[t]) render_part(&J[t]);   /* sin hilo: acá mismo */
        render_part(&J[0]);
        for (int t = 1; t < T; t++) if (started[t]) pthread_join(th[t], NULL);
        for (int t = 0; t < T; t++) err |= J[t].err;
    }
    for (int t = 1; t < T; t++)
        for (int m = 0; m < 3; m++) {
            if (!(which & (m ? 2 : 1))) continue;
            if (!err && J[t].out[m]) axpy(out[m], J[t].out[m], sz[m], 1);
            free(J[t].out[m]);
            for (int c = 0; c < 3; c++) {
                if (!err && J[t].col[m][c]) axpy(col[m][c], J[t].col[m][c], sz[m], 1);
                free(J[t].col[m][c]);
            }
        }
    return err ? -1 : 0;
}

static void scale_img(float *img, size_t n2, double f)
{
    for (size_t k = 0; k < n2; k++) img[k] = img[k] > 0 ? (float)(img[k] * f) : 0;
}

int sim_poly(const Sim *s) { return s->spec.n > 1; }

int sim_run(Sim *s)
{
    if (s->defocus > SIM_DEFOCUS_MAX) s->defocus = SIM_DEFOCUS_MAX;
    if (s->defocus < 0) s->defocus = -s->defocus;
    if (s->lambda_nm <= 0) s->lambda_nm = 550;
    int same_scope = s->ok && !memcmp(&s->done_scope, &s->scope, sizeof s->scope);
    int same_pupil = same_scope && !memcmp(&s->done_ab, &s->ab, sizeof s->ab);
    int same_cond = !memcmp(&s->done_cond, &s->cond, sizeof s->cond) && s->done_lambda == s->lambda_nm;
    int same_focus = same_pupil && same_cond;
    if (same_focus && s->done_defocus == s->defocus) return 0;
    size_t nf2 = (size_t)s->nf * s->nf, ns2 = (size_t)s->ns * s->ns;
    if (alloc(&s->focus, nf2) || alloc(&s->focus_perfect, nf2) || alloc(&s->intra, ns2) || alloc(&s->extra, ns2) ||
        alloc(&s->intra_perfect, ns2) || alloc(&s->extra_perfect, ns2)) {
        sim_free(s);
        return -1;
    }
    ts_spectrum(s->cond.spectrum, s->lambda_nm, &s->spec);
    int poly = s->spec.n > 1;
    if (poly) {
        for (int i = 0; i < SI_N; i++)
            for (int c = 0; c < 3; c++)
                if (alloc(&s->rgb[i][c], i == SI_FOCUS || i == SI_FOCUS_P ? nf2 : ns2)) { sim_free(s); return -1; }
    } else free_rgb(s);
    s->ok = 0;
    if (!same_pupil) {
        ts_pupil_free(&s->pup);
        if (ts_pupil_make(&s->pup, &s->scope, &s->ab, s->dp)) { sim_free(s); return -1; }
    }
    /* el objetivo trazado (se guarda mientras no cambien el telescopio, los vidrios y la luz) */
    char key[160];
    snprintf(key, sizeof key, "%d %.3f %.3f %.4f %s %s %d %.1f", s->scope.type, s->scope.aperture, s->scope.focal,
             s->scope.obstruction, s->cond.glass1, s->cond.glass2, s->cond.spectrum, s->lambda_nm);
    if (!s->cond.design) {
        s->design.ok = 0;
        s->design_err[0] = 0;
        s->design_key[0] = 0;
    } else if (strcmp(key, s->design_key)) {
        snprintf(s->design_key, sizeof s->design_key, "%s", key);
        if (ts_design(&s->scope, s->cond.glass1, s->cond.glass2, s->cond.spectrum, &s->spec, &s->design, s->design_err,
                      sizeof s->design_err))
            s->design.ok = 0;
    }
    /* la atmósfera */
    s->r0_mm = s->cond.seeing > 0 && s->scope.aperture > 0 ? ts_r0_mm(s->cond.seeing) : 0;
    if (s->r0_mm > 0 && s->cond.exposure == TS_EXP_SHORT) {
        if (alloc(&s->screen, (size_t)s->dp * s->dp) ||
            ts_kolmo_screen(s->screen, s->dp, s->scope.aperture, s->r0_mm, s->cond.seed, s->pup.amp, 1)) {
            sim_free(s);
            return -1;
        }
    }
    /* la imagen perfecta con esta pupila y esta luz */
    float *P[3] = { s->focus_perfect, s->intra_perfect, s->extra_perfect };
    float *PC[3][3], *A[3] = { s->focus, s->intra, s->extra }, *AC[3][3];
    for (int m = 0; m < 3; m++)
        for (int c = 0; c < 3; c++) { PC[m][c] = s->rgb[SI_FOCUS_P + m][c]; AC[m][c] = s->rgb[SI_FOCUS + m][c]; }
    int perf_same_focus = same_scope && s->perf_spec == s->cond.spectrum && s->perf_lambda == s->lambda_nm;
    int pw = (perf_same_focus ? 0 : 1) | (perf_same_focus && s->perf_defocus == s->defocus ? 0 : 2);
    if (pw) {
        if (render(s, 1, pw, P, PC)) { sim_free(s); return -1; }
        if (pw & 1) {
            s->perf_peak[0] = ts_peak(s->focus_perfect, s->nf);
            for (int c = 0; c < 3; c++) s->perf_peak[c + 1] = poly ? ts_peak(PC[0][c], s->nf) : 1;
        }
        for (int m = 0; m < 3; m++) {
            if (!(pw & (m ? 2 : 1))) continue;
            size_t n2 = m ? ns2 : nf2;
            scale_img(P[m], n2, 1 / s->perf_peak[0]);
            if (poly) for (int c = 0; c < 3; c++) scale_img(PC[m][c], n2, 1 / s->perf_peak[c + 1]);
        }
        s->perf_scope = s->scope;
        s->perf_spec = s->cond.spectrum;
        s->perf_lambda = s->lambda_nm;
        s->perf_defocus = s->defocus;
    }
    /* las imágenes de este telescopio */
    int aw = (same_focus ? 0 : 1) | 2;
    if (render(s, 0, aw, A, AC)) { sim_free(s); return -1; }
    for (int m = 0; m < 3; m++) {
        if (!(aw & (m ? 2 : 1))) continue;
        size_t n2 = m ? ns2 : nf2;
        scale_img(A[m], n2, 1 / s->perf_peak[0]);
        if (poly) for (int c = 0; c < 3; c++) scale_img(AC[m][c], n2, 1 / s->perf_peak[c + 1]);
    }
    if (aw & 1) {
        s->strehl = ts_peak(s->focus, s->nf);
        s->marechal = ts_marechal(s->pup.rms);
        ts_mtf(s->focus, s->nf, s->dp, SIM_NMTF, s->mtf_x, s->mtf_y, s->mtf_avg);
        ts_mtf(s->focus_perfect, s->nf, s->dp, SIM_NMTF, NULL, NULL, s->mtf_perfect);
        ts_encircled(s->focus, s->nf, s->dp, SIM_EE_RMAX, SIM_NEE, s->ee);
        ts_encircled(s->focus_perfect, s->nf, s->dp, SIM_EE_RMAX, SIM_NEE, s->ee_perfect);
        s->ee50 = radius_at(s->ee, SIM_NEE, SIM_EE_RMAX, 0.5);
        s->ee80 = radius_at(s->ee, SIM_NEE, SIM_EE_RMAX, 0.8);
    }
    s->done_scope = s->scope;
    s->done_ab = s->ab;
    s->done_cond = s->cond;
    s->done_lambda = s->lambda_nm;
    s->done_defocus = s->defocus;
    s->ok = 1;
    return 0;
}

double sim_fratio(const Sim *s) { return s->scope.aperture > 0 ? s->scope.focal / s->scope.aperture : 0; }
double sim_lambda_d(const Sim *s) { return ts_lambda_d_arcsec(s->lambda_nm, s->scope.aperture); }
double sim_focus_shift(const Sim *s) { return ts_focus_shift_mm(s->defocus, sim_fratio(s), s->lambda_nm); }
double sim_px_focus(const Sim *s) { return (double)s->dp / s->nf; }
double sim_px_startest(const Sim *s) { return (double)s->dp / s->ns; }

int sim_companion(const Sim *s, double *dx, double *dy, double *b)
{
    if (s->cond.object != TS_OBJ_DOUBLE || s->cond.sep <= 0) return 0;
    double ld = sim_lambda_d(s), sep = ld > 0 ? s->cond.sep / ld : 0, pa = s->cond.pa * M_PI / 180;
    /* norte arriba, este a la izquierda: el ángulo de posición va del norte hacia el este */
    *dx = -sep * sin(pa);
    *dy = -sep * cos(pa);
    *b = pow(10, -0.4 * s->cond.dmag);
    return 1;
}

static double samp(const float *img, int n, double x, double y)
{
    int x0 = (int)floor(x), y0 = (int)floor(y);
    if (x0 < 0 || y0 < 0 || x0 >= n - 1 || y0 >= n - 1) return 0;
    double tx = x - x0, ty = y - y0;
    const float *p = img + (size_t)y0 * n + x0;
    return (1 - tx) * (1 - ty) * p[0] + tx * (1 - ty) * p[1] + (1 - tx) * ty * p[n] + tx * ty * p[n + 1];
}

double sim_double_dip(const Sim *s)
{
    double dx, dy, b;
    if (!s->ok || !sim_companion(s, &dx, &dy, &b)) return -1;
    /* el par centrado en el medio, como en el dibujo; el perfil por la línea que las une */
    double px = sim_px_focus(s), c = s->nf / 2.0, v[201];
    for (int i = 0; i <= 200; i++) {
        double t = -0.5 + 1.5 * i / 200.0 - 0.25;   /* de −0.75 a 0.75 de la separación desde el medio */
        double u = t * dx, w = t * dy;
        v[i] = samp(s->focus, s->nf, c + (u + dx / 2) / px, c + (w + dy / 2) / px) +
               b * samp(s->focus, s->nf, c + (u - dx / 2) / px, c + (w - dy / 2) / px);
    }
    /* los dos máximos a cada lado del medio (i = 100) y el mínimo entre ellos */
    int a = 0, z = 200;
    for (int i = 0; i <= 100; i++) if (v[i] > v[a]) a = i;
    for (int i = 100; i <= 200; i++) if (v[i] > v[z]) z = i;
    double lo = v[a];
    for (int i = a; i <= z; i++) if (v[i] < lo) lo = v[i];
    double hi = fmin(v[a], v[z]);
    if (hi <= 0 || a == z) return 0;
    double d = 1 - lo / hi;
    return d > 0 ? d : 0;
}
