/* Telescopium — la medición del seeing (ver seeing.h). Pasado a C desde seeing_tau0.py 2.5 de seeing-android.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "seeing.h"
#include "ser.h"
#include "fft.h"
#include "gettext.h"

#include <ctype.h>
#include <math.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define RAD2AS (180.0 / M_PI * 3600.0)
#define SIDEREAL_AS_S 15.0410686

/* ---------- utilidades ---------- */

static int cmpd(const void *a, const void *b)
{
    double x = *(const double *)a, y = *(const double *)b;
    return x < y ? -1 : x > y;
}

/* La mediana (como numpy) de n valores; v se desordena. */
static double median_d(double *v, int n)
{
    if (n < 1) return NAN;
    qsort(v, (size_t)n, sizeof(double), cmpd);
    return n % 2 ? v[n / 2] : 0.5 * (v[n / 2 - 1] + v[n / 2]);
}

static double median_copy(const double *v, int n)
{
    double *t = malloc(sizeof(double) * (size_t)(n > 0 ? n : 1));
    if (!t) return NAN;
    memcpy(t, v, sizeof(double) * (size_t)n);
    double m = median_d(t, n);
    free(t);
    return m;
}

static double percentile_d(double *v, int n, double p)
{
    if (n < 1) return NAN;
    qsort(v, (size_t)n, sizeof(double), cmpd);
    double pos = p / 100 * (n - 1);
    int i = (int)pos;
    return i + 1 < n ? v[i] + (pos - i) * (v[i + 1] - v[i]) : v[n - 1];
}

/* np.interp: y(x) para x creciente; afuera, los extremos (o right si no es NAN). */
static double interp(double x, const double *xp, const double *yp, int n, double right)
{
    if (n < 1) return 0;
    if (x <= xp[0]) return yp[0];
    if (x >= xp[n - 1]) return isnan(right) ? yp[n - 1] : (x > xp[n - 1] ? right : yp[n - 1]);
    int lo = 0, hi = n - 1;
    while (hi - lo > 1) {
        int m = (lo + hi) / 2;
        if (xp[m] <= x) lo = m; else hi = m;
    }
    double t = (x - xp[lo]) / (xp[hi] - xp[lo]);
    return yp[lo] + t * (yp[hi] - yp[lo]);
}

/* Pendiente de la recta de mínimos cuadrados. */
static double slope(const double *x, const double *y, int n)
{
    double sx = 0, sy = 0, sxx = 0, sxy = 0;
    for (int i = 0; i < n; i++) { sx += x[i]; sy += y[i]; sxx += x[i] * x[i]; sxy += x[i] * y[i]; }
    double d = n * sxx - sx * sx;
    return d != 0 ? (n * sxy - sx * sy) / d : 0;
}

static void warnf(TsSeeResult *r, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
static void warnf(TsSeeResult *r, const char *fmt, ...)
{
    if (r->nwarn >= SE_MAXWARN) return;
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(r->warn[r->nwarn++], sizeof r->warn[0], fmt, ap);
    va_end(ap);
}

/* Desenfoque gaussiano separable (scipy.ndimage.gaussian_filter: borde reflejado, truncado a 4σ). */
static void gauss2d(const float *in, float *out, float *tmp, int w, int h, double sigma)
{
    int rad = (int)(4 * sigma + 0.5);
    double k[64];
    if (rad > 31) rad = 31;
    double s = 0;
    for (int i = -rad; i <= rad; i++) { k[i + rad] = exp(-0.5 * i * i / (sigma * sigma)); s += k[i + rad]; }
    for (int i = 0; i <= 2 * rad; i++) k[i] /= s;
#define RX(i, n) ((i) < 0 ? -(i) - 1 : (i) >= (n) ? 2 * (n) - (i) - 1 : (i))
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double a = 0;
            for (int i = -rad; i <= rad; i++) {
                int xi = x + i;
                while (xi < 0 || xi >= w) xi = RX(xi, w);
                a += k[i + rad] * in[(size_t)y * w + xi];
            }
            tmp[(size_t)y * w + x] = (float)a;
        }
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double a = 0;
            for (int i = -rad; i <= rad; i++) {
                int yi = y + i;
                while (yi < 0 || yi >= h) yi = RX(yi, h);
                a += k[i + rad] * tmp[(size_t)yi * w + x];
            }
            out[(size_t)y * w + x] = (float)a;
        }
#undef RX
}

/* ---------- el modelo del movimiento: G-tilt, von Kármán, flujo congelado ---------- */

/* Covarianza (por eje) del ángulo de llegada del centroide para r0 = 1 m, en rad², según la separación s (m):
 *   C(s) = π λ² ∫ f³ |2J1(πDf)/(πDf)|² Φ(f) J0(2πfs) df,   Φ(f) = 0,023 (f² + L0⁻²)^(−11/6),
 * en una grilla de s; también las componentes paralela (J0 − J2) y perpendicular (J0 + J2) al viento. */
#define NF 60000
#define NS 501

typedef struct {
    double D, lam, L0;
    double s[NS], c[3][NS];
    double K;
} Tilt;

typedef struct {
    Tilt *m;
    const double *f, *g;
    double dlog;
    int next;
    pthread_mutex_t mu;
} TiltJob;

static double trapz(const double *y, const double *x, int n)
{
    double s = 0;
    for (int i = 1; i < n; i++) s += 0.5 * (y[i] + y[i - 1]) * (x[i] - x[i - 1]);
    return s;
}

static void *tilt_worker(void *arg)
{
    TiltJob *j = arg;
    for (;;) {
        pthread_mutex_lock(&j->mu);
        int k = j->next++;
        pthread_mutex_unlock(&j->mu);
        if (k >= NS) break;
        double s = j->m->s[k];
        if (s == 0) {
            double v = trapz(j->g, j->f, NF);
            j->m->c[0][k] = j->m->c[1][k] = j->m->c[2][k] = v;
            continue;
        }
        /* J0 tiene que estar bien muestreado: por encima de fmax se promedia a cero (como en Python) */
        double fmax = 1.0 / (12.0 * s * j->dlog);
        double a0 = 0, a2 = 0, p0 = 0, p2 = 0;
        for (int i = 0; i < NF; i++) {
            double fr = j->f[i] / fmax;
            if (fr > 40) {       /* el resto pesa menos de 1e-12 */
                if (i) { a0 += 0.5 * p0 * (j->f[i] - j->f[i - 1]); a2 += 0.5 * p2 * (j->f[i] - j->f[i - 1]); }
                break;
            }
            double f8 = fr * fr; f8 *= f8; f8 *= f8;
            double z = 2 * M_PI * j->f[i] * s, J0 = j0(z), J2;
            if (z < 1e-3) J2 = z * z / 8;
            else J2 = 2 * j1(z) / z - J0;
            double w = j->g[i] / (1.0 + f8);
            double v0 = w * J0, v2 = w * J2;
            if (i) {
                double df = j->f[i] - j->f[i - 1];
                a0 += 0.5 * (v0 + p0) * df;
                a2 += 0.5 * (v2 + p2) * df;
            }
            p0 = v0;
            p2 = v2;
        }
        j->m->c[0][k] = a0;
        j->m->c[1][k] = a0 - a2;
        j->m->c[2][k] = a0 + a2;
    }
    return NULL;
}

static void tilt_spectrum(double D, double lam, double L0, double *f, double *g)
{
    double l0 = -12, l1 = log10(2000.0 / D);
    for (int i = 0; i < NF; i++) {
        f[i] = pow(10, l0 + (l1 - l0) * i / (NF - 1));
        double u = M_PI * D * f[i], A = 2 * j1(u) / u;
        double phi = L0 > 0 ? 0.023 * pow(f[i] * f[i] + 1 / (L0 * L0), -11.0 / 6.0) : 0.023 * pow(f[i], -11.0 / 3.0);
        g[i] = M_PI * lam * lam * f[i] * f[i] * f[i] * A * A * phi;
    }
}

double ts_tilt_K(double D, double lam)
{
    double *f = malloc(sizeof(double) * NF), *g = malloc(sizeof(double) * NF);
    if (!f || !g) { free(f); free(g); return 0.1706; }
    tilt_spectrum(D, lam, 0, f, g);
    double K = trapz(g, f, NF) * pow(D, 1.0 / 3.0) / (lam * lam);
    free(f);
    free(g);
    return K;
}

double ts_tilt_var_unit(double D, double lam, double L0)
{
    double *f = malloc(sizeof(double) * NF), *g = malloc(sizeof(double) * NF);
    if (!f || !g) { free(f); free(g); return 0; }
    tilt_spectrum(D, lam, L0, f, g);
    double v = trapz(g, f, NF);
    free(f);
    free(g);
    return v;
}

static int tilt_init(Tilt *m, double D, double lam, double L0, int threads)
{
    m->D = D; m->lam = lam; m->L0 = L0;
    double *f = malloc(sizeof(double) * NF), *g = malloc(sizeof(double) * NF);
    if (!f || !g) { free(f); free(g); return -1; }
    tilt_spectrum(D, lam, L0, f, g);
    m->s[0] = 0;
    for (int k = 1; k < NS; k++) m->s[k] = pow(10, -4 + 7.5 * (k - 1) / (NS - 2));
    TiltJob j = { m, f, g, log(f[1] / f[0]), 0, PTHREAD_MUTEX_INITIALIZER };
    pthread_t th[8];
    int nt = threads < 1 ? 1 : threads > 8 ? 8 : threads, started = 0;
    for (int t = 1; t < nt; t++) if (!pthread_create(&th[t], NULL, tilt_worker, &j)) started = t;
    tilt_worker(&j);
    for (int t = 1; t <= started; t++) pthread_join(th[t], NULL);
    m->K = m->c[0][0] * pow(D, 1.0 / 3.0) / (lam * lam);
    free(f);
    free(g);
    return 0;
}

/* comp: 0 promedio de los dos ejes, 1 paralelo al viento, 2 perpendicular */
static double tilt_cov(const Tilt *m, double s, int comp)
{
    return interp(fabs(s), m->s, m->c[comp], NS, 0.0);
}

/* La covarianza de la señal promediada durante la exposición T (s), a un desfase tau con viento V. */
static double tilt_covT(const Tilt *m, double tau, double V, double T, int comp)
{
    tau = fabs(tau);
    if (!(T > 0)) return tilt_cov(m, V * tau, comp);
    double u[41], w[41], v[41];
    for (int k = 0; k < 41; k++) { u[k] = -T + 2 * T * k / 40.0; w[k] = 1 - fabs(u[k]) / T; }
    double sw = trapz(w, u, 41);
    for (int k = 0; k < 41; k++) v[k] = w[k] / sw * tilt_cov(m, V * fabs(tau + u[k]), comp);
    return trapz(v, u, 41);
}

/* ---------- la deriva ---------- */

/* Residuo de una serie después de quitarle un polinomio de grado deg (en t normalizado a [−1, 1] sobre los cuadros
 * n0…n1) y, con hp > 2, una media móvil de hp cuadros (en la grilla completa, borde reflejado). */
static void detrend_seg(const int *n, const double *y, int cnt, int deg, int hp, double *out)
{
    if (cnt < 1) return;
    int n0 = n[0], n1 = n[0];
    for (int i = 0; i < cnt; i++) { if (n[i] < n0) n0 = n[i]; if (n[i] > n1) n1 = n[i]; }
    int M = n1 - n0 + 1;
    if (deg > 5) deg = 5;
    if (deg > cnt - 1) deg = cnt - 1;
    double *q = malloc(sizeof(double) * (size_t)cnt * (deg + 1));
    if (!q) { memcpy(out, y, sizeof(double) * (size_t)cnt); return; }
    /* base ortonormal de los polinomios (Gram-Schmidt modificado: la misma proyección que el QR de numpy) */
    for (int k = 0; k <= deg; k++) {
        double *qk = q + (size_t)k * cnt;
        for (int i = 0; i < cnt; i++) {
            double t = 2.0 * (n[i] - n0) / (M - 1 > 1 ? M - 1 : 1) - 1.0;
            qk[i] = pow(t, k);
        }
        for (int j = 0; j < k; j++) {
            double *qj = q + (size_t)j * cnt, d = 0;
            for (int i = 0; i < cnt; i++) d += qj[i] * qk[i];
            for (int i = 0; i < cnt; i++) qk[i] -= d * qj[i];
        }
        double nn = 0;
        for (int i = 0; i < cnt; i++) nn += qk[i] * qk[i];
        nn = sqrt(nn);
        for (int i = 0; i < cnt; i++) qk[i] = nn > 0 ? qk[i] / nn : 0;
    }
    memcpy(out, y, sizeof(double) * (size_t)cnt);
    for (int k = 0; k <= deg; k++) {
        double *qk = q + (size_t)k * cnt, d = 0;
        for (int i = 0; i < cnt; i++) d += qk[i] * y[i];
        for (int i = 0; i < cnt; i++) out[i] -= d * qk[i];
    }
    free(q);
    if (hp > 2) {
        double *full = malloc(sizeof(double) * (size_t)M), *sm = malloc(sizeof(double) * (size_t)M);
        double *xp = malloc(sizeof(double) * (size_t)cnt);
        if (full && sm && xp) {
            for (int i = 0; i < cnt; i++) xp[i] = n[i] - n0;
            for (int g = 0; g < M; g++) full[g] = interp(g, xp, out, cnt, NAN);
            /* uniform_filter1d(size = hp, mode = reflect): ventana [g − hp/2, g − hp/2 + hp) */
            double acc = 0;
            int a = -hp / 2;
#define RF(i) ((i) < 0 ? full[(-(i) - 1) % M] : (i) >= M ? full[(2 * M - (i) - 1) >= 0 ? (2 * M - (i) - 1) : 0] : full[i])
            for (int i = a; i < a + hp; i++) acc += RF(i);
            for (int g = 0; g < M; g++) {
                sm[g] = acc / hp;
                acc += RF(g + a + hp) - RF(g + a);
            }
#undef RF
            for (int i = 0; i < cnt; i++) out[i] -= sm[n[i] - n0];
        }
        free(full); free(sm); free(xp);
    }
}

/* Como remove_slow de Python: por tramos si seg tiene más de uno. */
static void remove_slow(const int *n, const double *y, int cnt, int deg, int hp, const int *seg, double *out)
{
    int nseg = 0;
    if (seg) for (int i = 0; i < cnt; i++) if (seg[i] + 1 > nseg) nseg = seg[i] + 1;
    if (nseg <= 1) { detrend_seg(n, y, cnt, deg, hp, out); return; }
    int *ns = malloc(sizeof(int) * (size_t)cnt);
    double *ys = malloc(sizeof(double) * (size_t)cnt), *os = malloc(sizeof(double) * (size_t)cnt);
    if (!ns || !ys || !os) { free(ns); free(ys); free(os); detrend_seg(n, y, cnt, deg, hp, out); return; }
    for (int s = 0; s < nseg; s++) {
        int c = 0;
        for (int i = 0; i < cnt; i++) if (seg[i] == s) { ns[c] = n[i]; ys[c] = y[i]; c++; }
        if (!c) continue;
        detrend_seg(ns, ys, c, deg, hp, os);
        c = 0;
        for (int i = 0; i < cnt; i++) if (seg[i] == s) out[i] = os[c++];
    }
    free(ns); free(ys); free(os);
}

/* Varianza esperada (r0 = 1 m, rad², por eje) que queda después del mismo tratamiento que los datos.
 * Sin pasa-altos, exacta: n·c(0) − Σ_q qᵀ C q con las bases polinómicas de cada tramo. Con pasa-altos, Monte Carlo
 * con series gaussianas por inmersión circulante (como pipeline_var_unit de Python). */
static double gauss_rand(unsigned long long *s)
{
    double u1, u2;
    *s = *s * 6364136223846793005ULL + 1442695040888963407ULL;
    u1 = ((*s >> 11) + 0.5) / 9007199254740992.0;
    *s = *s * 6364136223846793005ULL + 1442695040888963407ULL;
    u2 = ((*s >> 11) + 0.5) / 9007199254740992.0;
    return sqrt(-2 * log(u1)) * cos(2 * M_PI * u2);
}

static double pipeline_var_unit(const Tilt *m, double V, double T, const int *n, int cnt, double dt, int deg, int hp,
                                const int *seg, int comp)
{
    int n0 = n[0], n1 = n[0];
    for (int i = 0; i < cnt; i++) { if (n[i] < n0) n0 = n[i]; if (n[i] > n1) n1 = n[i]; }
    int M = n1 - n0 + 1;
    double *c = malloc(sizeof(double) * (size_t)M);
    if (!c) return NAN;
    for (int k = 0; k < M; k++) c[k] = tilt_covT(m, k * dt, V, T, comp);
    double res = NAN;
    if (hp <= 2) {
        /* exacta */
        int nseg = 1;
        if (seg) for (int i = 0; i < cnt; i++) if (seg[i] + 1 > nseg) nseg = seg[i] + 1;
        double tot = cnt * c[0];
        int *idx = malloc(sizeof(int) * (size_t)cnt);
        double *one = malloc(sizeof(double) * (size_t)cnt), *q = malloc(sizeof(double) * (size_t)cnt);
        int *ns = malloc(sizeof(int) * (size_t)cnt);
        if (idx && one && q && ns) {
            for (int s = 0; s < nseg; s++) {
                int k = 0;
                for (int i = 0; i < cnt; i++) if (!seg || seg[i] == s) { idx[k] = i; ns[k] = n[i]; k++; }
                if (!k) continue;
                /* la base: los residuos de quitarle el polinomio a cada vector canónico serían caros; se arma la
                 * base ortonormal directamente, como en detrend_seg */
                int d = deg > k - 1 ? k - 1 : deg;
                double *Q = malloc(sizeof(double) * (size_t)k * (d + 1));
                if (!Q) continue;
                int a = ns[0], b = ns[0];
                for (int i = 0; i < k; i++) { if (ns[i] < a) a = ns[i]; if (ns[i] > b) b = ns[i]; }
                int Ms = b - a + 1;
                for (int p = 0; p <= d; p++) {
                    double *qp = Q + (size_t)p * k;
                    for (int i = 0; i < k; i++) qp[i] = pow(2.0 * (ns[i] - a) / (Ms - 1 > 1 ? Ms - 1 : 1) - 1.0, p);
                    for (int r = 0; r < p; r++) {
                        double *qr = Q + (size_t)r * k, dd = 0;
                        for (int i = 0; i < k; i++) dd += qr[i] * qp[i];
                        for (int i = 0; i < k; i++) qp[i] -= dd * qr[i];
                    }
                    double nn = 0;
                    for (int i = 0; i < k; i++) nn += qp[i] * qp[i];
                    nn = sqrt(nn);
                    for (int i = 0; i < k; i++) qp[i] = nn > 0 ? qp[i] / nn : 0;
                    /* qᵀ C q */
                    double acc = 0;
                    for (int i = 0; i < k; i++) {
                        double row = 0;
                        for (int jj = 0; jj < k; jj++) row += c[abs(ns[i] - ns[jj])] * qp[jj];
                        acc += qp[i] * row;
                    }
                    tot -= acc;
                }
                free(Q);
            }
            res = tot / cnt;
        }
        free(idx); free(one); free(q); free(ns);
        free(c);
        return res;
    }
    /* Monte Carlo */
    int L = 64;
    while (L < 2 * M) L <<= 1;
    double *cc = malloc(sizeof(double) * (size_t)(L / 2 + 1)), *sq = malloc(sizeof(double) * (size_t)L);
    double *buf = malloc(sizeof(double) * 2 * (size_t)L);
    double *x = malloc(sizeof(double) * (size_t)cnt), *r = malloc(sizeof(double) * (size_t)cnt);
    if (cc && sq && buf && x && r) {
        for (int k = 0; k <= L / 2; k++) cc[k] = tilt_covT(m, k * dt, V, T, comp);
        for (int k = 0; k < L; k++) { buf[2 * k] = cc[k <= L / 2 ? k : L - k]; buf[2 * k + 1] = 0; }
        ts_fft1d(buf, L, 0);
        for (int k = 0; k < L; k++) sq[k] = buf[2 * k] > 0 ? sqrt(buf[2 * k]) : 0;
        unsigned long long seed = 12345;
        const int NREAL = 300;
        double tot = 0;
        for (int rr = 0; rr < NREAL; rr++) {
            for (int k = 0; k < L; k++) { buf[2 * k] = gauss_rand(&seed); buf[2 * k + 1] = 0; }
            ts_fft1d(buf, L, 0);
            for (int k = 0; k < L; k++) { buf[2 * k] *= sq[k]; buf[2 * k + 1] *= sq[k]; }
            ts_fft1d(buf, L, 1);
            for (int i = 0; i < cnt; i++) x[i] = buf[2 * (n[i] - n0)];
            remove_slow(n, x, cnt, deg, hp, seg, r);
            double s2 = 0;
            for (int i = 0; i < cnt; i++) s2 += r[i] * r[i];
            tot += s2 / cnt;
        }
        res = tot / NREAL;
    }
    free(cc); free(sq); free(buf); free(x); free(r); free(c);
    return res;
}

/* ---------- la estrella en cada cuadro ---------- */

typedef struct { double x, y, flux, peak, bg, noise, ex, ey; int sat; } Meas;

static void find_star(const TsImage *im, float *a, float *b, double *x, double *y)
{
    gauss2d(im->px, a, b, im->w, im->h, 2.0);
    size_t best = 0;
    for (size_t k = 1; k < (size_t)im->w * im->h; k++) if (a[k] > a[best]) best = k;
    *x = (double)(best % im->w);
    *y = (double)(best / im->w);
}

static int measure(const TsImage *im, double xp, double yp, double r_ap, double search, double sat, Meas *mo,
                   float *wk, double *b)
{
    int W = im->w, H = im->h;
    int hb = (int)ceil(r_ap + search + 5);
    int xi = (int)lround(xp), yi = (int)lround(yp);
    int x0 = xi - hb > 0 ? xi - hb : 0, x1 = xi + hb + 1 < W ? xi + hb + 1 : W;
    int y0 = yi - hb > 0 ? yi - hb : 0, y1 = yi + hb + 1 < H ? yi + hb + 1 : H;
    int w = x1 - x0, h = y1 - y0;
    if (w < 12 || h < 12) return -1;
    float *cut = wk, *d = wk + (size_t)w * h, *sm = d + (size_t)w * h, *tmp = sm + (size_t)w * h;
    for (int y = 0; y < h; y++) memcpy(cut + (size_t)y * w, im->px + (size_t)(y + y0) * W + x0, sizeof(float) * (size_t)w);
    /* el fondo: los bordes de 3 píxeles */
    int nb = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++)
            if (y < 3 || y >= h - 3 || x < 3 || x >= w - 3) b[nb++] = cut[(size_t)y * w + x];
    double bg = median_d(b, nb);
    for (int k = 0; k < nb; k++) b[k] = fabs(b[k] - bg);
    double noise = 1.4826 * median_d(b, nb);
    if (noise < 0.5) noise = 0.5;
    for (size_t k = 0; k < (size_t)w * h; k++) d[k] = (float)(cut[k] - bg);
    gauss2d(d, sm, tmp, w, h, 1.5);
    int bk = -1;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double dx = x + x0 - xp, dy = y + y0 - yp;
            if (dx * dx + dy * dy > search * search) continue;
            if (bk < 0 || sm[(size_t)y * w + x] > sm[bk]) bk = y * w + x;
        }
    if (bk < 0 || sm[bk] < 5 * noise) return -1;
    double cx = bk % w + x0, cy = bk / w + y0, thr = 3 * noise, F = 0;
    double ocx = cx, ocy = cy;
    for (int it = 0; it < 6; it++) {
        double s = 0, sx = 0, sy = 0;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                double X = x + x0, Y = y + y0, v = d[(size_t)y * w + x];
                if ((X - cx) * (X - cx) + (Y - cy) * (Y - cy) <= r_ap * r_ap && v > thr) { s += v; sx += v * X; sy += v * Y; }
            }
        if (s <= 0) return -1;
        F = s;
        ocx = cx; ocy = cy;
        double ncx = sx / s, ncy = sy / s;
        int done = fabs(ncx - cx) < 1e-3 && fabs(ncy - cy) < 1e-3;
        cx = ncx; cy = ncy;
        if (done) break;
    }
    /* el flujo, el pico y la saturación en la apertura final; el ruido del centroide con la última máscara */
    double flux = 0, peak = -1e300, cmax = -1e300, ex = 0, ey = 0;
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            double X = x + x0, Y = y + y0, v = d[(size_t)y * w + x];
            if ((X - cx) * (X - cx) + (Y - cy) * (Y - cy) <= r_ap * r_ap) {
                flux += v;
                if (v > peak) peak = v;
                if (cut[(size_t)y * w + x] > cmax) cmax = cut[(size_t)y * w + x];
            }
            if ((X - ocx) * (X - ocx) + (Y - ocy) * (Y - ocy) <= r_ap * r_ap && v > thr) {
                ex += (X - cx) * (X - cx);
                ey += (Y - cy) * (Y - cy);
            }
        }
    mo->x = cx; mo->y = cy; mo->flux = flux; mo->peak = peak; mo->bg = bg; mo->noise = noise;
    mo->sat = cmax >= sat;
    mo->ex = noise * noise * ex / (F * F);
    mo->ey = noise * noise * ey / (F * F);
    return 0;
}

/* ---------- filtros 1D ---------- */

/* median_filter(size, mode = nearest) */
static void median_filter1(const double *u, int M, int size, double *out)
{
    double *win = malloc(sizeof(double) * (size_t)size);
    if (!win) { memcpy(out, u, sizeof(double) * (size_t)M); return; }
    int a = -(size / 2);
    for (int i = 0; i < M; i++) {
        for (int k = 0; k < size; k++) {
            int j = i + a + k;
            j = j < 0 ? 0 : j >= M ? M - 1 : j;
            win[k] = u[j];
        }
        qsort(win, (size_t)size, sizeof(double), cmpd);
        out[i] = win[size / 2];
    }
    free(win);
}

/* uniform_filter1d(size, mode = nearest) */
static void uniform_nearest(const double *u, int M, int size, double *out)
{
    int a = -(size / 2);
    double acc = 0;
#define NR(i) (u[(i) < 0 ? 0 : (i) >= M ? M - 1 : (i)])
    for (int k = a; k < a + size; k++) acc += NR(k);
    for (int i = 0; i < M; i++) {
        out[i] = acc / size;
        acc += NR(i + a + size) - NR(i + a);
    }
#undef NR
}

/* ---------- espectro (Welch: ventana de Hann, 50 % de solapamiento, densidad de un lado) ---------- */

static int welch(const double *x, int n, double fs, int nper, double **f_out, double **P_out)
{
    while (nper > n && nper > 8) nper >>= 1;
    int nf = nper / 2 + 1, step = nper / 2, nseg = 0;
    double *P = calloc((size_t)nf, sizeof(double)), *f = malloc(sizeof(double) * (size_t)nf);
    double *buf = malloc(sizeof(double) * 2 * (size_t)nper), *w = malloc(sizeof(double) * (size_t)nper);
    if (!P || !f || !buf || !w) { free(P); free(f); free(buf); free(w); return 0; }
    double sw = 0;
    for (int k = 0; k < nper; k++) { w[k] = 0.5 - 0.5 * cos(2 * M_PI * k / nper); sw += w[k] * w[k]; }
    for (int s0 = 0; s0 + nper <= n; s0 += step) {
        double mean = 0;
        for (int k = 0; k < nper; k++) mean += x[s0 + k];
        mean /= nper;
        for (int k = 0; k < nper; k++) { buf[2 * k] = (x[s0 + k] - mean) * w[k]; buf[2 * k + 1] = 0; }
        ts_fft1d(buf, nper, 0);
        for (int k = 0; k < nf; k++) {
            double p = (buf[2 * k] * buf[2 * k] + buf[2 * k + 1] * buf[2 * k + 1]) / (fs * sw);
            if (k > 0 && k < nper / 2) p *= 2;
            P[k] += p;
        }
        nseg++;
    }
    for (int k = 0; k < nf; k++) { P[k] /= nseg > 0 ? nseg : 1; f[k] = k * fs / nper; }
    free(buf);
    free(w);
    *f_out = f;
    *P_out = P;
    return nf;
}

/* ---------- apilados y MTF (método D) ---------- */

static double lanczos3(double x)
{
    x = fabs(x);
    if (x < 1e-9) return 1;
    if (x >= 3) return 0;
    double px = M_PI * x;
    return 3 * sin(px) * sin(px / 3) / (px * px);
}

/* acc += la imagen (cuadrado de lado S, centrado en (ix, iy) del cuadro, menos el fondo) desplazada (dy, dx). */
static void shift_add(const TsImage *im, int ix, int iy, int S, double bg, double dy, double dx, double *acc, double *tmp)
{
    int h = S / 2;
    for (int j = 0; j < S; j++)
        for (int i = 0; i < S; i++) {
            int X = ix - h + i, Y = iy - h + j;
            tmp[(size_t)j * S + i] = (X >= 0 && Y >= 0 && X < im->w && Y < im->h) ? im->px[(size_t)Y * im->w + X] - bg : 0;
        }
    /* out(j, i) = in(j − dy, i − dx), separable, fuera = 0 */
    double wx[6], wy[6];
    int fx = (int)floor(-dx), fy = (int)floor(-dy);
    double rx = -dx - fx, ry = -dy - fy;
    for (int k = 0; k < 6; k++) { wx[k] = lanczos3(rx - (k - 2)); wy[k] = lanczos3(ry - (k - 2)); }
    double swx = 0, swy = 0;
    for (int k = 0; k < 6; k++) { swx += wx[k]; swy += wy[k]; }
    for (int k = 0; k < 6; k++) { wx[k] /= swx; wy[k] /= swy; }
    for (int j = 0; j < S; j++)
        for (int i = 0; i < S; i++) {
            double v = 0;
            for (int b = 0; b < 6; b++) {
                int yy = j + fy + b - 2;
                if (yy < 0 || yy >= S) continue;
                double rowv = 0;
                for (int a = 0; a < 6; a++) {
                    int xx = i + fx + a - 2;
                    if (xx < 0 || xx >= S) continue;
                    rowv += wx[a] * tmp[(size_t)yy * S + xx];
                }
                v += wy[b] * rowv;
            }
            acc[(size_t)j * S + i] += v;
        }
}

/* MTF radial de un apilado (como radial_mtf de Python): fondo del borde, ventana coseno en el borde, |DFT| sobre el
 * valor en cero, promedio por anillos enteros. Devuelve el número de anillos (S/2). */
static int radial_mtf(const double *img, int S, double *prof)
{
    int c = S / 2, nb = 0;
    double *b = malloc(sizeof(double) * (size_t)(12 * S));
    double *im = malloc(sizeof(double) * (size_t)S * S), *re = malloc(sizeof(double) * (size_t)S * S),
           *imv = malloc(sizeof(double) * (size_t)S * S), *cs = malloc(sizeof(double) * (size_t)S),
           *sn = malloc(sizeof(double) * (size_t)S);
    double *sum = calloc((size_t)c + 1, sizeof(double));
    int *cnt = calloc((size_t)c + 1, sizeof(int));
    if (!b || !im || !re || !imv || !cs || !sn || !sum || !cnt) { c = 0; goto out; }
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++) {
            if (y < 3 || y >= S - 3) b[nb++] = img[(size_t)y * S + x];
            if (x < 3 || x >= S - 3) b[nb++] = img[(size_t)y * S + x];
        }
    double bg = median_d(b, nb), r0 = 0.75 * c, r1 = 0.98 * c;
    for (int y = 0; y < S; y++)
        for (int x = 0; x < S; x++) {
            double r = hypot(x - c, y - c), wv = (r1 - r) / (r1 - r0);
            wv = wv < 0 ? 0 : wv > 1 ? 1 : wv;
            im[(size_t)y * S + x] = (img[(size_t)y * S + x] - bg) * (0.5 - 0.5 * cos(M_PI * wv));
        }
    for (int k = 0; k < S; k++) { cs[k] = cos(2 * M_PI * k / S); sn[k] = -sin(2 * M_PI * k / S); }
    /* filas */
    for (int y = 0; y < S; y++)
        for (int u = 0; u < S; u++) {
            double ar = 0, ai = 0;
            for (int x = 0; x < S; x++) { int k = (u * x) % S; ar += im[(size_t)y * S + x] * cs[k]; ai += im[(size_t)y * S + x] * sn[k]; }
            re[(size_t)y * S + u] = ar;
            imv[(size_t)y * S + u] = ai;
        }
    /* columnas, y el módulo */
    double F00 = 0;
    for (int u = 0; u < S; u++)
        for (int v = 0; v < S; v++) {
            double ar = 0, ai = 0;
            for (int y = 0; y < S; y++) {
                int k = (v * y) % S;
                double xr = re[(size_t)y * S + u], xi = imv[(size_t)y * S + u];
                ar += xr * cs[k] - xi * sn[k];
                ai += xr * sn[k] + xi * cs[k];
            }
            double mag = hypot(ar, ai);
            if (!u && !v) F00 = mag;
            int fu = u <= S / 2 ? u : u - S, fv = v <= S / 2 ? v : v - S;   /* frecuencia con signo */
            int rb = (int)lround(hypot(fu, fv));
            if (rb < c) { sum[rb] += mag; cnt[rb]++; }
        }
    for (int k = 0; k < c; k++) prof[k] = cnt[k] && F00 > 0 ? sum[k] / cnt[k] / F00 : 0;
out:
    free(b); free(im); free(re); free(imv); free(cs); free(sn); free(sum); free(cnt);
    return c;
}

static double mtf_tel(double fpix, double scale_rad, double lam, double D)
{
    double nu = fpix / scale_rad * lam / D;
    nu = nu < 0 ? 0 : nu > 1 ? 1 : nu;
    double m = 2 / M_PI * (acos(nu) - nu * sqrt(1 - nu * nu));
    double sc = fpix > 0 ? fabs(sin(M_PI * fpix) / (M_PI * fpix)) : 1;
    return m * sc;
}

static double fit_mtf(const double *fpix, const double *prof, int n, double scale_rad, double lam, double D, int shortexp)
{
    double sya = 0, saa = 0;
    int k = 0;
    for (int i = 0; i < n; i++) {
        double f_rad = fpix[i] / scale_rad, nu = f_rad * lam / D, mt = mtf_tel(fpix[i], scale_rad, lam, D);
        if (!(nu > 0.04 && nu < 0.6 && mt > 0.15 && prof[i] > 0.02)) continue;
        double y = log(prof[i] / mt), a = 3.44 * pow(lam * f_rad, 5.0 / 3.0);
        if (shortexp) a *= 1 - pow(nu, 1.0 / 3.0);
        sya += y * a;
        saa += a * a;
        k++;
    }
    if (k < 3 || saa <= 0) return NAN;
    double X = -sya / saa;
    return X > 0 ? pow(X, -3.0 / 5.0) : NAN;
}

/* Fracción pico/flujo (en la apertura r_ap) de un Airy pixelado, promediada en 25 posiciones subpíxel. */
static double airy_peak_fraction(double lam, double D, double scale_rad, double r_ap)
{
    int R = (int)ceil(r_ap) + 2, npx = 2 * R + 1, ovs = 9;
    double *P = malloc(sizeof(double) * (size_t)npx * npx), acc = 0;
    if (!P) return 0.1;
    int nn = 0;
    for (int oyk = 0; oyk < 5; oyk++)
        for (int oxk = 0; oxk < 5; oxk++) {
            double ox = (oxk + 0.5) / 5 - 0.5, oy = (oyk + 0.5) / 5 - 0.5;
            memset(P, 0, sizeof(double) * (size_t)npx * npx);
            for (int j = 0; j < npx * ovs; j++)
                for (int i = 0; i < npx * ovs; i++) {
                    double X = (i - (npx * ovs - 1) / 2.0) / ovs - ox, Y = (j - (npx * ovs - 1) / 2.0) / ovs - oy;
                    double x = M_PI * D * hypot(X, Y) * scale_rad / lam;
                    double I = x > 1e-9 ? pow(2 * j1(x) / x, 2) : 1;
                    P[(size_t)(j / ovs) * npx + i / ovs] += I;
                }
            double mx = 0, s = 0;
            for (int y = 0; y < npx; y++)
                for (int x = 0; x < npx; x++) {
                    double dx = x - R - ox, dy = y - R - oy;
                    if (dx * dx + dy * dy > r_ap * r_ap) continue;
                    double v = P[(size_t)y * npx + x];
                    s += v;
                    if (v > mx) mx = v;
                }
            if (s > 0) { acc += mx / s; nn++; }
        }
    free(P);
    return nn ? acc / nn : 0.1;
}

/* ---------- la estrella brillante: altura y escala ---------- */

const TsBrightStar TS_BRIGHT_STARS[] = {
    { "Sirius", "Sirio,alf CMa", 101.2872, -16.7161, -1.46 }, { "Canopus", "Canopo,alf Car", 95.9880, -52.6957, -0.74 },
    { "Rigil Kentaurus", "Alfa Centauri,Rigil Kent,alf Cen", 219.9021, -60.8340, -0.27 },
    { "Arcturus", "Arturo,alf Boo", 213.9153, 19.1824, -0.05 }, { "Vega", "alf Lyr", 279.2347, 38.7837, 0.03 },
    { "Capella", "Capela,alf Aur", 79.1723, 45.9980, 0.08 }, { "Rigel", "bet Ori", 78.6345, -8.2016, 0.13 },
    { "Procyon", "Proción,Procion,alf CMi", 114.8255, 5.2250, 0.34 }, { "Achernar", "Achenar,alf Eri", 24.4285, -57.2368, 0.46 },
    { "Betelgeuse", "alf Ori", 88.7929, 7.4071, 0.50 }, { "Hadar", "Agena,bet Cen", 210.9559, -60.3730, 0.61 },
    { "Altair", "alf Aql", 297.6958, 8.8683, 0.76 }, { "Acrux", "alf Cru", 186.6496, -63.0991, 0.76 },
    { "Aldebaran", "Aldebarán,alf Tau", 68.9802, 16.5093, 0.86 }, { "Antares", "alf Sco", 247.3519, -26.4320, 0.96 },
    { "Spica", "Espiga,alf Vir", 201.2982, -11.1613, 0.97 }, { "Pollux", "Pólux,Polux,bet Gem", 116.3290, 28.0262, 1.14 },
    { "Fomalhaut", "alf PsA", 344.4127, -29.6222, 1.16 }, { "Deneb", "alf Cyg", 310.3580, 45.2803, 1.25 },
    { "Mimosa", "Becrux,bet Cru", 191.9303, -59.6888, 1.25 }, { "Regulus", "Régulo,Regulo,alf Leo", 152.0930, 11.9672, 1.40 },
    { "Adhara", "eps CMa", 104.6565, -28.9721, 1.50 }, { "Castor", "Cástor,alf Gem", 113.6494, 31.8883, 1.58 },
    { "Shaula", "lam Sco", 263.4022, -37.1038, 1.62 }, { "Gacrux", "gam Cru", 187.7915, -57.1132, 1.63 },
    { "Bellatrix", "gam Ori", 81.2828, 6.3497, 1.64 }, { "Elnath", "bet Tau", 81.5730, 28.6074, 1.65 },
    { "Miaplacidus", "bet Car", 138.2999, -69.7172, 1.67 }, { "Alnilam", "eps Ori", 84.0534, -1.2019, 1.69 },
    { "Alnair", "alf Gru", 332.0583, -46.9610, 1.74 }, { "Regor", "gam Vel", 122.3831, -47.3366, 1.75 },
    { "Alnitak", "zet Ori", 85.1897, -1.9426, 1.77 }, { "Alioth", "eps UMa", 193.5073, 55.9598, 1.77 },
    { "Dubhe", "alf UMa", 165.9320, 61.7510, 1.79 }, { "Mirfak", "alf Per", 51.0807, 49.8612, 1.79 },
    { "Wezen", "del CMa", 107.0979, -26.3932, 1.83 }, { "Kaus Australis", "eps Sgr", 276.0430, -34.3846, 1.85 },
    { "Avior", "eps Car", 125.6285, -59.5095, 1.86 }, { "Alkaid", "eta UMa", 206.8852, 49.3133, 1.86 },
    { "Sargas", "tet Sco", 264.3297, -42.9978, 1.86 }, { "Menkalinan", "bet Aur", 89.8822, 44.9474, 1.90 },
    { "Atria", "alf TrA", 252.1662, -69.0277, 1.91 }, { "Alhena", "gam Gem", 99.4280, 16.3993, 1.92 },
    { "Peacock", "alf Pav", 306.4119, -56.7351, 1.94 }, { "Koo She", "del Vel", 131.1759, -54.7088, 1.96 },
    { "Mirzam", "bet CMa", 95.6749, -17.9559, 1.98 }, { "Alphard", "alf Hya", 141.8968, -8.6586, 1.98 },
    { "Polaris", "Polar,alf UMi", 37.9546, 89.2641, 1.98 }, { "Hamal", "alf Ari", 31.7934, 23.4624, 2.00 },
    { "Algieba", "gam Leo", 154.9931, 19.8415, 2.01 }, { "Diphda", "bet Cet", 10.8974, -17.9866, 2.04 },
    { "Nunki", "sig Sgr", 283.8164, -26.2967, 2.05 }, { "Menkent", "tet Cen", 211.6706, -36.3700, 2.06 },
    { "Alpheratz", "alf And", 2.0969, 29.0904, 2.06 }, { "Mirach", "bet And", 17.4330, 35.6206, 2.07 },
    { "Saiph", "kap Ori", 86.9391, -9.6696, 2.07 }, { "Tiaki", "bet Gru", 340.6669, -46.8846, 2.07 },
    { "Kochab", "bet UMi", 222.6764, 74.1555, 2.08 }, { "Rasalhague", "alf Oph", 263.7336, 12.5600, 2.08 },
};
const int TS_NBRIGHT = (int)(sizeof TS_BRIGHT_STARS / sizeof TS_BRIGHT_STARS[0]);

/* minúsculas, sin acentos ni espacios ni signos (los acentos UTF-8 de los alias son á é í ó ú) */
static void norm_name(const char *in, char *out, size_t n)
{
    size_t k = 0;
    for (const unsigned char *p = (const unsigned char *)in; *p && k + 1 < n; p++) {
        unsigned c = *p;
        if (c == 0xC3 && p[1]) {
            unsigned d = p[1] | 0x20;
            p++;
            c = d == 0xA1 ? 'a' : d == 0xA9 ? 'e' : d == 0xAD ? 'i' : d == 0xB3 ? 'o' : d == 0xBA ? 'u' : d == 0xB1 ? 'n' : 0;
            if (!c) continue;
        }
        if (isalnum(c)) out[k++] = (char)tolower(c);
    }
    out[k] = 0;
}

const TsBrightStar *ts_star_by_name(const char *name)
{
    char k[64], a[64];
    norm_name(name, k, sizeof k);
    if (!k[0]) return NULL;
    for (int i = 0; i < TS_NBRIGHT; i++) {
        norm_name(TS_BRIGHT_STARS[i].name, a, sizeof a);
        if (!strcmp(a, k)) return &TS_BRIGHT_STARS[i];
        const char *p = TS_BRIGHT_STARS[i].alias;
        while (p && *p) {
            const char *e = strchr(p, ',');
            char one[64];
            size_t l = e ? (size_t)(e - p) : strlen(p);
            if (l >= sizeof one) l = sizeof one - 1;
            memcpy(one, p, l);
            one[l] = 0;
            norm_name(one, a, sizeof a);
            if (!strcmp(a, k)) return &TS_BRIGHT_STARS[i];
            p = e ? e + 1 : NULL;
        }
    }
    return NULL;
}

void ts_star_altaz(double ra, double dec, double jd, double lat, double lon, double *alt, double *az)
{
    double d = jd - 2451545.0, y = d / 365.25, R = M_PI / 180;
    double ra_p = ra + (3.075 + 1.336 * sin(ra * R) * tan(dec * R)) * 15 / 3600 * y;
    double de_p = dec + 20.04 * cos(ra * R) / 3600 * y;
    double gmst = fmod(280.46061837 + 360.98564736629 * d, 360);
    double H = (gmst + lon - ra_p) * R, la = lat * R, de = de_p * R;
    double a = asin(sin(la) * sin(de) + cos(la) * cos(de) * cos(H));
    double z = atan2(-cos(de) * sin(H), sin(de) * cos(la) - cos(de) * sin(la) * cos(H));
    *alt = a / R;
    *az = fmod(z / R + 360, 360);
}

static const char *const ROMAN[6] = { "", "I", "II", "III", "IV", "V" };
static const char *const ANT_NAME[6] = { "", N_("perfecto"), N_("bueno"), N_("moderado"), N_("pobre"), N_("muy malo") };
const char *ts_antoniadi_roman(int a) { return a >= 1 && a <= 5 ? ROMAN[a] : ""; }
const char *ts_antoniadi_name(int a) { return a >= 1 && a <= 5 ? _(ANT_NAME[a]) : ""; }

static void classify(double eps500, int *ant, int *pick)
{
    static const double A[5] = { 0.4, 1.0, 2.5, 4.0, 1e9 };
    static const double P[10] = { 0.4, 0.7, 1.0, 1.7, 2.5, 3.2, 4.0, 6.7, 13.0, 1e9 };
    *ant = 5;
    for (int i = 0; i < 5; i++) if (eps500 <= A[i]) { *ant = i + 1; break; }
    *pick = 1;
    for (int i = 0; i < 10; i++) if (eps500 <= P[i]) { *pick = 10 - i; break; }
}

/* ---------- los cuadros de un SER ---------- */

static int ser_get(void *ud, int i, int channel, TsImage *im)
{
    int b;
    return ts_ser_frame((TsSer *)ud, i, channel, im, &b);
}

void ts_frames_from_ser(TsFrames *f, void *ser)
{
    TsSer *s = ser;
    memset(f, 0, sizeof *f);
    f->n = s->n;
    f->t = s->t;
    f->offx = s->offx;
    f->offy = s->offy;
    f->maxval = s->maxval;
    f->start_jd = s->start_jd;
    f->bayer = s->bayer[0] != 0;
    f->get = ser_get;
    f->ud = s;
}

/* ---------- el resultado ---------- */

void ts_see_opts_default(TsSeeOpts *o)
{
    memset(o, 0, sizeof *o);
    o->D_mm = 80;
    o->lambda_nm = 550;
    o->scale_as = 0.25;
    o->lat = o->lon = NAN;
    o->L0 = 25;
    o->rejection = 3;
    o->from_s = o->to_s = NAN;
    o->deg = 2;
    o->axis = SE_AXIS_AUTO;
    o->drift_scale = SE_SCALE_AUTO;
    o->channel = TS_CH_G;
}

void ts_see_plot_free(TsSeePlot *p)
{
    float **a[] = { &p->t, &p->x, &p->y, &p->xt, &p->yt, &p->flux, &p->strehl, &p->sf_tau, &p->sf_D, &p->sf_model,
                    &p->psd_f, &p->psd_P, &p->psd_Px, &p->psd_Py, &p->saa, &p->le, &p->mtf_f, &p->mtf_saa, &p->mtf_le };
    for (size_t k = 0; k < sizeof a / sizeof a[0]; k++) { free(*a[k]); *a[k] = NULL; }
    p->nv = p->nsf = p->npsd = p->nstack = p->nmtf = 0;
}

void ts_see_result_free(TsSeeResult *r) { ts_see_plot_free(&r->plot); }

static float *fdup(const double *v, int n)
{
    float *f = malloc(sizeof(float) * (size_t)(n > 0 ? n : 1));
    if (f) for (int i = 0; i < n; i++) f[i] = (float)v[i];
    return f;
}

/* Varianza con rechazo iterativo a k sigma, corregida por el recorte de una gaussiana. */
static double robust_var(const double *c, int n, double k, int *nrej)
{
    double s = 0;
    for (int i = 0; i < n; i++) s += c[i] * c[i];
    *nrej = 0;
    if (!(k > 0) || n < 30) return s / n;
    double pdf = exp(-0.5 * k * k) / sqrt(2 * M_PI), cdf = 0.5 * (1 + erf(k / sqrt(2.0)));
    double corr = 1 - 2 * k * pdf / (2 * cdf - 1);
    char *m = malloc((size_t)n);
    if (!m) return s / n;
    memset(m, 1, (size_t)n);
    double var = s / n;
    for (int it = 0; it < 30; it++) {
        double a = 0;
        int cnt = 0;
        for (int i = 0; i < n; i++) if (m[i]) { a += c[i] * c[i]; cnt++; }
        double sd = sqrt(a / (cnt ? cnt : 1) / corr);
        int changed = 0;
        for (int i = 0; i < n; i++) {
            char nm = fabs(c[i]) <= k * sd;
            if (nm != m[i]) { m[i] = nm; changed = 1; }
        }
        if (!changed) break;
    }
    double a = 0;
    int cnt = 0;
    for (int i = 0; i < n; i++) if (m[i]) { a += c[i] * c[i]; cnt++; }
    var = a / (cnt ? cnt : 1) / corr;
    *nrej = n - cnt;
    free(m);
    return var;
}

static double kurtosis(const double *c, int n)
{
    double m = 0, m2 = 0, m4 = 0;
    for (int i = 0; i < n; i++) m += c[i];
    m /= n;
    for (int i = 0; i < n; i++) { double d = c[i] - m; m2 += d * d; m4 += d * d * d * d; }
    m2 /= n; m4 /= n;
    return m2 > 0 ? m4 / (m2 * m2) - 3 : 0;
}

/* ---------- método C: ajuste de la función de estructura ---------- */

typedef struct {
    const Tilt *m;
    const double *tau, *Dm;
    int n;
    double T, scale_rad;
} SfFit;

static void sf_resid(const SfFit *s, const double *p, double *r)
{
    double r0 = exp(p[0]), V = exp(p[1]), n2 = p[2];
    double c0 = tilt_covT(s->m, 0, V, s->T, 0);
    for (int i = 0; i < s->n; i++) {
        double c = tilt_covT(s->m, s->tau[i], V, s->T, 0);
        double Dmod = 2 * n2 + 2 * (c0 - c) * pow(r0, -5.0 / 3.0) / (s->scale_rad * s->scale_rad);
        r[i] = (Dmod - s->Dm[i]) / s->Dm[i];
    }
}

/* Levenberg–Marquardt con cotas para 3 parámetros. Devuelve el costo ½Σr²; J (n×3, por filas) al final. */
static double sf_lm(const SfFit *s, double *p, const double *lo, const double *hi, double *J)
{
    int n = s->n;
    double *r = malloc(sizeof(double) * (size_t)n), *rt = malloc(sizeof(double) * (size_t)n), *rp = malloc(sizeof(double) * (size_t)n);
    if (!r || !rt || !rp) { free(r); free(rt); free(rp); return INFINITY; }
    for (int k = 0; k < 3; k++) p[k] = p[k] < lo[k] ? lo[k] : p[k] > hi[k] ? hi[k] : p[k];
    sf_resid(s, p, r);
    double cost = 0;
    for (int i = 0; i < n; i++) cost += r[i] * r[i];
    double lambda = 1e-3;
    for (int it = 0; it < 200; it++) {
        /* jacobiano por diferencias */
        for (int k = 0; k < 3; k++) {
            double q[3] = { p[0], p[1], p[2] }, h = 1e-6 * (fabs(p[k]) > 1 ? fabs(p[k]) : 1);
            if (k == 2) h = 1e-6 * (hi[2] > 0 ? hi[2] : 1);
            if (q[k] + h > hi[k]) h = -h;
            q[k] += h;
            sf_resid(s, q, rp);
            for (int i = 0; i < n; i++) J[i * 3 + k] = (rp[i] - r[i]) / h;
        }
        double A[9] = { 0 }, g[3] = { 0 };
        for (int i = 0; i < n; i++)
            for (int a = 0; a < 3; a++) {
                g[a] += J[i * 3 + a] * r[i];
                for (int b = 0; b < 3; b++) A[a * 3 + b] += J[i * 3 + a] * J[i * 3 + b];
            }
        int improved = 0;
        for (int tries = 0; tries < 12 && !improved; tries++) {
            double B[9], d[3];
            memcpy(B, A, sizeof B);
            for (int a = 0; a < 3; a++) B[a * 3 + a] += lambda * (A[a * 3 + a] + 1e-12);
            /* 3×3 por Cramer */
            double det = B[0] * (B[4] * B[8] - B[5] * B[7]) - B[1] * (B[3] * B[8] - B[5] * B[6]) + B[2] * (B[3] * B[7] - B[4] * B[6]);
            if (fabs(det) < 1e-300) { lambda *= 10; continue; }
            double inv[9] = { B[4] * B[8] - B[5] * B[7], B[2] * B[7] - B[1] * B[8], B[1] * B[5] - B[2] * B[4],
                              B[5] * B[6] - B[3] * B[8], B[0] * B[8] - B[2] * B[6], B[2] * B[3] - B[0] * B[5],
                              B[3] * B[7] - B[4] * B[6], B[1] * B[6] - B[0] * B[7], B[0] * B[4] - B[1] * B[3] };
            for (int a = 0; a < 3; a++) d[a] = -(inv[a * 3] * g[0] + inv[a * 3 + 1] * g[1] + inv[a * 3 + 2] * g[2]) / det;
            double q[3];
            for (int a = 0; a < 3; a++) {
                q[a] = p[a] + d[a];
                q[a] = q[a] < lo[a] ? lo[a] : q[a] > hi[a] ? hi[a] : q[a];
            }
            sf_resid(s, q, rt);
            double ct = 0;
            for (int i = 0; i < n; i++) ct += rt[i] * rt[i];
            if (ct < cost) {
                double rel = (cost - ct) / cost;
                memcpy(p, q, sizeof q);
                memcpy(r, rt, sizeof(double) * (size_t)n);
                cost = ct;
                lambda = lambda / 4 > 1e-10 ? lambda / 4 : 1e-10;
                improved = 1;
                if (rel < 1e-10) it = 1000;
            } else lambda *= 8;
        }
        if (!improved) break;
    }
    /* el jacobiano en la solución */
    for (int k = 0; k < 3; k++) {
        double q[3] = { p[0], p[1], p[2] }, h = 1e-6 * (fabs(p[k]) > 1 ? fabs(p[k]) : 1);
        if (k == 2) h = 1e-6 * (hi[2] > 0 ? hi[2] : 1);
        if (q[k] + h > hi[k]) h = -h;
        q[k] += h;
        sf_resid(s, q, rp);
        for (int i = 0; i < n; i++) J[i * 3 + k] = (rp[i] - r[i]) / h;
    }
    free(r); free(rt); free(rp);
    return 0.5 * cost;
}

/* ---------- el análisis ---------- */

typedef struct {
    void (*progress)(double, void *);
    void *ud;
    volatile int *cancel;
} Prog;

static int cancelled(const Prog *p) { return p->cancel && *p->cancel; }
static void prog(const Prog *p, double f) { if (p->progress) p->progress(f, p->ud); }

static void derived(TsSeeResult *r, double r0, double lam, double alt, double *r0_500, double *e_lam, double *e_500,
                    double *r0z, double *e500z)
{
    (void)r;
    *r0_500 = r0 * pow(500e-9 / lam, 1.2);
    *e_lam = 0.98 * lam / r0 * RAD2AS;
    *e_500 = 0.98 * 500e-9 / *r0_500 * RAD2AS;
    if (alt > 0) {
        double cz = sin(alt * M_PI / 180);
        *r0z = *r0_500 / pow(cz, 0.6);
        *e500z = *e_500 * pow(cz, 0.6);
    } else *r0z = *e500z = NAN;
}

int ts_see_run(const TsFrames *fr, const TsSeeOpts *o, TsSeeResult *r,
               void (*progress)(double, void *), void *ud, volatile int *cancel)
{
    memset(r, 0, sizeof *r);
    Prog pg = { progress, ud, cancel };
    double D = o->D_mm / 1000.0, lam = o->lambda_nm * 1e-9, T = o->exp_ms / 1000.0;
    double nan = NAN;
    r->r0_A = r->r0_B = r->r0_C = r->r0_Dle = r->r0_Dse = r->r0_B_lo = r->r0_B_hi = nan;
    r->V = r->V_fit = r->nug = r->vdx = r->vdy = r->alt_calc = r->star_dec = nan;
    r->tau0 = r->tau0_500 = r->tau0_500z = r->r0_500z = r->eps_500z = nan;
    r->strehl_med = r->strehl_p90 = r->strehl_f05 = nan;
    r->tracking = -1;
    if (!(D > 0) || !(lam > 0) || !(o->scale_as > 0)) { snprintf(r->err, sizeof r->err, "%s", _("faltan la abertura, la longitud de onda o la escala")); return -1; }
    if (!(o->exp_ms > 0)) warnf(r, "%s", _("No se indicó el tiempo de exposición: no se corrige su efecto."));
    int N = fr->n;
    if (o->max_frames > 0 && o->max_frames < N) N = o->max_frames;
    r->N = N;
    long ncpu = sysconf(_SC_NPROCESSORS_ONLN);
    int threads = o->threads > 0 ? o->threads : (int)(ncpu > 4 ? 4 : ncpu < 1 ? 1 : ncpu);

    /* arreglos por cuadro */
    double *xs = malloc(sizeof(double) * (size_t)N), *ys = malloc(sizeof(double) * (size_t)N);
    double *flux = malloc(sizeof(double) * (size_t)N), *peak = malloc(sizeof(double) * (size_t)N);
    double *ex = malloc(sizeof(double) * (size_t)N), *ey = malloc(sizeof(double) * (size_t)N);
    double *bgs = malloc(sizeof(double) * (size_t)N);
    double *t_all = malloc(sizeof(double) * (size_t)N);
    int *n_all = malloc(sizeof(int) * (size_t)N);
    char *found = calloc((size_t)N, 1), *satf = calloc((size_t)N, 1), *valid = calloc((size_t)N, 1);
    /* lo que se arma después */
    int *n_idx = NULL, *seg = NULL, *vmap = NULL;
    double *tv = NULL, *xv = NULL, *yv = NULL, *rx = NULL, *ry = NULL, *su = NULL, *sv = NULL, *tmp = NULL, *tmp2 = NULL;
    float *wk = NULL, *ga = NULL, *gb = NULL;
    double *wb = NULL;
    Tilt *model = NULL;
    TsImage im = { 0 };
    int ret = -1;
    if (!xs || !ys || !flux || !peak || !ex || !ey || !bgs || !t_all || !n_all || !found || !satf || !valid) {
        snprintf(r->err, sizeof r->err, "%s", _("sin memoria"));
        goto out;
    }

    /* el primer cuadro que se pueda leer */
    int i_first = 0;
    while (i_first < N && i_first < 20 && fr->get(fr->ud, i_first, o->channel, &im)) i_first++;
    if (i_first >= N || i_first >= 20) { snprintf(r->err, sizeof r->err, "%s", _("no se pudieron leer los primeros cuadros")); goto out; }
    double scale_as = o->scale_as * (fr->bayer ? 2 : 1);
    double scale_rad = scale_as / RAD2AS;
    double lod_px = lam / D / scale_rad;
    double r_ap = o->r_ap_as > 0 ? o->r_ap_as / scale_as : fmax(3.5 * lod_px, 6.0);
    double search = fmax(1.5 * r_ap, 12.0);
    int hs = (int)fmax(fmax(32, ceil(2.6 * r_ap)), 58);
    double sat = o->saturation > 0 ? o->saturation : 0.98 * (fr->maxval > 0 ? fr->maxval : 255);
    r->scale_nominal = scale_as;
    r->r_ap = r_ap;
    r->start_jd = fr->start_jd;

    /* los tiempos */
    double fps = 0, dt = 0;
    if (fr->t) {
        double *d = malloc(sizeof(double) * (size_t)N);
        if (d) {
            for (int i = 1; i < N; i++) d[i - 1] = fr->t[i] - fr->t[i - 1];
            dt = median_d(d, N - 1);
            free(d);
        }
        fps = 1 / dt;
        for (int i = 0; i < N; i++) { t_all[i] = fr->t[i]; n_all[i] = (int)lround(fr->t[i] / dt); }
        if (o->fps > 0 && fabs(o->fps - fps) / fps > 0.05)
            warnf(r, _("Los fps indicados (%.1f) difieren de los tiempos del SER (%.1f): se usan los del SER."), o->fps, fps);
        r->times = 1;
    } else if (o->fps > 0) {
        fps = o->fps;
        dt = 1 / fps;
        for (int i = 0; i < N; i++) { n_all[i] = fr->frame_number ? fr->frame_number[i] : i; t_all[i] = n_all[i] * dt; }
        r->times = fr->frame_number ? 3 : 2;
    } else {
        for (int i = 0; i < N; i++) { n_all[i] = i; t_all[i] = i; }
        warnf(r, "%s", _("Sin fps ni marcas de tiempo: no se pueden calcular V ni τ0, ni corregir la exposición y la deriva con el "
                         "modelo completo."));
    }
    r->fps = fps;
    r->dt = dt;

    /* el seguimiento de la estrella */
    size_t npx = (size_t)im.w * im.h;
    ga = malloc(sizeof(float) * npx);
    gb = malloc(sizeof(float) * npx);
    int win = 2 * ((int)ceil(r_ap + search + 5)) + 2;
    wk = malloc(sizeof(float) * (size_t)win * win * 4);
    wb = malloc(sizeof(double) * (size_t)win * win);
    if (!ga || !gb || !wk || !wb) { snprintf(r->err, sizeof r->err, "%s", _("sin memoria")); goto out; }
    double xp, yp;
    find_star(&im, ga, gb, &xp, &yp);
#define OX(i) (fr->offx ? fr->offx[i] : 0.0)
#define OY(i) (fr->offy ? fr->offy[i] : 0.0)
    double xa = xp + OX(i_first), ya = yp + OY(i_first);
    int lost = 0, nfound = 0;
    for (int i = 0; i < N; i++) {
        if (cancelled(&pg)) { snprintf(r->err, sizeof r->err, "%s", _("cancelado")); goto out; }
        xs[i] = ys[i] = flux[i] = peak[i] = ex[i] = ey[i] = nan;
        if (i != i_first && fr->get(fr->ud, i, o->channel, &im)) continue;
        if ((size_t)im.w * im.h > npx) {       /* un cuadro más grande (no debería) */
            npx = (size_t)im.w * im.h;
            float *a2 = realloc(ga, sizeof(float) * npx), *b2 = realloc(gb, sizeof(float) * npx);
            if (a2) ga = a2;
            if (b2) gb = b2;
            if (!a2 || !b2) { snprintf(r->err, sizeof r->err, "%s", _("sin memoria")); goto out; }
        }
        if (i == i_first) {   /* el primero ya está leído; se vuelve a leer igual para no complicar */
            if (fr->get(fr->ud, i, o->channel, &im)) continue;
        }
        double ox = OX(i), oy = OY(i);
        xp = xa - ox;
        yp = ya - oy;
        Meas m;
        int ok = !measure(&im, xp, yp, r_ap, search, sat, &m, wk, wb);
        if (!ok && ++lost >= 5) {
            find_star(&im, ga, gb, &xp, &yp);
            ok = !measure(&im, xp, yp, r_ap, search, sat, &m, wk, wb);
        }
        if (ok) {
            lost = 0;
            found[i] = 1;
            nfound++;
            xs[i] = m.x + ox; ys[i] = m.y + oy;
            flux[i] = m.flux; peak[i] = m.peak; satf[i] = (char)m.sat;
            ex[i] = m.ex; ey[i] = m.ey; bgs[i] = m.bg;
            xa = m.x + ox; ya = m.y + oy;
        }
        if (i % 50 == 0) prog(&pg, 0.6 * (i + 1) / N);
    }
    if (nfound < 20) { snprintf(r->err, sizeof r->err, "%s", _("no se pudo seguir la estrella en suficientes cuadros")); goto out; }
    tmp = malloc(sizeof(double) * (size_t)N);
    tmp2 = malloc(sizeof(double) * (size_t)N);
    if (!tmp || !tmp2) { snprintf(r->err, sizeof r->err, "%s", _("sin memoria")); goto out; }
    int k = 0;
    for (int i = 0; i < N; i++) if (found[i]) tmp[k++] = flux[i];
    double fmed = median_d(tmp, k);
    /* solo los cuadros donde de verdad se perdió la estrella: el centelleo duplica o reduce a la mitad el flujo */
    int nv = 0;
    for (int i = 0; i < N; i++) { valid[i] = found[i] && flux[i] > 0.15 * fmed && flux[i] < 6.0 * fmed; nv += valid[i]; }
    int nrej = N - nv;
    if (nrej > 0.05 * N)
        warnf(r, _("Se descartaron %d cuadros (%.0f %%) por estrella perdida (fuera de la ventana, nubes) o flujo anómalo."),
              nrej, 100.0 * nrej / N);
    int ns = 0;
    for (int i = 0; i < N; i++) if (valid[i]) ns += satf[i];
    double psat = 100.0 * ns / (nv ? nv : 1);
    if (psat > 1)
        warnf(r, _("%.0f %% de los cuadros tienen la estrella saturada: bajá la ganancia o la exposición. Los centroides se usan "
                   "igual, pero el Strehl y la MTF quedan sesgados."), psat);

    /* ---------- recorte y saltos (apply_events) ---------- */
    for (int i = 0; i < N; i++) {
        double ts = fps > 0 ? t_all[i] : n_all[i];
        if (!isnan(o->from_s) && ts < o->from_s) valid[i] = 0;
        if (!isnan(o->to_s) && ts > o->to_s) valid[i] = 0;
    }
    seg = calloc((size_t)N, sizeof(int));
    if (!seg) { snprintf(r->err, sizeof r->err, "%s", _("sin memoria")); goto out; }
    nv = 0;
    for (int i = 0; i < N; i++) nv += valid[i];
    if (fps > 0 && !o->no_cuts && nv > 60) {
        int *idx = malloc(sizeof(int) * (size_t)nv);
        int c = 0;
        for (int i = 0; i < N; i++) if (valid[i]) idx[c++] = i;
        int n0 = n_all[idx[0]], n1 = n_all[idx[nv - 1]], M = n1 - n0 + 1;
        int w = (int)lround(fps) > 5 ? (int)lround(fps) : 5;
        char *bad = calloc((size_t)M, 1);
        double *u = malloc(sizeof(double) * (size_t)M), *sm = malloc(sizeof(double) * (size_t)M), *v = malloc(sizeof(double) * (size_t)M);
        double *xpp = malloc(sizeof(double) * (size_t)nv), *yy = malloc(sizeof(double) * (size_t)nv);
        if (bad && u && sm && v && xpp && yy && M > w + 1) {
            for (int j = 0; j < nv; j++) xpp[j] = n_all[idx[j]] - n0;
            for (int pass = 0; pass < 2; pass++) {
                for (int j = 0; j < nv; j++) yy[j] = pass ? ys[idx[j]] : xs[idx[j]];
                for (int g = 0; g < M; g++) u[g] = interp(g, xpp, yy, nv, NAN);
                median_filter1(u, M, w, sm);
                for (int g = 0; g < M - w; g++) v[g] = (sm[g + w] - sm[g]) * fps / w;
                for (int g = M - w; g < M; g++) v[g] = v[M - w - 1 >= 0 ? M - w - 1 : 0];
                double mv = median_copy(v, M);
                double *dev = malloc(sizeof(double) * (size_t)M);
                if (!dev) continue;
                for (int g = 0; g < M; g++) dev[g] = fabs(v[g] - mv);
                double sc = 1.4826 * median_copy(dev, M) + 1e-9;
                double thr = fmax(6 * sc, 0.5 / scale_as);
                for (int g = 0; g < M; g++) if (dev[g] > thr) bad[g] = 1;
                free(dev);
            }
            int any = 0;
            for (int g = 0; g < M; g++) any |= bad[g];
            if (any) {
                /* dilatar w cuadros a cada lado */
                char *b2 = calloc((size_t)M, 1);
                for (int g = 0; g < M; g++)
                    if (bad[g]) for (int q = g - w; q <= g + w; q++) if (q >= 0 && q < M) b2[q] = 1;
                int minlen = (int)fmax(5 * fps, 50);
                int *segl = malloc(sizeof(int) * (size_t)M);
                int kseg = 0;
                for (int g = 0; g < M; g++) segl[g] = -1;
                for (int g = 0; g < M;) {
                    if (b2[g]) { g++; continue; }
                    int e = g;
                    while (e < M && !b2[e]) e++;
                    if (e - g >= minlen) { for (int q = g; q < e; q++) segl[q] = kseg; kseg++; }
                    g = e;
                }
                if (!kseg) warnf(r, "%s", _("No se encontró ningún tramo limpio de más de 5 s: se usa el video completo."));
                else {
                    char txt[300] = "";
                    for (int g = 0; g < M;) {
                        if (segl[g] >= 0) { g++; continue; }
                        int e = g;
                        while (e < M && segl[e] < 0) e++;
                        if (r->nexcl < SE_MAXEXCL) {
                            r->excl[r->nexcl][0] = (g + n0) / fps;
                            r->excl[r->nexcl][1] = (e - 1 + n0) / fps;
                            char one[40];
                            snprintf(one, sizeof one, "%s%.1f–%.1f s", r->nexcl ? ", " : "", r->excl[r->nexcl][0], r->excl[r->nexcl][1]);
                            if (strlen(txt) + strlen(one) < sizeof txt) strcat(txt, one);
                            r->nexcl++;
                        }
                        g = e;
                    }
                    for (int j = 0; j < nv; j++) {
                        int g = n_all[idx[j]] - n0;
                        if (segl[g] < 0) valid[idx[j]] = 0;
                        else seg[idx[j]] = segl[g];
                    }
                    if (kseg > 1)
                        warnf(r, _("Se detectaron saltos o cambios bruscos del seguimiento: se excluyeron los tramos %s y la deriva "
                                   "se quita por separado en %d tramos."), txt, kseg);
                    else
                        warnf(r, _("Se detectaron saltos o cambios bruscos del seguimiento: se excluyeron los tramos %s."), txt);
                }
                free(b2);
                free(segl);
            }
        }
        free(bad); free(u); free(sm); free(v); free(xpp); free(yy); free(idx);
    }
    /* la oscilación del principio (tocar el celular o la montura para empezar a grabar) */
    nv = 0;
    for (int i = 0; i < N; i++) nv += valid[i];
    if (fps > 0 && !o->no_cuts && isnan(o->from_s) && nv > 4 * fps) {
        int *idx = malloc(sizeof(int) * (size_t)nv);
        int c = 0;
        for (int i = 0; i < N; i++) if (valid[i]) idx[c++] = i;
        int n0 = n_all[idx[0]], M = n_all[idx[nv - 1]] - n0 + 1;
        int w = (int)lround(fps) > 5 ? (int)lround(fps) : 5;
        double *u = malloc(sizeof(double) * (size_t)M), *mf = malloc(sizeof(double) * (size_t)M), *r2 = calloc((size_t)M, sizeof(double));
        double *rms = malloc(sizeof(double) * (size_t)M), *xpp = malloc(sizeof(double) * (size_t)nv), *yy = malloc(sizeof(double) * (size_t)nv);
        if (u && mf && r2 && rms && xpp && yy) {
            for (int j = 0; j < nv; j++) xpp[j] = n_all[idx[j]] - n0;
            for (int pass = 0; pass < 2; pass++) {
                for (int j = 0; j < nv; j++) yy[j] = pass ? ys[idx[j]] : xs[idx[j]];
                for (int g = 0; g < M; g++) u[g] = interp(g, xpp, yy, nv, NAN);
                median_filter1(u, M, 2 * w + 1, mf);
                for (int g = 0; g < M; g++) r2[g] += (u[g] - mf[g]) * (u[g] - mf[g]) / 2;
            }
            uniform_nearest(r2, M, w, rms);
            for (int g = 0; g < M; g++) rms[g] = sqrt(rms[g]);
            double med = median_copy(rms, M), first = 0;
            for (int g = 0; g < w && g < M; g++) first += rms[g];
            first /= (w < M ? w : M);
            if (med > 0 && first > 1.4 * med) {
                int calm = -1;
                for (int g = 0; g < M; g++) if (rms[g] <= 1.25 * med) { calm = g; break; }
                if (calm >= 0 && calm < 0.35 * M) {
                    int cut = calm + w / 2;
                    double t_cut = (cut + n0) / fps;
                    int dropped = 0;
                    for (int i = 0; i < N; i++) if (valid[i] && n_all[i] < cut + n0) { valid[i] = 0; dropped = 1; }
                    if (dropped) {
                        if (r->nexcl < SE_MAXEXCL) {
                            memmove(r->excl[1], r->excl[0], sizeof r->excl[0] * (size_t)r->nexcl);
                            r->excl[0][0] = n0 / fps;
                            r->excl[0][1] = t_cut;
                            r->nexcl++;
                        }
                        warnf(r, _("La imagen oscilaba al empezar (vibración al tocar el celular o la montura): se excluyeron los "
                                   "primeros %.1f s. Usá un retardo antes de grabar."), t_cut);
                    }
                }
            }
        }
        free(u); free(mf); free(r2); free(rms); free(xpp); free(yy); free(idx);
    }
    nv = 0;
    for (int i = 0; i < N; i++) nv += valid[i];
    if (nv < 50) { snprintf(r->err, sizeof r->err, "%s", _("quedan muy pocos cuadros después del recorte")); goto out; }
    if (nv < 1000)
        warnf(r, _("Solo %d cuadros válidos: el error estadístico es apreciable; conviene grabar 3000 a 6000 cuadros."), nv);
    r->nvalid = nv;
    ns = 0;
    for (int i = 0; i < N; i++) if (valid[i]) ns += satf[i];
    r->sat_pct = 100.0 * ns / nv;

    n_idx = malloc(sizeof(int) * (size_t)nv);
    vmap = malloc(sizeof(int) * (size_t)nv);
    int *segv = malloc(sizeof(int) * (size_t)nv);
    tv = malloc(sizeof(double) * (size_t)nv); xv = malloc(sizeof(double) * (size_t)nv); yv = malloc(sizeof(double) * (size_t)nv);
    rx = malloc(sizeof(double) * (size_t)nv); ry = malloc(sizeof(double) * (size_t)nv);
    su = malloc(sizeof(double) * (size_t)nv); sv = malloc(sizeof(double) * (size_t)nv);
    if (!n_idx || !vmap || !segv || !tv || !xv || !yv || !rx || !ry || !su || !sv) { free(segv); snprintf(r->err, sizeof r->err, "%s", _("sin memoria")); goto out; }
    k = 0;
    for (int i = 0; i < N; i++)
        if (valid[i]) { vmap[k] = i; n_idx[k] = n_all[i]; tv[k] = t_all[i]; xv[k] = xs[i]; yv[k] = ys[i]; segv[k] = seg[i]; k++; }
    /* las etiquetas de tramo, consecutivas desde 0 */
    {
        int mx = 0;
        for (int j = 0; j < nv; j++) if (segv[j] > mx) mx = segv[j];
        int *ren = malloc(sizeof(int) * (size_t)(mx + 1)), next = 0;
        for (int q = 0; q <= mx; q++) ren[q] = -1;
        for (int j = 0; j < nv; j++) { if (ren[segv[j]] < 0) ren[segv[j]] = next++; segv[j] = ren[segv[j]]; }
        free(ren);
    }
    free(seg);
    seg = segv;

    /* ---------- la estrella: altura y escala por la deriva ---------- */
    const TsBrightStar *star = o->star[0] ? ts_star_by_name(o->star) : NULL;
    double altitude = o->altitude;
    if (star) {
        snprintf(r->star, sizeof r->star, "%s", star->name);
        r->star_dec = star->dec;
    }
    if (star && !isnan(o->lat) && !isnan(o->lon) && fr->start_jd > 0) {
        double mid = fr->start_jd + (fps > 0 ? 0.5 * (tv[nv - 1] - tv[0]) / 86400 : 0), az;
        ts_star_altaz(star->ra, star->dec, mid, o->lat, o->lon, &r->alt_calc, &az);
        if (!(altitude > 0)) {
            if (r->alt_calc > 3) altitude = round(r->alt_calc * 100) / 100;
            else warnf(r, _("Con el lugar y la hora dados, %s estaba bajo el horizonte (%.0f°): revisá el lugar y la hora del "
                            "video. No se corrige al cenit."), star->name, r->alt_calc);
        } else if (fabs(altitude - r->alt_calc) > 3)
            warnf(r, _("La altura indicada (%.0f°) difiere de la calculada para %s (%.1f°); se usa la indicada."), altitude,
                  star->name, r->alt_calc);
    }
    if (star && fps > 0 && nv > 20 && o->drift_scale != SE_SCALE_NO) {
        double vpx = hypot(slope(tv, xv, nv), slope(tv, yv, nv));
        double sid = SIDEREAL_AS_S * cos(star->dec * M_PI / 180);
        double ratio = sid / fmax(vpx * scale_as, 1e-9);
        if (o->drift_scale == SE_SCALE_YES || (ratio >= 0.7 && ratio <= 1.4)) {
            r->tracking = 0;
            double sn = scale_as;
            scale_as = sid / vpx;
            scale_rad = scale_as / RAD2AS;
            lod_px = lam / D / scale_rad;
            r->scale_from_drift = 1;
            if (fabs(ratio - 1) > 0.03)
                warnf(r, _("Escala calibrada con la deriva sidérea de %s (%.2f″/s, sin seguimiento): %.3f″/px en lugar de %.3f″/px "
                           "(%+.0f %%)."), star->name, sid, scale_as, sn, 100 * (ratio - 1));
        } else if (ratio > 1.4) {
            r->tracking = 1;
            if (ratio < 3)
                warnf(r, _("La estrella derivó %.1f″/s, menos que la sidérea (%.1f″/s) pero no poco: el seguimiento funciona a "
                           "medias. Se usa la escala nominal."), vpx * scale_as, sid);
        } else
            warnf(r, _("La estrella derivó %.1f″/s, más rápido que la sidérea (%.1f″/s): o la escala nominal está mal (revisá la "
                       "focal y la cámara) o la montura se movió. Se usa la escala nominal."), vpx * scale_as, sid);
    }
    r->altitude = altitude;
    r->scale_as = scale_as;
    r->scale_rad = scale_rad;
    r->lod_px = lod_px;
    prog(&pg, 0.62);

    /* ---------- la deriva y las componentes lentas ---------- */
    int deg = o->deg > 0 ? o->deg : 2, hp_n = 0;
    if (o->hp_sec > 0) {
        if (fps > 0) hp_n = (int)lround(o->hp_sec * fps);
        else warnf(r, "%s", _("El pasa-altos necesita los fps o marcas de tiempo: se ignora."));
    }
    remove_slow(n_idx, xv, nv, deg, hp_n, seg, rx);
    remove_slow(n_idx, yv, nv, deg, hp_n, seg, ry);
    r->duration = fps > 0 ? tv[nv - 1] - tv[0] : nan;
    if (fps > 0) { r->vdx = slope(tv, xv, nv) * scale_as; r->vdy = slope(tv, yv, nv) * scale_as; }
    double var_x = 0, var_y = 0, cxy = 0;
    for (int j = 0; j < nv; j++) { var_x += rx[j] * rx[j]; var_y += ry[j] * ry[j]; cxy += rx[j] * ry[j]; }
    var_x /= nv; var_y /= nv; cxy /= nv;
    /* autovalores de la matriz 2×2 */
    double tr = var_x + var_y, det = var_x * var_y - cxy * cxy, disc = sqrt(fmax(tr * tr / 4 - det, 0));
    double e0 = tr / 2 - disc, e1 = tr / 2 + disc;
    double ux, uy;   /* el autovector del menor */
    if (fabs(cxy) > 1e-15) { ux = cxy; uy = e0 - var_x; }
    else if (var_x <= var_y) { ux = 1; uy = 0; }
    else { ux = 0; uy = 1; }
    double un = hypot(ux, uy);
    ux /= un; uy /= un;
    double aniso = e1 / fmax(e0, 1e-12);
    double ang_min = fmod(atan2(uy, ux) * 180 / M_PI + 360, 180);
    int axis = o->axis, drift_axis = 0;
    if (axis == SE_AXIS_AUTO) {
        double vpx = fps > 0 ? hypot(r->vdx, r->vdy) / scale_as : 0;
        if (vpx > 1.0 && lod_px < 3.0) {
            /* sin seguimiento y con pocos píxeles por λ/D: la dirección perpendicular a la deriva */
            double dx = r->vdx / hypot(r->vdx, r->vdy), dy = r->vdy / hypot(r->vdx, r->vdy);
            ux = -dy; uy = dx;
            ang_min = fmod(atan2(uy, ux) * 180 / M_PI + 360, 180);
            drift_axis = 1;
            axis = SE_AXIS_MINOR;
        } else axis = aniso > 1.5 ? SE_AXIS_MINOR : SE_AXIS_BOTH;
    }
    int ncomp = 1;
    double var_use;
    if (axis == SE_AXIS_BOTH) { memcpy(su, rx, sizeof(double) * (size_t)nv); memcpy(sv, ry, sizeof(double) * (size_t)nv); ncomp = 2; var_use = 0.5 * (var_x + var_y); }
    else if (axis == SE_AXIS_MINOR) {
        var_use = 0;
        for (int j = 0; j < nv; j++) { su[j] = rx[j] * ux + ry[j] * uy; var_use += su[j] * su[j]; }
        var_use /= nv;
    } else if (axis == SE_AXIS_X) { memcpy(su, rx, sizeof(double) * (size_t)nv); var_use = var_x; }
    else { memcpy(su, ry, sizeof(double) * (size_t)nv); var_use = var_y; }
    r->axis_used = axis;
    r->drift_axis = drift_axis;
    r->aniso = aniso;
    r->ang_min = ang_min;
    double var_raw = var_use;
    double curt = ncomp == 2 ? 0.5 * (kurtosis(su, nv) + kurtosis(sv, nv)) : kurtosis(su, nv);
    r->kurt = curt;
    if (o->rejection > 0) {
        int n1, n2 = 0;
        double v1 = robust_var(su, nv, o->rejection, &n1), v2 = 0;
        if (ncomp == 2) v2 = robust_var(sv, nv, o->rejection, &n2);
        var_use = ncomp == 2 ? 0.5 * (v1 + v2) : v1;
        r->nrej = n1 + n2;
        int ntot = nv * ncomp;
        double expected = 2 * (1 - 0.5 * (1 + erf(o->rejection / sqrt(2.0)))) * ntot;
        double change = pow(var_use / var_raw, 0.6) - 1;
        if (r->nrej > 2 * expected + 3 || curt > 0.8)
            warnf(r, _("Movimientos bruscos (golpes, viento, montura): con el rechazo a %g sigma se descartaron %d posiciones "
                       "(%.1f %%; una distribución limpia daría %.1f %%); el seeing cambió %+.0f %%."), o->rejection, r->nrej,
                  100.0 * r->nrej / ntot, 100 * expected / ntot, 100 * change);
    } else if (curt > 0.8)
        warnf(r, _("La distribución de posiciones tiene colas anchas (curtosis %+.1f): hubo golpes o viento. Probá el rechazo a 3 sigma."), curt);
    const char *axis_txt = axis == SE_AXIS_BOTH ? _("el promedio de x e y") : axis == SE_AXIS_X ? _("solo x") : axis == SE_AXIS_Y ? _("solo y")
                         : drift_axis ? _("solo la dirección perpendicular a la deriva") : _("solo el eje de menor movimiento");
    if (drift_axis)
        warnf(r, _("La estrella derivó %.1f″/s (%.1f px/s): sin seguimiento cruza muchos píxeles y en esa dirección el centroide suma "
                   "los errores de la grilla de píxeles. Se usó %s. Con el seguimiento encendido se pueden usar las dos direcciones."),
              hypot(r->vdx, r->vdy), hypot(r->vdx, r->vdy) / scale_as, axis_txt);
    else if (aniso > 1.5) {
        if (axis != SE_AXIS_BOTH)
            warnf(r, _("Movimiento anisótropo (varianza máx./mín. = %.1f). La turbulencia mueve la imagen igual en todas las "
                       "direcciones, así que el exceso viene de la montura (error periódico, viento, balanceo). Se usó %s (%.0f° desde x)."),
                  aniso, axis_txt, ang_min);
        else
            warnf(r, _("Movimiento anisótropo (varianza máx./mín. = %.1f): posible error de la montura; conviene el eje automático."), aniso);
    }
    double noise_prop = 0;
    {
        int c = 0;
        for (int j = 0; j < nv; j++) { int i = vmap[j]; if (!isnan(ex[i])) { noise_prop += 0.5 * (ex[i] + ey[i]); c++; } }
        noise_prop /= c ? c : 1;
    }
    if (aniso > 8)
        warnf(r, _("Una dirección casi no se mueve (σ mínima = %.2f″, %.0f veces menos varianza que la otra). La turbulencia no "
                   "puede producir eso: si los cuadros se recortaron o alinearon con otro programa (el centrado de PIPP u otro), el "
                   "movimiento real se borró. Usá los cuadros originales sin recentrar."), sqrt(e0) * scale_as, aniso);
    r->sigma_x = sqrt(var_x) * scale_as;
    r->sigma_y = sqrt(var_y) * scale_as;
    r->sigma_raw = sqrt(var_raw) * scale_as;
    r->sigma_used = sqrt(var_use) * scale_as;
    if (cancelled(&pg)) { snprintf(r->err, sizeof r->err, "%s", _("cancelado")); goto out; }

    /* ---------- los modelos ---------- */
    double K = ts_tilt_K(D, lam);
    model = malloc(sizeof *model);
    if (!model || tilt_init(model, D, lam, o->L0 > 0 ? o->L0 : 0, threads)) { snprintf(r->err, sizeof r->err, "%s", _("sin memoria")); goto out; }
    r->K = K;
    prog(&pg, 0.7);

    /* A: clásico */
    double sig2_A = fmax(var_use - noise_prop, 1e-12) * scale_rad * scale_rad;
    r->r0_A = pow(K * lam * lam * pow(D, -1.0 / 3.0) / sig2_A, 0.6);

    /* C: función de estructura temporal */
    double V = nan, nug = nan;
    int v_limit = 0;
    double fps_min = 8.0 / D;
    double sf_p[3] = { 0, 0, 0 };
    int have_sf = 0;
    if (fps > 0 && fps < fps_min) {
        v_limit = 1;
        warnf(r, _("Con %.0f fps los cuadros son prácticamente independientes: el seeing (r0) se mide bien, pero V y τ0 no se pueden "
                   "determinar con un solo video (hacen falta ≳ %.0f fps). El método B supone V = 10 m/s y da el rango para 4 a 25 m/s."),
              fps, fps_min);
    } else if (fps > 0) {
        int span = n_idx[nv - 1] - n_idx[0];
        int kmax = (int)fmax(5, fmin(0.5 * fps, span / 10.0));
        int lags[64], nl = 0;
        for (int q = 0; q < 40; q++) {
            int l = (int)lround(pow(10, log10((double)kmax) * q / 39.0));
            if (!nl || l != lags[nl - 1]) lags[nl++] = l;
        }
        /* la función de estructura de los residuos (ambos ejes, en la grilla completa) */
        int n0 = n_idx[0], M = n_idx[nv - 1] - n0 + 1;
        double *gx = malloc(sizeof(double) * (size_t)M), *gy = malloc(sizeof(double) * (size_t)M);
        double tau[64], Dm[64];
        int nsf = 0;
        if (gx && gy) {
            for (int g = 0; g < M; g++) gx[g] = gy[g] = nan;
            for (int j = 0; j < nv; j++) { gx[n_idx[j] - n0] = rx[j]; gy[n_idx[j] - n0] = ry[j]; }
            double Dmin = INFINITY;
            for (int q = 0; q < nl; q++) {
                int l = lags[q], np = 0;
                double s = 0;
                for (int g = 0; g + l < M; g++) {
                    double dx = gx[g + l] - gx[g], dy = gy[g + l] - gy[g];
                    if (isnan(dx) || isnan(dy)) continue;
                    s += (dx * dx + dy * dy) / 2;
                    np++;
                }
                if (np > 20) { tau[nsf] = l * dt; Dm[nsf] = s / np; if (Dm[nsf] < Dmin) Dmin = Dm[nsf]; nsf++; }
            }
            if (nsf >= 4) {
                SfFit sf = { model, tau, Dm, nsf, T, scale_rad };
                double nug_max = fmax(4.0 * noise_prop, 0.03 * Dmin);
                double lo[3] = { log(0.005), log(0.3), 0 }, hi[3] = { log(1.0), log(80.0), nug_max };
                double best = INFINITY, bp[3] = { 0 }, J[64 * 3], bJ[64 * 3];
                double V0s[4] = { 2, 6, 15, 35 };
                for (int s0 = 0; s0 < 4; s0++) {
                    double p[3] = { log(fmax(r->r0_A, 0.006)), log(V0s[s0]), 0.5 * nug_max };
                    double c = sf_lm(&sf, p, lo, hi, J);
                    if (c < best) { best = c; memcpy(bp, p, sizeof bp); memcpy(bJ, J, sizeof(double) * 3 * (size_t)nsf); }
                }
                if (isfinite(best)) {
                    r->r0_C = exp(bp[0]);
                    V = exp(bp[1]);
                    nug = bp[2];
                    memcpy(sf_p, bp, sizeof sf_p);
                    have_sf = 1;
                    double c0 = tilt_covT(model, 0, V, T, 0);
                    double atm1 = c0 - tilt_covT(model, tau[0], V, T, 0), atmN = c0 - tilt_covT(model, tau[nsf - 1], V, T, 0);
                    /* σ(ln V) con las dos primeras columnas del jacobiano */
                    double a = 0, b = 0, cc = 0;
                    for (int i = 0; i < nsf; i++) { a += bJ[i * 3] * bJ[i * 3]; b += bJ[i * 3] * bJ[i * 3 + 1]; cc += bJ[i * 3 + 1] * bJ[i * 3 + 1]; }
                    double dett = a * cc - b * b, sig_lnV = INFINITY;
                    int dof = nsf - 3 > 1 ? nsf - 3 : 1;
                    if (dett > 0) sig_lnV = sqrt(fmax(a / dett * (2 * best / dof), 0));
                    if (atm1 / atmN > 0.6 || V > 75 || V * dt > 1.5 * D || sig_lnV > 0.35) {
                        v_limit = 1;
                        warnf(r, "%s", _("La frecuencia de cuadros es baja para la escala temporal de la turbulencia: V y τ0 no se pueden "
                                         "determinar con este video (para el método B se supone V = 10 m/s)."));
                    }
                    double rr[64];
                    sf_resid(&sf, bp, rr);
                    double s2 = 0;
                    for (int i = 0; i < nsf; i++) s2 += rr[i] * rr[i];
                    r->sf_rms = sqrt(s2 / nsf);
                    /* para el gráfico: ″² por eje */
                    TsSeePlot *P = &r->plot;
                    P->nsf = nsf;
                    P->sf_tau = malloc(sizeof(float) * (size_t)nsf);
                    P->sf_D = malloc(sizeof(float) * (size_t)nsf);
                    P->sf_model = malloc(sizeof(float) * (size_t)nsf);
                    if (P->sf_tau && P->sf_D && P->sf_model)
                        for (int i = 0; i < nsf; i++) {
                            P->sf_tau[i] = (float)tau[i];
                            P->sf_D[i] = (float)(Dm[i] * scale_as * scale_as);
                            P->sf_model[i] = (float)((rr[i] + 1) * Dm[i] * scale_as * scale_as);
                        }
                    else P->nsf = 0;
                }
            }
        }
        free(gx);
        free(gy);
    }
    (void)have_sf;
    (void)sf_p;
    r->V_fit = V;
    r->nug = nug;
    prog(&pg, 0.8);

    /* B: varianza con el modelo completo */
    double noise_B = (!isnan(nug) && !v_limit) ? nug : noise_prop;
    double sig2_B = fmax(var_use - noise_B, 1e-12) * scale_rad * scale_rad;
    if (!isnan(V) && v_limit) V = nan;
    double unit;
    if (fps > 0) {
        double VB = isnan(V) ? 10.0 : V;
        unit = pipeline_var_unit(model, VB, T, n_idx, nv, dt, deg, hp_n, seg, 0);
        if (isnan(V)) {
            double u4 = pipeline_var_unit(model, 4.0, T, n_idx, nv, dt, deg, hp_n, seg, 0);
            double u25 = pipeline_var_unit(model, 25.0, T, n_idx, nv, dt, deg, hp_n, seg, 0);
            double a = pow(u4 / sig2_B, 0.6), b = pow(u25 / sig2_B, 0.6);
            r->r0_B_lo = fmin(a, b);
            r->r0_B_hi = fmax(a, b);
        }
    } else unit = tilt_cov(model, 0, 0);
    r->r0_B = pow(unit / sig2_B, 0.6);
    r->frac_model = unit / (K * lam * lam * pow(D, -1.0 / 3.0));
    if (v_limit && !isnan(r->r0_C) && isnan(V)) r->r0_C = nan;
    r->V = V;
    r->v_limit = v_limit;
    r->noise_as = sqrt(fmax(noise_B, 0)) * scale_as;
    prog(&pg, 0.88);
    if (cancelled(&pg)) { snprintf(r->err, sizeof r->err, "%s", _("cancelado")); goto out; }

    /* ---------- apilados (método D) y Strehl: otra pasada por los cuadros ---------- */
    {
        int S = 2 * hs + 1;
        int stride = N / 6000 + 1;
        double *saa = calloc((size_t)S * S, sizeof(double)), *le = calloc((size_t)S * S, sizeof(double)), *tb = malloc(sizeof(double) * (size_t)S * S);
        double *xt = malloc(sizeof(double) * (size_t)nv), *yt = malloc(sizeof(double) * (size_t)nv);
        if (saa && le && tb && xt && yt) {
            for (int j = 0; j < nv; j++) { xt[j] = xv[j] - rx[j]; yt[j] = yv[j] - ry[j]; }
            int nst = 0, nonsat = 0;
            for (int j = 0; j < nv; j++) nonsat += !satf[vmap[j]];
            int skip_sat = nonsat >= 0.5 * nv;
            for (int j = 0; j < nv; j += stride) {
                int i = vmap[j];
                if (skip_sat && satf[i]) continue;
                if (fr->get(fr->ud, i, o->channel, &im)) continue;
                double ox = OX(i), oy = OY(i);
                double cx = xs[i] - ox, cy = ys[i] - oy;     /* en el cuadro */
                int ix = (int)lround(cx), iy = (int)lround(cy);
                /* exposición corta: cada cuadro centrado en su centroide; larga: solo sin la deriva */
                shift_add(&im, ix, iy, S, bgs[i], iy - cy, ix - cx, saa, tb);
                shift_add(&im, ix, iy, S, bgs[i], iy - (yt[j] - oy), ix - (xt[j] - ox), le, tb);
                nst++;
                if (cancelled(&pg)) break;
                if (nst % 50 == 0) prog(&pg, 0.88 + 0.1 * j / nv);
            }
            TsSeePlot *P = &r->plot;
            int nr = S / 2;
            double *pf = malloc(sizeof(double) * (size_t)nr), *ps = malloc(sizeof(double) * (size_t)nr), *pl = malloc(sizeof(double) * (size_t)nr);
            if (pf && ps && pl && nst > 0) {
                radial_mtf(saa, S, ps);
                radial_mtf(le, S, pl);
                for (int q = 0; q < nr; q++) pf[q] = (double)q / S;
                r->r0_Dle = fit_mtf(pf, pl, nr, scale_rad, lam, D, 0);
                r->r0_Dse = fit_mtf(pf, ps, nr, scale_rad, lam, D, 1);
                P->nstack = S;
                P->saa = fdup(saa, S * S);
                P->le = fdup(le, S * S);
                P->nmtf = nr;
                P->mtf_f = fdup(pf, nr);
                P->mtf_saa = fdup(ps, nr);
                P->mtf_le = fdup(pl, nr);
            }
            free(pf); free(ps); free(pl);
            /* la serie para el gráfico */
            P->nv = nv;
            P->t = fdup(tv, nv);
            P->x = fdup(xv, nv);
            P->y = fdup(yv, nv);
            P->xt = fdup(xt, nv);
            P->yt = fdup(yt, nv);
        }
        free(saa); free(le); free(tb); free(xt); free(yt);
    }

    /* Strehl instantáneo aproximado */
    {
        double pf_th = airy_peak_fraction(lam, D, scale_rad, r_ap);
        double *st = malloc(sizeof(double) * (size_t)nv), *fl = malloc(sizeof(double) * (size_t)nv);
        int c = 0, gt = 0;
        if (st && fl) {
            for (int j = 0; j < nv; j++) {
                int i = vmap[j];
                double s = peak[i] / flux[i] / pf_th;
                fl[j] = flux[i];
                if (!satf[i] && isfinite(s)) { tmp[c++] = s; gt += s > 0.5; }
                st[j] = s;
            }
            r->plot.strehl = fdup(st, nv);
            r->plot.flux = fdup(fl, nv);
            if (c) {
                memcpy(tmp2, tmp, sizeof(double) * (size_t)c);
                r->strehl_med = median_d(tmp, c);
                r->strehl_p90 = percentile_d(tmp2, c, 90);
                r->strehl_f05 = (double)gt / c;
            }
        }
        free(st);
        free(fl);
    }

    /* ---------- el resultado ---------- */
    double main_r0 = r->r0_B;
    r->r0 = main_r0;
    derived(r, main_r0, lam, altitude, &r->r0_500, &r->eps_lam, &r->eps_500, &r->r0_500z, &r->eps_500z);
    classify(r->eps_500, &r->antoniadi, &r->pickering);
    r->D_r0 = D / main_r0;
    if (!isnan(V)) {
        r->tau0 = 0.314 * main_r0 / V;
        r->tau0_500 = 0.314 * r->r0_500 / V;
        if (!isnan(r->r0_500z)) r->tau0_500z = 0.314 * r->r0_500z / V;
    }
    if (!(altitude > 0)) warnf(r, "%s", _("Sin la altura de la estrella no se corrige al cenit (el seeing crece como sec(z)^0,6)."));
    if (!isnan(r->r0_C) && fabs(log(r->r0_C / r->r0_B)) > log(1.3))
        warnf(r, _("Los métodos B y C difieren más de 30 %% (r0 %.1f contra %.1f cm): revisá las vibraciones en el espectro."),
              100 * r->r0_B, 100 * r->r0_C);

    /* espectro y picos */
    if (fps > 0) {
        int n0 = n_idx[0], M = n_idx[nv - 1] - n0 + 1;
        double *xpp = malloc(sizeof(double) * (size_t)nv), *ux2 = malloc(sizeof(double) * (size_t)M), *uy2 = malloc(sizeof(double) * (size_t)M);
        if (xpp && ux2 && uy2) {
            for (int j = 0; j < nv; j++) xpp[j] = n_idx[j] - n0;
            for (int g = 0; g < M; g++) { ux2[g] = interp(g, xpp, rx, nv, NAN); uy2[g] = interp(g, xpp, ry, nv, NAN); }
            int want = (int)fmin(2048, fmax(64, M / 6)), nper = 64;
            while (nper * 2 <= want) nper *= 2;
            double *f = NULL, *Px = NULL, *Py = NULL, *f2 = NULL;
            int nf = welch(ux2, M, fps, nper, &f, &Px);
            int nf2 = welch(uy2, M, fps, nper, &f2, &Py);
            if (nf && nf == nf2) {
                double *P = malloc(sizeof(double) * (size_t)nf);
                for (int q = 0; q < nf; q++) {
                    Px[q] *= scale_as * scale_as;
                    Py[q] *= scale_as * scale_as;
                    P[q] = 0.5 * (Px[q] + Py[q]);
                }
                TsSeePlot *pp = &r->plot;
                pp->npsd = nf;
                pp->psd_f = fdup(f, nf);
                pp->psd_P = fdup(P, nf);
                pp->psd_Px = fdup(Px, nf);
                pp->psd_Py = fdup(Py, nf);
                if (nf > 20) {
                    double *lp = malloc(sizeof(double) * (size_t)nf), *base = malloc(sizeof(double) * (size_t)nf);
                    double ratio[4096];
                    int cand[4096], nc = 0;
                    if (lp && base && nf <= 4096) {
                        for (int q = 0; q < nf; q++) lp[q] = log(P[q] + 1e-30);
                        /* median_filter de tamaño 9, borde reflejado */
                        for (int q = 0; q < nf; q++) {
                            double wv[9];
                            for (int a = 0; a < 9; a++) {
                                int jj = q - 4 + a;
                                jj = jj < 0 ? -jj - 1 : jj >= nf ? 2 * nf - jj - 1 : jj;
                                wv[a] = lp[jj];
                            }
                            base[q] = median_d(wv, 9);
                        }
                        for (int q = 0; q < nf; q++) {
                            ratio[q] = exp(lp[q] - base[q]);
                            if (ratio[q] > 4 && f[q] > 0.8) cand[nc++] = q;
                        }
                        for (int a = 0; a < nc; a++)
                            for (int b = a + 1; b < nc; b++)
                                if (ratio[cand[b]] > ratio[cand[a]]) { int t = cand[a]; cand[a] = cand[b]; cand[b] = t; }
                        for (int a = 0; a < nc && a < 3; a++) r->vib[r->nvib++] = f[cand[a]];
                        if (r->nvib) {
                            qsort(r->vib, (size_t)r->nvib, sizeof(double), cmpd);
                            char txt[120] = "";
                            for (int a = 0; a < r->nvib; a++) {
                                char one[32];
                                snprintf(one, sizeof one, "%s%.1f Hz", a ? ", " : "", r->vib[a]);
                                strcat(txt, one);
                            }
                            warnf(r, _("Picos en el espectro (posibles vibraciones) en %s."), txt);
                        }
                    }
                    free(lp);
                    free(base);
                }
                free(P);
            }
            free(f); free(Px); free(f2); free(Py);
        }
        free(xpp); free(ux2); free(uy2);
    }
    prog(&pg, 1.0);
    r->ok = 1;
    ret = 0;
#undef OX
#undef OY
out:
    if (!r->ok) ts_see_plot_free(&r->plot);
    ts_image_free(&im);
    free(xs); free(ys); free(flux); free(peak); free(ex); free(ey); free(bgs); free(t_all); free(n_all);
    free(found); free(satf); free(valid); free(n_idx); free(seg); free(vmap);
    free(tv); free(xv); free(yv); free(rx); free(ry); free(su); free(sv); free(tmp); free(tmp2);
    free(wk); free(wb); free(ga); free(gb); free(model);
    return ret;
}
