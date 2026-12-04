/* Telescopium — sistemas ópticos con trazado de rayos. Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "raytrace.h"
#include "glass.h"
#include "gettext.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

const char *const RT_TEMPLATE_KEYS[RT_T_N] = { "singlet", "doublet", "doublet-air", "ed-doublet", "sphere", "newtonian",
                                               "cassegrain", "rc", "dall-kirkham", "sct", "maksutov", "schmidt" };
const char *const RT_TEMPLATE_NAMES[RT_T_N] = {
    N_("Lente simple"), N_("Doblete cementado"), N_("Doblete con aire (Fraunhofer)"), N_("Doblete ED"), N_("Espejo esférico"), N_("Newton (parabólico)"), N_("Cassegrain clásico"),
    N_("Ritchey-Chrétien"), N_("Dall-Kirkham"), N_("Schmidt-Cassegrain"), N_("Maksutov-Cassegrain (Gregory)"),
    N_("Cámara Schmidt"),
};

void rt_system_init(RtSystem *s)
{
    memset(s, 0, sizeof *s);
    s->aperture = 80;
    s->field_deg = 0.5;
    s->nw = 4;
    s->wl[0] = TS_LINE_e; s->wt[0] = 1.0;     /* las pesos: la sensibilidad del ojo (fotópica) */
    s->wl[1] = TS_LINE_F; s->wt[1] = 0.14;
    s->wl[2] = TS_LINE_C; s->wt[2] = 0.06;
    s->wl[3] = TS_LINE_g; s->wt[3] = 0.02;
    s->focus = RT_FOCUS_BEST;
}

static int is_mirror(const RtSurf *f) { return !strcasecmp(f->glass, "MIRROR"); }

/* el índice del medio que sigue a cada superficie, para una λ */
static void indices(const RtSystem *s, double lam, double *nafter)
{
    double n = 1;
    for (int i = 0; i < s->n; i++) {
        const RtSurf *f = &s->s[i];
        if (is_mirror(f)) { nafter[i] = n; continue; }
        if (!f->glass[0] || !strcasecmp(f->glass, "AIR")) n = 1;
        else {
            const TsGlass *g = ts_glass_find(f->glass);
            n = g ? ts_glass_n(g, lam) : 1;
        }
        nafter[i] = n;
    }
}

int rt_system_valid(const RtSystem *s, char *err, int nerr)
{
    if (s->n < 1) { snprintf(err, nerr, "%s", _("el sistema no tiene superficies")); return 0; }
    if (!(s->aperture > 0)) { snprintf(err, nerr, "%s", _("falta la abertura")); return 0; }
    for (int i = 0; i < s->n; i++) {
        const RtSurf *f = &s->s[i];
        if (f->glass[0] && !is_mirror(f) && strcasecmp(f->glass, "AIR") && !ts_glass_find(f->glass)) {
            snprintf(err, nerr, _("superficie %d: no conozco el vidrio «%s»"), i + 1, f->glass);
            return 0;
        }
    }
    return 1;
}

double rt_z_of(const RtSystem *s, int i)
{
    double z = 0;
    for (int j = 0; j < i && j < s->n; j++) z += s->s[j].t;
    return z;
}

double rt_image_z(const RtSystem *s) { return rt_z_of(s, s->n); }

/* la sagita y su derivada respecto de r */
static int sag(const RtSurf *f, double r2, double *z, double *dzdr)
{
    double c = f->r != 0 ? 1 / f->r : 0, r = sqrt(r2);
    double q = 1 - (1 + f->k) * c * c * r2;
    if (q < 0) return 0;
    double sq = sqrt(q);
    *z = c * r2 / (1 + sq);
    *dzdr = sq > 1e-15 ? c * r / sq : 0;
    double rp = r2 * r2, rd = 4 * r2 * r;   /* r⁴ y su derivada */
    for (int k = 0; k < 4; k++) {
        *z += f->a[k] * rp;
        *dzdr += f->a[k] * rd;
        rd = rp * r * (6 + 2 * k);           /* d/dr de r^(6+2k) = (6+2k) r^(5+2k) */
        rp *= r2;
    }
    return 1;
}

int rt_sag(const RtSurf *f, double r, double *z)
{
    double d;
    return sag(f, r * r, z, &d);
}

static int trace(const RtSystem *s, double px, double py, double hy, double lam, double zimg, int obs, RtRay *o,
                 double (*path)[3])
{
    memset(o, 0, sizeof *o);
    double rr = px * px + py * py;
    if (rr > 1 + 1e-12) return 0;
    if (obs && s->obstruction > 0 && rr < s->obstruction * s->obstruction) return 0;
    double nafter[RT_MAXS];
    indices(s, lam, nafter);
    double h = s->aperture / 2, th = hy * s->field_deg * M_PI / 180;
    double d[3] = { 0, sin(th), cos(th) };
    double P[3] = { px * h, py * h, 0 }, Q[3] = { 0, 0, -20 };
    double back = (P[0] - Q[0]) * d[0] + (P[1] - Q[1]) * d[1] + (P[2] - Q[2]) * d[2];
    double p[3] = { P[0] - back * d[0], P[1] - back * d[1], P[2] - back * d[2] };
    if (path) { path[0][0] = p[0]; path[0][1] = p[1]; path[0][2] = p[2]; }
    double n = 1, opl = 0, zv = 0;
    for (int i = 0; i < s->n; i++) {
        const RtSurf *f = &s->s[i];
        /* la intersección: Newton desde el plano del vértice */
        if (fabs(d[2]) < 1e-12) return 0;
        double t = (zv - p[2]) / d[2];
        int conv = 0;
        for (int it = 0; it < 40; it++) {
            double x = p[0] + t * d[0], y = p[1] + t * d[1], z = p[2] + t * d[2], r2 = x * x + y * y, sz, dr;
            if (!sag(f, r2, &sz, &dr)) return 0;
            double r = sqrt(r2), F = z - zv - sz;
            double dFdt = d[2] - (r > 1e-15 ? dr * (x * d[0] + y * d[1]) / r : 0);
            if (fabs(dFdt) < 1e-15) return 0;
            double dt = F / dFdt;
            t -= dt;
            if (fabs(dt) < 1e-11) { conv = 1; break; }
        }
        if (!conv || t < -1e-9) return 0;
        for (int k = 0; k < 3; k++) p[k] += t * d[k];
        opl += n * t;
        double r2 = p[0] * p[0] + p[1] * p[1], sz, dr;
        if (!sag(f, r2, &sz, &dr)) return 0;
        if (f->sd > 0 && r2 > f->sd * f->sd * 1.0002) return 0;
        double r = sqrt(r2);
        double N[3] = { r > 1e-15 ? -dr * p[0] / r : 0, r > 1e-15 ? -dr * p[1] / r : 0, 1 };
        double nn = sqrt(N[0] * N[0] + N[1] * N[1] + N[2] * N[2]);
        for (int k = 0; k < 3; k++) N[k] /= nn;
        double ci = d[0] * N[0] + d[1] * N[1] + d[2] * N[2];
        if (is_mirror(f)) {
            for (int k = 0; k < 3; k++) d[k] -= 2 * ci * N[k];
        } else {
            double n2 = nafter[i];
            if (ci < 0) { for (int k = 0; k < 3; k++) N[k] = -N[k]; ci = -ci; }
            double mu = n / n2, q = 1 - mu * mu * (1 - ci * ci);
            if (q < 0) return 0;               /* reflexión total */
            double g = sqrt(q) - mu * ci;
            for (int k = 0; k < 3; k++) d[k] = mu * d[k] + g * N[k];
            n = n2;
        }
        if (path) { path[i + 1][0] = p[0]; path[i + 1][1] = p[1]; path[i + 1][2] = p[2]; }
        zv += f->t;
    }
    /* hasta el plano imagen */
    if (fabs(d[2]) < 1e-12) return 0;
    double t = (zimg - p[2]) / d[2];
    o->x = p[0] + t * d[0];
    o->y = p[1] + t * d[1];
    o->z = zimg;
    o->l = d[0]; o->m = d[1]; o->n = d[2];
    o->opl = opl + n * t;
    o->ok = 1;
    if (path) { path[s->n + 1][0] = o->x; path[s->n + 1][1] = o->y; path[s->n + 1][2] = zimg; }
    return 1;
}

int rt_trace(const RtSystem *s, double px, double py, double hy, double lam, double zimg, RtRay *out, double (*path)[3])
{
    return trace(s, px, py, hy, lam, zimg, 1, out, path);
}

/* el último tramo de un rayo: el punto en la última superficie y la dirección */
static int last_leg(const RtSystem *s, double px, double py, double hy, double lam, int obs, double p[3], double d[3],
                    double *opl, double *nfin)
{
    RtRay r;
    double zl = rt_z_of(s, s->n - 1);
    if (!trace(s, px, py, hy, lam, zl, obs, &r, NULL)) return 0;
    /* trace terminó en el plano z = zl; para el último tramo alcanza: la recta es la misma */
    p[0] = r.x; p[1] = r.y; p[2] = r.z;
    d[0] = r.l; d[1] = r.m; d[2] = r.n;
    *opl = r.opl;
    double nafter[RT_MAXS];
    indices(s, lam, nafter);
    *nfin = s->n ? nafter[s->n - 1] : 1;
    return 1;
}

int rt_paraxial(const RtSystem *s, double lam, RtParax *P)
{
    memset(P, 0, sizeof *P);
    double p[3], d[3], opl, nf;
    double e = 1e-4;
    if (!last_leg(s, 0, e, 0, lam, 0, p, d, &opl, &nf) || fabs(d[1]) < 1e-15) return 0;
    double tz = -p[1] / d[1];
    P->focus_z = p[2] + tz * d[2];
    P->efl = e * s->aperture / 2 / fabs(d[1]);
    P->f_number = P->efl / s->aperture;
    P->bfl = fabs(P->focus_z - rt_z_of(s, s->n - 1));
    /* la pupila de salida: donde el rayo principal de un campo chiquito corta el eje */
    RtSystem t = *s;
    t.field_deg = 1e-3;
    if (last_leg(&t, 0, 0, 1, lam, 0, p, d, &opl, &nf) && fabs(d[1]) > 1e-15) P->xp_z = p[2] - p[1] / d[1] * d[2];
    else P->xp_z = rt_z_of(s, s->n - 1);
    return 1;
}

/* ---------- Zernike de Noll ---------- */

static void noll_nm(int j, int *n, int *m)
{
    int nn = 0;
    while ((nn + 1) * (nn + 2) / 2 < j) nn++;
    int k = j - nn * (nn + 1) / 2 - 1;            /* 0 … nn */
    int mm = nn % 2 == 0 ? 2 * ((k + 1) / 2) : 2 * (k / 2) + 1;
    *n = nn;
    *m = mm;
}

static double fact(int k) { double f = 1; for (int i = 2; i <= k; i++) f *= i; return f; }

double rt_zernike(int j, double rho, double th)
{
    int n, m;
    noll_nm(j, &n, &m);
    double R = 0;
    for (int k = 0; k <= (n - m) / 2; k++)
        R += ((k % 2) ? -1 : 1) * fact(n - k) / (fact(k) * fact((n + m) / 2 - k) * fact((n - m) / 2 - k)) * pow(rho, n - 2 * k);
    if (m == 0) return sqrt(n + 1.0) * R;
    double a = sqrt(2.0 * (n + 1)) * R;
    return (j % 2 == 0) ? a * cos(m * th) : a * sin(m * th);
}

/* resuelve A x = b (simétrica definida positiva) por Cholesky; A se destruye */
static int chol_solve(double *A, double *b, int n)
{
    for (int i = 0; i < n; i++) {
        for (int j = 0; j <= i; j++) {
            double s = A[i * n + j];
            for (int k = 0; k < j; k++) s -= A[i * n + k] * A[j * n + k];
            if (i == j) { if (s <= 0) return 0; A[i * n + i] = sqrt(s); }
            else A[i * n + j] = s / A[j * n + j];
        }
    }
    for (int i = 0; i < n; i++) {
        double s = b[i];
        for (int k = 0; k < i; k++) s -= A[i * n + k] * b[k];
        b[i] = s / A[i * n + i];
    }
    for (int i = n - 1; i >= 0; i--) {
        double s = b[i];
        for (int k = i + 1; k < n; k++) s -= A[k * n + i] * b[k];
        b[i] = s / A[i * n + i];
    }
    return 1;
}

/* ---------- el frente de onda ---------- */

typedef struct {
    double cx, cy, cz, R, ex, ey, ez, opl0, lam_mm;
    int ok;
} Ref;

static double opd_ray(const RtSystem *s, const Ref *rf, double px, double py, double hy, double lam, int *ok)
{
    double p[3], d[3], opl, nf;
    *ok = 0;
    if (!last_leg(s, px, py, hy, lam, 1, p, d, &opl, &nf)) return 0;
    /* la intersección con la esfera de referencia; la raíz más cerca de la pupila de salida */
    double w[3] = { p[0] - rf->cx, p[1] - rf->cy, p[2] - rf->cz };
    double B = 2 * (w[0] * d[0] + w[1] * d[1] + w[2] * d[2]), C = w[0] * w[0] + w[1] * w[1] + w[2] * w[2] - rf->R * rf->R;
    double D = B * B - 4 * C;
    if (D < 0) return 0;
    double s1 = (-B - sqrt(D)) / 2, s2 = (-B + sqrt(D)) / 2, best = 0, bd = 1e300;
    double ss[2] = { s1, s2 };
    for (int k = 0; k < 2; k++) {
        double q[3] = { p[0] + ss[k] * d[0] - rf->ex, p[1] + ss[k] * d[1] - rf->ey, p[2] + ss[k] * d[2] - rf->ez };
        double dd = q[0] * q[0] + q[1] * q[1] + q[2] * q[2];
        if (dd < bd) { bd = dd; best = ss[k]; }
    }
    *ok = 1;
    /* adelantado = camino más corto: W > 0 */
    return (rf->opl0 - (opl + nf * best)) / rf->lam_mm;
}

static int make_ref(const RtSystem *s, double hy, double lam, double zimg, double xp_z, Ref *rf)
{
    memset(rf, 0, sizeof *rf);
    double p[3], d[3], opl, nf;
    if (!last_leg(s, 0, 0, hy, lam, 0, p, d, &opl, &nf) || fabs(d[2]) < 1e-12) return 0;
    double ti = (zimg - p[2]) / d[2], tx = (xp_z - p[2]) / d[2];
    rf->cx = p[0] + ti * d[0]; rf->cy = p[1] + ti * d[1]; rf->cz = zimg;
    rf->ex = p[0] + tx * d[0]; rf->ey = p[1] + tx * d[1]; rf->ez = xp_z;
    double q[3] = { rf->ex - rf->cx, rf->ey - rf->cy, rf->ez - rf->cz };
    rf->R = sqrt(q[0] * q[0] + q[1] * q[1] + q[2] * q[2]);
    rf->opl0 = opl + nf * tx;      /* el principal llega a la esfera en la pupila de salida */
    rf->lam_mm = lam * 1e-3;
    rf->ok = rf->R > 1e-9;
    return rf->ok;
}

#define WGRID 40

static int wave_fit(const RtSystem *s, double hy, double lam, double zimg, int grid, RtWave *w, int nmap, float *map)
{
    memset(w, 0, sizeof *w);
    RtParax P;
    if (!rt_paraxial(s, lam, &P)) return 0;
    Ref rf;
    if (!make_ref(s, hy, lam, zimg, P.xp_z, &rf)) return 0;
    int N = grid, np = 0, cap = N * N;
    double *X = malloc(sizeof(double) * cap * 3);
    if (!X) return 0;
    for (int j = 0; j < N; j++)
        for (int i = 0; i < N; i++) {
            double px = (2 * (i + 0.5) / N - 1), py = (2 * (j + 0.5) / N - 1);
            int ok;
            double v = opd_ray(s, &rf, px, py, hy, lam, &ok);
            if (!ok) continue;
            X[3 * np] = px; X[3 * np + 1] = py; X[3 * np + 2] = v;
            np++;
        }
    if (np < 60) { free(X); return 0; }
    /* mínimos cuadrados con Z1 … Z37 */
    double A[RT_NZ * RT_NZ], b[RT_NZ], zz[RT_NZ];
    memset(A, 0, sizeof A);
    memset(b, 0, sizeof b);
    for (int q = 0; q < np; q++) {
        double rho = hypot(X[3 * q], X[3 * q + 1]), th = atan2(X[3 * q + 1], X[3 * q]);
        for (int k = 0; k < RT_NZ; k++) zz[k] = rt_zernike(k + 1, rho, th);
        for (int a = 0; a < RT_NZ; a++) {
            b[a] += zz[a] * X[3 * q + 2];
            for (int c = 0; c <= a; c++) A[a * RT_NZ + c] += zz[a] * zz[c];
        }
    }
    for (int a = 0; a < RT_NZ; a++) for (int c = a + 1; c < RT_NZ; c++) A[a * RT_NZ + c] = A[c * RT_NZ + a];
    if (!chol_solve(A, b, RT_NZ)) { free(X); return 0; }
    for (int k = 0; k < RT_NZ; k++) w->z[k + 1] = b[k];
    /* RMS, P-V y Strehl sin pistón ni inclinaciones */
    double s1 = 0, s2 = 0, mn = 1e300, mx = -1e300, re = 0, im = 0;
    for (int q = 0; q < np; q++) {
        double rho = hypot(X[3 * q], X[3 * q + 1]), th = atan2(X[3 * q + 1], X[3 * q]);
        double v = X[3 * q + 2] - b[0] * rt_zernike(1, rho, th) - b[1] * rt_zernike(2, rho, th) - b[2] * rt_zernike(3, rho, th);
        X[3 * q + 2] = v;
        s1 += v; s2 += v * v;
        if (v < mn) mn = v;
        if (v > mx) mx = v;
        re += cos(2 * M_PI * v); im += sin(2 * M_PI * v);
    }
    double mean = s1 / np;
    w->rms = sqrt(fmax(0, s2 / np - mean * mean));
    w->pv = mx - mn;
    w->strehl = (re * re + im * im) / ((double)np * np);
    w->cx = rf.cx; w->cy = rf.cy; w->cz = rf.cz;
    w->ok = 1;
    if (map && nmap > 0) {
        for (int j = 0; j < nmap; j++)
            for (int i = 0; i < nmap; i++) {
                double px = (2 * (i + 0.5) / nmap - 1), py = (2 * (j + 0.5) / nmap - 1);
                int ok;
                double v = opd_ray(s, &rf, px, py, hy, lam, &ok);
                if (!ok) { map[j * nmap + i] = NAN; continue; }
                double rho = hypot(px, py), th = atan2(py, px);
                map[j * nmap + i] = (float)(v - b[0] * rt_zernike(1, rho, th) - b[1] * rt_zernike(2, rho, th)
                                            - b[2] * rt_zernike(3, rho, th) - mean);
            }
    }
    free(X);
    return 1;
}

int rt_wavefront(const RtSystem *s, double hy, double lam, double zimg, RtWave *w)
{
    return wave_fit(s, hy, lam, zimg, WGRID, w, 0, NULL);
}

int rt_wave_map(const RtSystem *s, double hy, double lam, double zimg, int n, float *map)
{
    RtWave w;
    return wave_fit(s, hy, lam, zimg, WGRID, &w, n, map);
}

/* ---------- el foco ---------- */

static double focus_cost(const RtSystem *s, double z)
{
    double c = 0, ws = 0;
    for (int k = 0; k < s->nw; k++) {
        RtWave w;
        if (!wave_fit(s, 0, s->wl[k], z, 20, &w, 0, NULL)) return 1e9;
        /* el Strehl ponderado (un color muy desenfocado no tira del foco: su Strehl ya es casi 0) */
        c -= s->wt[k] * w.strehl;
        c += 1e-3 * s->wt[k] * w.rms * w.rms;    /* desempate cuando todo está muy fuera de foco (Strehl ≈ 0) */
        ws += s->wt[k];
    }
    return ws > 0 ? c / ws : 1e9;
}

double rt_focus_z(const RtSystem *s)
{
    if (s->focus == RT_FOCUS_FIXED) return rt_image_z(s) + s->focus_shift;
    RtParax P;
    if (!rt_paraxial(s, s->wl[0], &P)) return rt_image_z(s) + s->focus_shift;
    if (s->focus == RT_FOCUS_PARAXIAL) return P.focus_z + s->focus_shift;
    /* el mejor frente de onda: se recorre alrededor del foco paraxial y se afina por sección áurea */
    double la = fabs(rt_longitudinal(s, 1.0, s->wl[0], P.focus_z));
    if (!isfinite(la)) la = 0;
    for (int k = 1; k < s->nw; k++) {
        RtParax Q;
        if (rt_paraxial(s, s->wl[k], &Q)) la = fmax(la, fabs(Q.focus_z - P.focus_z));
    }
    double span = fmax(4 * la, 8 * s->wl[0] * 1e-3 * P.f_number * P.f_number) + 0.02;
    double bz = P.focus_z, bc = 1e300;
    for (int i = -20; i <= 20; i++) {
        double z = P.focus_z + span * i / 20.0, c = focus_cost(s, z);
        if (c < bc) { bc = c; bz = z; }
    }
    /* el pico del Strehl puede ser más angosto que el paso: también se prueban los focos paraxiales de cada color y,
     * en la principal, el medio entre el paraxial y el marginal */
    double depth = 4 * s->wl[0] * 1e-3 * P.f_number * P.f_number, cand[RT_MAXW + 1];
    int nc = 0;
    for (int k = 0; k < s->nw; k++) {
        RtParax Q;
        if (rt_paraxial(s, s->wl[k], &Q)) cand[nc++] = Q.focus_z;
    }
    double lm = rt_longitudinal(s, 1.0, s->wl[0], 0);
    if (isfinite(lm)) cand[nc++] = (P.focus_z + lm) / 2;
    int from_cand = 0;
    for (int k = 0; k < nc; k++) {
        double c = focus_cost(s, cand[k]);
        if (c < bc) { bc = c; bz = cand[k]; from_cand = 1; }
    }
    double half = from_cand ? fmin(span / 20, 2 * depth + 0.25 * la) : span / 20;
    double a = bz - half, b = bz + half, g = (sqrt(5.0) - 1) / 2;
    double x1 = b - g * (b - a), x2 = a + g * (b - a), f1 = focus_cost(s, x1), f2 = focus_cost(s, x2);
    for (int it = 0; it < 30; it++) {
        if (f1 < f2) { b = x2; x2 = x1; f2 = f1; x1 = b - g * (b - a); f1 = focus_cost(s, x1); }
        else { a = x1; x1 = x2; f1 = f2; x2 = a + g * (b - a); f2 = focus_cost(s, x2); }
    }
    return (a + b) / 2 + s->focus_shift;
}

/* ---------- puntos, longitudinal y abanicos ---------- */

int rt_spot(const RtSystem *s, double hy, double lam, double zimg, int rings, double *xy, int nmax, double cxy[2],
            double *rms, double *rgeo)
{
    RtRay c;
    cxy[0] = cxy[1] = 0;
    if (trace(s, 0, 0, hy, s->wl[0], zimg, 0, &c, NULL)) { cxy[0] = c.x; cxy[1] = c.y; }
    int n = 0;
    double s2 = 0, rg = 0;
    for (int r = 0; r <= rings; r++) {
        int m = r ? 6 * r : 1;
        for (int k = 0; k < m && n < nmax; k++) {
            double rho = (double)r / rings, th = 2 * M_PI * k / m + (r % 2 ? M_PI / m : 0);
            RtRay o;
            if (!trace(s, rho * cos(th), rho * sin(th), hy, lam, zimg, 1, &o, NULL)) continue;
            double dx = o.x - cxy[0], dy = o.y - cxy[1];
            xy[2 * n] = dx; xy[2 * n + 1] = dy;
            s2 += dx * dx + dy * dy;
            if (hypot(dx, dy) > rg) rg = hypot(dx, dy);
            n++;
        }
    }
    if (rms) *rms = n ? sqrt(s2 / n) : 0;
    if (rgeo) *rgeo = rg;
    return n;
}

double rt_longitudinal(const RtSystem *s, double h, double lam, double zref)
{
    double p[3], d[3], opl, nf;
    if (!last_leg(s, 0, h, 0, lam, 0, p, d, &opl, &nf) || fabs(d[1]) < 1e-15) return NAN;
    return p[2] - p[1] / d[1] * d[2] - zref;
}

int rt_fan(const RtSystem *s, double hy, double lam, double zimg, double p, double *ey, double *ex)
{
    RtRay c, a, b;
    *ey = *ex = NAN;
    if (!trace(s, 0, 0, hy, s->wl[0], zimg, 0, &c, NULL)) return 0;
    if (trace(s, 0, p, hy, lam, zimg, 0, &a, NULL)) *ey = a.y - c.y;
    if (trace(s, p, 0, hy, lam, zimg, 0, &b, NULL)) *ex = b.x - c.x;
    return 1;
}

int rt_summary(const RtSystem *s, RtSummary *u)
{
    memset(u, 0, sizeof *u);
    if (!rt_paraxial(s, s->wl[0], &u->par)) return 0;
    u->zimg = rt_focus_z(s);
    double sw = 0, ss = 0, fmin = 1e300, fmax = -1e300;
    int nsec = 0;
    for (int k = 0; k < s->nw; k++) {
        RtWave w;
        if (wave_fit(s, 0, s->wl[k], u->zimg, WGRID, &w, 0, NULL)) { u->strehl[k] = w.strehl; u->rms_w[k] = w.rms; }
        double xy[2 * 400], c[2];
        rt_spot(s, 0, s->wl[k], u->zimg, 8, xy, 400, c, &u->spot_rms[k], &u->spot_geo[k]);
        RtParax P;
        if (rt_paraxial(s, s->wl[k], &P)) u->focus_lam[k] = P.focus_z - u->par.focus_z;
        ss += s->wt[k] * u->strehl[k];
        sw += s->wt[k];
        double l = s->wl[k];
        if (fabs(l - TS_LINE_F) < 2e-3 || fabs(l - TS_LINE_e) < 2e-3 || fabs(l - TS_LINE_C) < 2e-3) {
            fmin = fmin < u->focus_lam[k] ? fmin : u->focus_lam[k];
            fmax = fmax > u->focus_lam[k] ? fmax : u->focus_lam[k];
            nsec++;
        }
    }
    u->strehl_poly = sw > 0 ? ss / sw : 0;
    u->sec_spectrum = nsec >= 2 ? fmax - fmin : 0;
    u->airy_um = 1.22 * s->wl[0] * u->par.f_number;
    return 1;
}

/* ---------- optimización ---------- */

static double *var_ptr_at(RtSystem *s, int surf, int what)
{
    RtSurf *f = &s->s[surf];
    switch (what) {
    case RT_V_R: return &f->r;
    case RT_V_K: return &f->k;
    case RT_V_A4: return &f->a[0];
    case RT_V_A6: return &f->a[1];
    default: return &f->t;
    }
}

static void var_set(RtSystem *s, const RtVar *v, double x)
{
    *var_ptr_at(s, v->surf, v->what) = x;
    if (v->tie >= 0) *var_ptr_at(s, v->tie, v->what) = x;
}

static double *var_ptr(RtSystem *s, const RtVar *v)
{
    RtSurf *f = &s->s[v->surf];
    switch (v->what) {
    case RT_V_R: return &f->r;
    case RT_V_K: return &f->k;
    case RT_V_A4: return &f->a[0];
    case RT_V_A6: return &f->a[1];
    default: return &f->t;
    }
}

static int residuals(const RtSystem *s, const RtGoal *g, int ng, double *r)
{
    RtParax P;
    if (!rt_paraxial(s, s->wl[0], &P)) return 0;
    for (int i = 0; i < ng; i++) {
        double v = 0;
        switch (g[i].what) {
        case RT_O_EFL: v = (P.efl - g[i].target) / g[i].target; break;
        case RT_O_BFL: v = (P.bfl - g[i].target) / fmax(1, fabs(g[i].target)); break;
        case RT_O_Z: {
            RtWave w;
            if (!wave_fit(s, 0, s->wl[0], P.focus_z, 24, &w, 0, NULL)) return 0;
            v = w.z[g[i].j] - g[i].target;
            break;
        }
        case RT_O_COMA: {
            RtWave w;
            if (!wave_fit(s, 1, s->wl[0], P.focus_z, 24, &w, 0, NULL)) return 0;
            v = w.z[7] - g[i].target;
            break;
        }
        case RT_O_CHROM: {
            RtParax a, b;
            if (!rt_paraxial(s, TS_LINE_F, &a) || !rt_paraxial(s, TS_LINE_C, &b)) return 0;
            /* en ondas de desenfoque: Δz / (8 N² λ) */
            v = (a.focus_z - b.focus_z) / (8 * P.f_number * P.f_number * s->wl[0] * 1e-3) - g[i].target;
            break;
        }
        }
        r[i] = v * g[i].weight;
    }
    return 1;
}

double rt_optimize(RtSystem *s, const RtVar *v, int nv, const RtGoal *g, int ng, int iters)
{
    double r[16], r2[16], J[16 * 16], lambda = 1e-3;
    if (nv > 16 || ng > 16) return -1;
    if (!residuals(s, g, ng, r)) return -1;
    double cost = 0;
    for (int i = 0; i < ng; i++) cost += r[i] * r[i];
    for (int it = 0; it < iters && cost > 1e-20; it++) {
        /* el jacobiano por diferencias */
        for (int j = 0; j < nv; j++) {
            double *x = var_ptr(s, &v[j]), x0 = *x, h = fmax(1e-7, 1e-6 * fabs(x0));
            if (v[j].what == RT_V_A4 || v[j].what == RT_V_A6) h = fmax(1e-16, 1e-4 * fabs(x0));
            if (v[j].what == RT_V_A4 && x0 == 0) h = 1e-12;
            if (v[j].what == RT_V_A6 && x0 == 0) h = 1e-17;
            var_set(s, &v[j], x0 + h);
            int ok = residuals(s, g, ng, r2);
            var_set(s, &v[j], x0);
            if (!ok) return cost;
            for (int i = 0; i < ng; i++) J[i * nv + j] = (r2[i] - r[i]) / h;
        }
        int better = 0;
        for (int tries = 0; tries < 12 && !better; tries++) {
            double A[16 * 16], b[16], scale[16];
            for (int a = 0; a < nv; a++) {
                double d = 0;
                for (int i = 0; i < ng; i++) d += J[i * nv + a] * J[i * nv + a];
                scale[a] = d > 0 ? d : 1;
            }
            for (int a = 0; a < nv; a++) {
                b[a] = 0;
                for (int i = 0; i < ng; i++) b[a] -= J[i * nv + a] * r[i];
                for (int c = 0; c < nv; c++) {
                    double sm = 0;
                    for (int i = 0; i < ng; i++) sm += J[i * nv + a] * J[i * nv + c];
                    A[a * nv + c] = sm + (a == c ? lambda * scale[a] : 0);
                }
            }
            if (!chol_solve(A, b, nv)) { lambda *= 10; continue; }
            double old[16];
            for (int j = 0; j < nv; j++) { old[j] = *var_ptr(s, &v[j]); var_set(s, &v[j], old[j] + b[j]); }
            double c2 = 1e300;
            if (residuals(s, g, ng, r2)) { c2 = 0; for (int i = 0; i < ng; i++) c2 += r2[i] * r2[i]; }
            if (c2 < cost) {
                cost = c2;
                memcpy(r, r2, sizeof(double) * ng);
                lambda = fmax(lambda / 5, 1e-9);
                better = 1;
            } else {
                for (int j = 0; j < nv; j++) var_set(s, &v[j], old[j]);
                lambda *= 8;
            }
        }
        if (!better) break;
    }
    return cost;
}
