/* Telescopium — la óptica del telescopio (ver optics.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "optics.h"
#include "fft.h"
#include "gettext.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif

const char *const TS_TYPE_KEYS[TS_NTYPES] = { "achromat", "apochromat", "newtonian", "cassegrain", "ritchey-chretien",
                                              "sct", "maksutov", "other" };
const char *const TS_TYPE_NAMES[TS_NTYPES] = { N_("Refractor acromático"), N_("Refractor apocromático"),
                                               N_("Newtoniano"), N_("Cassegrain clásico"), N_("Ritchey-Chrétien"),
                                               N_("Schmidt-Cassegrain"), N_("Maksutov-Cassegrain"), N_("Otro") };
const char *const TS_AB_KEYS[TS_AB_N] = { "defocus", "spherical", "spherical2", "spherical3", "astigmatism", "coma", "trefoil",
                                          "turned-edge" };
const char *const TS_AB_NAMES[TS_AB_N] = { N_("Desenfoque"), N_("Esférica"), N_("Zonas (esférica 2.ª)"), N_("Esférica 3.ª"),
                                           N_("Astigmatismo"), N_("Coma"), N_("Trébol"), N_("Borde caído") };
const int TS_AB_HAS_ANGLE[TS_AB_N] = { 0, 0, 0, 0, 1, 1, 1, 0 };

const char *const TS_SPEC_KEYS[TS_SPEC_N] = { "mono", "visual", "rgb" };
const char *const TS_EXP_KEYS[TS_EXP_N] = { "short", "long", "stacked" };
const char *const TS_OBJ_KEYS[TS_OBJ_N] = { "star", "double" };

void ts_cond_default(TsCond *c)
{
    memset(c, 0, sizeof *c);
    c->exposure = TS_EXP_SHORT;
    c->seed = 1;
    c->sep = 2;
    c->dmag = 1;
    c->pa = 45;
}

void ts_scope_init(TsScope *s)
{
    memset(s, 0, sizeof *s);
    s->type = TS_ACHRO;
    s->aperture = 80;
    s->focal = 1200;
    s->glass = 4;
    s->transmit = 0.995;
    s->reflect = 0.89;
}

void ts_scope_type_defaults(TsScope *s, int type)
{
    /* obstrucción (fracción del diámetro), brazos, grosor en mm: valores típicos de cada diseño */
    static const double OBS[TS_NTYPES] = { 0, 0, 0.25, 0.33, 0.40, 0.34, 0.30, 0 };
    static const int VANES[TS_NTYPES] = { 0, 0, 4, 4, 4, 0, 0, 0 };
    static const double VMM[TS_NTYPES] = { 0, 0, 1.5, 1.5, 2.0, 0, 0, 0 };
    if (type < 0 || type >= TS_NTYPES) type = TS_OTHER;
    s->type = type;
    s->obstruction = OBS[type];
    s->vanes = VANES[type];
    s->vane_mm = VMM[type];
    s->vane_angle = 0;
    /* espejos y superficies vidrio-aire: el doblete de un acromático (4), el triplete de un apocromático (6), la placa
     * de un Schmidt-Cassegrain y el menisco de un Maksutov (2); los reflectores, dos espejos */
    static const int MIR[TS_NTYPES] = { 0, 0, 2, 2, 2, 2, 2, 0 };
    static const int GL[TS_NTYPES] = { 4, 6, 0, 0, 0, 2, 2, 4 };
    static const double REF[TS_NTYPES] = { 0.89, 0.89, 0.89, 0.89, 0.94, 0.89, 0.89, 0.89 };
    s->mirrors = MIR[type];
    s->glass = GL[type];
    s->reflect = REF[type];
    s->transmit = 0.995;   /* totalmente multicapa, lo común hoy */
}

void ts_aberr_zero(TsAberr *a)
{
    memset(a, 0, sizeof *a);
    a->tde_start = 0.85;
    a->zone_r = 0.7;
    a->zone_w = 0.06;
    a->rough_scale = 0.08;
    a->rough_seed = 1;
    a->tube_angle = 90;
}

int ts_aberr_has_surface(const TsAberr *a)
{
    return a->zone_h != 0 || a->rough_rms > 0 || a->tube_pv != 0;
}

void ts_rng_seed(TsRng *r, unsigned long long seed)
{
    r->s = seed * 0x9E3779B97F4A7C15ull + 0x2545F4914F6CDD1Dull;
    if (!r->s) r->s = 1;
}

double ts_rng_uniform(TsRng *r)
{
    r->s ^= r->s >> 12;
    r->s ^= r->s << 25;
    r->s ^= r->s >> 27;
    unsigned long long v = r->s * 0x2545F4914F6CDD1Dull;
    return ((v >> 11) + 0.5) / 9007199254740992.0;
}

double ts_rng_gauss(TsRng *r)
{
    double u = ts_rng_uniform(r), v = ts_rng_uniform(r);
    return sqrt(-2 * log(u)) * cos(2 * M_PI * v);
}

/* ---------- los términos ---------- */

/* El borde caído: −((ρ−ρ0)/(1−ρ0))² más allá de ρ0, normalizado a media cero y RMS 1 sobre el disco. Los momentos se
 * calculan una vez por ρ0 (integración radial con el peso 2ρ). */
static double tde_raw(double rho, double r0)
{
    if (rho <= r0) return 0;
    double t = (rho - r0) / (1 - r0);
    return -t * t;
}

static void tde_moments(double r0, double *mean, double *sd)
{
    static double last_r0 = -1, last_mean, last_sd;
    if (r0 == last_r0) { *mean = last_mean; *sd = last_sd; return; }
    const int N = 4000;
    double m1 = 0, m2 = 0;
    for (int i = 0; i < N; i++) {
        double r = (i + 0.5) / N, g = tde_raw(r, r0), w = 2 * r / N;
        m1 += g * w;
        m2 += g * g * w;
    }
    double var = m2 - m1 * m1;
    last_r0 = r0;
    last_mean = m1;
    last_sd = var > 0 ? sqrt(var) : 1;
    *mean = last_mean;
    *sd = last_sd;
}

double ts_term(int k, double rho, double theta, double angle_deg, double tde_start)
{
    double r2 = rho * rho, t = theta - angle_deg * M_PI / 180;
    switch (k) {
    case TS_AB_DEFOCUS:    return sqrt(3.0) * (2 * r2 - 1);
    case TS_AB_SPHERICAL:  return sqrt(5.0) * (6 * r2 * r2 - 6 * r2 + 1);
    case TS_AB_SPHERICAL2: return sqrt(7.0) * (20 * r2 * r2 * r2 - 30 * r2 * r2 + 12 * r2 - 1);
    case TS_AB_SPHERICAL3: { double r4 = r2 * r2; return 3.0 * (70 * r4 * r4 - 140 * r4 * r2 + 90 * r4 - 20 * r2 + 1); }
    case TS_AB_ASTIG:      return sqrt(6.0) * r2 * cos(2 * t);
    case TS_AB_COMA:       return sqrt(8.0) * (3 * r2 * rho - 2 * rho) * cos(t);
    case TS_AB_TREFOIL:    return sqrt(8.0) * r2 * rho * cos(3 * t);
    case TS_AB_TDE: {
        double r0 = tde_start > 0.3 && tde_start < 0.99 ? tde_start : 0.85, m, s;
        tde_moments(r0, &m, &s);
        return (tde_raw(rho, r0) - m) / s;
    }
    default: return 0;
    }
}

double ts_term_pv(int k, double tde_start)
{
    /* Sobre una grilla polar fina: los términos con ángulo se miran en todas las direcciones. */
    double lo = 1e300, hi = -1e300;
    for (int i = 0; i <= 400; i++) {
        double r = i / 400.0;
        int na = TS_AB_HAS_ANGLE[k] ? 72 : 1;
        for (int j = 0; j < na; j++) {
            double v = ts_term(k, r, 2 * M_PI * j / na, 0, tde_start);
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
    }
    return hi - lo;
}

/* ---------- la pupila ---------- */

/* Quita a e (dp×dp) el pistón y la inclinación que mejor ajustan sobre la pupila (pesos am). */
void ts_remove_tilt(float *e, const float *am, int dp)
{
    double h = dp / 2.0, S[3][3] = { { 0 } }, b[3] = { 0 };
    for (int j = 0; j < dp; j++)
        for (int i = 0; i < dp; i++) {
            double w = am[j * dp + i];
            if (w <= 0) continue;
            double f[3] = { 1, (i + 0.5 - h) / h, (j + 0.5 - h) / h };
            for (int p = 0; p < 3; p++) {
                b[p] += w * f[p] * e[j * dp + i];
                for (int q = 0; q < 3; q++) S[p][q] += w * f[p] * f[q];
            }
        }
    /* 3×3 por Cramer */
    double d = S[0][0] * (S[1][1] * S[2][2] - S[1][2] * S[2][1]) - S[0][1] * (S[1][0] * S[2][2] - S[1][2] * S[2][0]) +
               S[0][2] * (S[1][0] * S[2][1] - S[1][1] * S[2][0]);
    if (fabs(d) < 1e-12) return;
    double c[3];
    for (int k = 0; k < 3; k++) {
        double M[3][3];
        memcpy(M, S, sizeof M);
        for (int p = 0; p < 3; p++) M[p][k] = b[p];
        c[k] = (M[0][0] * (M[1][1] * M[2][2] - M[1][2] * M[2][1]) - M[0][1] * (M[1][0] * M[2][2] - M[1][2] * M[2][0]) +
                M[0][2] * (M[1][0] * M[2][1] - M[1][1] * M[2][0])) / d;
    }
    for (int j = 0; j < dp; j++)
        for (int i = 0; i < dp; i++)
            e[j * dp + i] -= (float)(c[0] + c[1] * (i + 0.5 - h) / h + c[2] * (j + 0.5 - h) / h);
}

/* La rugosidad: ruido blanco suavizado con una gaussiana de ancho scale·dp píxeles (en frecuencia, sobre una grilla
 * periódica del doble de la pupila para que los bordes no se toquen), sin pistón ni inclinación, con RMS rms. */
static int roughness(float *e, const float *am, int dp, double rms, double scale, int seed)
{
    int n = 1;
    while (n < 2 * dp) n <<= 1;
    float *d = calloc((size_t)2 * n * n, sizeof(float));
    if (!d) return -1;
    TsRng rg;
    ts_rng_seed(&rg, (unsigned long long)seed + 77);
    for (size_t k = 0; k < (size_t)n * n; k++) d[2 * k] = (float)ts_rng_gauss(&rg);
    if (pm_fft2d(d, n, n, 0)) { free(d); return -1; }
    double sg = scale * dp / 2;             /* desvío de la gaussiana, píxeles */
    if (sg < 0.5) sg = 0.5;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            double fx = (x <= n / 2 ? x : x - n) / (double)n, fy = (y <= n / 2 ? y : y - n) / (double)n;
            double g = exp(-2 * M_PI * M_PI * sg * sg * (fx * fx + fy * fy));
            size_t k = 2 * ((size_t)y * n + x);
            d[k] *= (float)g;
            d[k + 1] *= (float)g;
        }
    if (pm_fft2d(d, n, n, 1)) { free(d); return -1; }
    for (int j = 0; j < dp; j++)
        for (int i = 0; i < dp; i++) e[j * dp + i] = d[2 * ((size_t)j * n + i)];
    free(d);
    ts_remove_tilt(e, am, dp);
    double s2 = 0, sw = 0;
    for (int k = 0; k < dp * dp; k++) { s2 += am[k] * e[k] * e[k]; sw += am[k]; }
    double f = s2 > 0 ? rms / sqrt(s2 / sw) : 0;
    for (int k = 0; k < dp * dp; k++) e[k] *= (float)f;
    return 0;
}

/* La zona y las corrientes del tubo (ver TsAberr), en ondas, sin pistón ni inclinación. ρ y θ como en la pupila. */
static void zone_tube(float *e, const float *am, int dp, const TsAberr *a)
{
    double h = dp / 2.0, ta = a->tube_angle * M_PI / 180, w = a->zone_w > 0.005 ? a->zone_w : 0.005;
    for (int j = 0; j < dp; j++)
        for (int i = 0; i < dp; i++) {
            double x = (i + 0.5 - h) / h, y = (j + 0.5 - h) / h, rho = sqrt(x * x + y * y), th = atan2(y, -x), v = 0;
            if (rho > 1) rho = 1;
            if (a->zone_h != 0) {
                double t = (rho - a->zone_r) / w;
                v += a->zone_h * exp(-t * t);
            }
            if (a->tube_pv != 0) {
                /* una lámina de aire tibio contra la pared: el frente se adelanta cerca del borde de ese lado */
                double u = rho * cos(th - ta), t = (1 - u) / 0.32;
                v += a->tube_pv * exp(-t * t);
            }
            e[j * dp + i] = (float)v;
        }
    ts_remove_tilt(e, am, dp);
}

/* ¿El punto (x, y) de la pupila (radio 1) deja pasar la luz? */
static int clear(const TsScope *s, double x, double y)
{
    double r2 = x * x + y * y;
    if (r2 > 1) return 0;
    double e = s->obstruction;
    if (e > 0 && r2 < e * e) return 0;
    if (s->vanes > 0 && s->vane_mm > 0 && s->aperture > 0) {
        double hw = s->vane_mm / s->aperture;            /* medio grosor, en radios: (mm/2)/(D/2) */
        for (int k = 0; k < s->vanes; k++) {
            double step = s->vanes == 2 ? 180 : 360.0 / s->vanes;
            double a = (s->vane_angle + k * step) * M_PI / 180, ux = cos(a), uy = sin(a);
            double along = x * ux + y * uy, across = fabs(-x * uy + y * ux);
            if (along > 0 && across < hw) return 0;
        }
    }
    return 1;
}

void ts_pupil_free(TsPupil *p)
{
    free(p->amp);
    free(p->wave);
    memset(p, 0, sizeof *p);
}

int ts_pupil_make(TsPupil *p, const TsScope *s, const TsAberr *a, int dp)
{
    memset(p, 0, sizeof *p);
    p->dp = dp;
    p->amp = malloc(sizeof(float) * (size_t)dp * dp);
    p->wave = malloc(sizeof(float) * (size_t)dp * dp);
    if (!p->amp || !p->wave) { ts_pupil_free(p); return -1; }
    const int SS = 4;                     /* 4×4 submuestras por píxel: el borde, la obstrucción y la araña */
    double h = dp / 2.0, sw = 0, sum = 0;
    for (int j = 0; j < dp; j++)
        for (int i = 0; i < dp; i++) {
            double x = (i + 0.5 - h) / h, y = (j + 0.5 - h) / h;
            int in = 0;
            for (int v = 0; v < SS; v++)
                for (int u = 0; u < SS; u++)
                    in += clear(s, x + ((u + 0.5) / SS - 0.5) / h, y + ((v + 0.5) / SS - 0.5) / h);
            float am = (float)in / (SS * SS);
            /* θ como en la imagen intrafocal con y hacia arriba (Roddier Test, DFTFringe, Zygo); esta malla, con la fase
             * exp(+2πiW) y las filas hacia abajo, está orientada como la extrafocal: el dibujo la gira 180° */
            double rho = sqrt(x * x + y * y), th = atan2(y, -x), w = 0;
            if (am > 0) {
                if (rho > 1) rho = 1;     /* un píxel del borde, parcialmente adentro */
                for (int k = 0; k < TS_AB_N; k++)
                    if (a && a->c[k] != 0) w += a->c[k] * ts_term(k, rho, th, a->angle[k], a->tde_start);
            }
            p->amp[j * dp + i] = am;
            p->wave[j * dp + i] = (float)w;
            sum += am;
            sw += am * w;
        }
    p->sum = sum;
    if (a && ts_aberr_has_surface(a)) {
        float *e = malloc(sizeof(float) * (size_t)dp * dp);
        if (!e) { ts_pupil_free(p); return -1; }
        if (a->zone_h != 0 || a->tube_pv != 0) {
            zone_tube(e, p->amp, dp, a);
            for (int k = 0; k < dp * dp; k++) { p->wave[k] += e[k]; sw += p->amp[k] * e[k]; }
        }
        if (a->rough_rms > 0) {
            if (roughness(e, p->amp, dp, a->rough_rms, a->rough_scale, a->rough_seed)) { free(e); ts_pupil_free(p); return -1; }
            for (int k = 0; k < dp * dp; k++) { p->wave[k] += e[k]; sw += p->amp[k] * e[k]; }
        }
        free(e);
    }
    double mean = sum > 0 ? sw / sum : 0, s2 = 0, lo = 1e300, hi = -1e300;
    for (int k = 0; k < dp * dp; k++) {
        if (p->amp[k] <= 0) { p->wave[k] = 0; continue; }
        p->wave[k] -= (float)mean;
        s2 += p->amp[k] * p->wave[k] * p->wave[k];
        if (p->amp[k] >= 0.5) {
            if (p->wave[k] < lo) lo = p->wave[k];
            if (p->wave[k] > hi) hi = p->wave[k];
        }
    }
    p->rms = sum > 0 ? sqrt(s2 / sum) : 0;
    p->pv = hi > lo ? hi - lo : 0;
    return 0;
}

double ts_marechal(double rms)
{
    double x = 2 * M_PI * rms;
    return exp(-x * x);
}

/* ---------- la imagen de la estrella ---------- */

int ts_psf(const TsPupil *p, double w020, int perfect, int n, float *out)
{
    int dp = p->dp;
    if (n < 2 * dp || (n & (n - 1))) return -1;
    float *d = calloc((size_t)2 * n * n, sizeof(float));
    if (!d) return -1;
    double h = dp / 2.0;
    int o = n / 2 - dp / 2;
    for (int j = 0; j < dp; j++)
        for (int i = 0; i < dp; i++) {
            float am = p->amp[j * dp + i];
            if (am <= 0) continue;
            double x = (i + 0.5 - h) / h, y = (j + 0.5 - h) / h, r2 = x * x + y * y;
            double w = (perfect ? 0 : p->wave[j * dp + i]) + w020 * (r2 > 1 ? 1 : r2);
            double ph = 2 * M_PI * w;
            size_t k = 2 * ((size_t)(j + o) * n + (i + o));
            d[k] = (float)(am * cos(ph));
            d[k + 1] = (float)(am * sin(ph));
        }
    if (pm_fft2d(d, n, n, 0)) { free(d); return -1; }
    double norm = p->sum > 0 ? 1.0 / (p->sum * p->sum) : 1;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            size_t k = 2 * ((size_t)y * n + x);
            double v = ((double)d[k] * d[k] + (double)d[k + 1] * d[k + 1]) * norm;
            out[(size_t)((y + n / 2) % n) * n + (x + n / 2) % n] = (float)v;   /* el centro en (n/2, n/2) */
        }
    free(d);
    return 0;
}

double ts_peak(const float *img, int n)
{
    double m = 0;
    for (size_t k = 0; k < (size_t)n * n; k++) if (img[k] > m) m = img[k];
    return m;
}

/* ---------- MTF ---------- */

int ts_mtf(const float *psf, int n, int dp, int nf, double *mx, double *my, double *mavg)
{
    float *d = calloc((size_t)2 * n * n, sizeof(float));
    if (!d) return -1;
    for (size_t k = 0; k < (size_t)n * n; k++) d[2 * k] = psf[k];
    if (pm_fft2d(d, n, n, 0)) { free(d); return -1; }
    double dc = hypot(d[0], d[1]);
    if (dc <= 0) dc = 1;
#define MAG(x, y) (hypot(d[2 * ((size_t)(((y) + n) % n) * n + (((x) + n) % n))], \
                         d[2 * ((size_t)(((y) + n) % n) * n + (((x) + n) % n)) + 1]) / dc)
    /* La frecuencia de corte D/λ cae en el índice dp de la grilla de la OTF. Interpolación bilineal. */
    for (int i = 0; i < nf; i++) {
        double f = (double)i / (nf - 1) * dp;
        if (mx || my) {
            int k0 = (int)floor(f);
            double t = f - k0;
            if (mx) mx[i] = (1 - t) * MAG(k0, 0) + t * MAG(k0 + 1, 0);
            if (my) my[i] = (1 - t) * MAG(0, k0) + t * MAG(0, k0 + 1);
        }
        if (mavg) {
            double s = 0;
            const int NA = 64;
            for (int a = 0; a < NA; a++) {
                double ang = M_PI * a / NA, fx = f * cos(ang), fy = f * sin(ang);
                int x0 = (int)floor(fx), y0 = (int)floor(fy);
                double tx = fx - x0, ty = fy - y0;
                s += (1 - tx) * (1 - ty) * MAG(x0, y0) + tx * (1 - ty) * MAG(x0 + 1, y0) +
                     (1 - tx) * ty * MAG(x0, y0 + 1) + tx * ty * MAG(x0 + 1, y0 + 1);
            }
            mavg[i] = s / NA;
        }
    }
#undef MAG
    free(d);
    return 0;
}

double ts_mtf_clear(double nu)
{
    if (nu <= 0) return 1;
    if (nu >= 1) return 0;
    return 2 / M_PI * (acos(nu) - nu * sqrt(1 - nu * nu));
}

/* ---------- energía encerrada ---------- */

void ts_encircled(const float *psf, int n, int dp, double rmax, int nr, double *ee)
{
    double px = (double)dp / n;          /* λ/D por píxel */
    double tot = 0, cx = 0, cy = 0;
    for (int y = 0; y < n; y++)
        for (int x = 0; x < n; x++) {
            double v = psf[(size_t)y * n + x];
            tot += v; cx += v * x; cy += v * y;
        }
    if (tot <= 0) { for (int i = 0; i < nr; i++) ee[i] = 0; return; }
    cx /= tot; cy /= tot;
    /* Histograma radial fino, con cada píxel partido en 4×4 para que los radios chicos no salgan a escalones. */
    int nb = nr * 8;
    double *h = calloc((size_t)nb + 1, sizeof(double));
    if (!h) return;
    double rpx = rmax / px;
    int r0 = (int)ceil(rpx) + 2;
    for (int y = (int)cy - r0; y <= (int)cy + r0; y++)
        for (int x = (int)cx - r0; x <= (int)cx + r0; x++) {
            if (x < 0 || y < 0 || x >= n || y >= n) continue;
            double v = psf[(size_t)y * n + x] / 16;
            for (int b = 0; b < 4; b++)
                for (int a = 0; a < 4; a++) {
                    double r = hypot(x + (a + 0.5) / 4 - 0.5 - cx, y + (b + 0.5) / 4 - 0.5 - cy) / rpx;
                    int k = (int)(r * nb);
                    if (k < nb) h[k + 1] += v;
                }
        }
    for (int k = 1; k <= nb; k++) h[k] += h[k - 1];
    for (int i = 0; i < nr; i++) {
        double f = (double)i / (nr - 1) * nb;
        int k = (int)f;
        double t = f - k;
        ee[i] = (k >= nb ? h[nb] : (1 - t) * h[k] + t * h[k + 1]) / tot;
    }
    free(h);
}

/* ---------- escalas ---------- */

double ts_lambda_d_arcsec(double lambda_nm, double aperture_mm)
{
    return aperture_mm > 0 ? 206264.806 * lambda_nm * 1e-6 / aperture_mm : 0;
}

double ts_focus_shift_mm(double w020, double fratio, double lambda_nm)
{
    return 8 * fratio * fratio * lambda_nm * 1e-6 * w020;
}

double ts_plate_scale(double pixel_um, double focal_mm)
{
    return focal_mm > 0 ? 206.264806 * pixel_um / focal_mm : 0;
}

double ts_nyquist_fratio(double pixel_um, double lambda_nm)
{
    return lambda_nm > 0 ? 2 * pixel_um * 1000 / lambda_nm : 0;
}
