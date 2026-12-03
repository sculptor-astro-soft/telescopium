/* Telescopium — una simulación (ver sim.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "sim.h"

#include <math.h>
#include <stdlib.h>
#include <string.h>

void sim_init(Sim *s)
{
    memset(s, 0, sizeof *s);
    ts_scope_init(&s->scope);
    ts_aberr_zero(&s->ab);
    s->lambda_nm = 550;
    s->defocus = 5;
    s->dp = 128;      /* la pupila: 128 píxeles alcanzan para una araña de 1 mm en 300 mm, con el antialias */
    s->nf = 1024;     /* en foco, 1/8 de λ/D por píxel */
    s->ns = 512;      /* fuera de foco, 1/4 de λ/D por píxel: hasta ±64 λ/D, figuras de hasta 12 ondas */
}

void sim_free(Sim *s)
{
    ts_pupil_free(&s->pup);
    free(s->focus); free(s->focus_perfect);
    free(s->intra); free(s->extra); free(s->intra_perfect); free(s->extra_perfect);
    s->focus = s->focus_perfect = s->intra = s->extra = s->intra_perfect = s->extra_perfect = NULL;
    s->ok = 0;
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

int sim_run(Sim *s)
{
    if (s->defocus > SIM_DEFOCUS_MAX) s->defocus = SIM_DEFOCUS_MAX;
    if (s->defocus < 0) s->defocus = -s->defocus;
    int same_pupil = s->ok && !memcmp(&s->done_scope, &s->scope, sizeof s->scope) && !memcmp(&s->done_ab, &s->ab, sizeof s->ab);
    int same_test = same_pupil && s->done_defocus == s->defocus;
    if (same_test) return 0;
    size_t nf2 = (size_t)s->nf * s->nf, ns2 = (size_t)s->ns * s->ns;
    if (alloc(&s->focus, nf2) || alloc(&s->focus_perfect, nf2) || alloc(&s->intra, ns2) || alloc(&s->extra, ns2) ||
        alloc(&s->intra_perfect, ns2) || alloc(&s->extra_perfect, ns2)) {
        sim_free(s);
        return -1;
    }
    s->ok = 0;
    if (!same_pupil) {
        ts_pupil_free(&s->pup);
        if (ts_pupil_make(&s->pup, &s->scope, &s->ab, s->dp) ||
            ts_psf(&s->pup, 0, 0, s->nf, s->focus) || ts_psf(&s->pup, 0, 1, s->nf, s->focus_perfect)) {
            sim_free(s);
            return -1;
        }
        s->strehl = ts_peak(s->focus, s->nf);
        s->marechal = ts_marechal(s->pup.rms);
        ts_mtf(s->focus, s->nf, s->dp, SIM_NMTF, s->mtf_x, s->mtf_y, s->mtf_avg);
        ts_mtf(s->focus_perfect, s->nf, s->dp, SIM_NMTF, NULL, NULL, s->mtf_perfect);
        ts_encircled(s->focus, s->nf, s->dp, SIM_EE_RMAX, SIM_NEE, s->ee);
        ts_encircled(s->focus_perfect, s->nf, s->dp, SIM_EE_RMAX, SIM_NEE, s->ee_perfect);
        s->ee50 = radius_at(s->ee, SIM_NEE, SIM_EE_RMAX, 0.5);
        s->ee80 = radius_at(s->ee, SIM_NEE, SIM_EE_RMAX, 0.8);
    }
    if (ts_psf(&s->pup, -s->defocus, 0, s->ns, s->intra) || ts_psf(&s->pup, s->defocus, 0, s->ns, s->extra) ||
        ts_psf(&s->pup, -s->defocus, 1, s->ns, s->intra_perfect) || ts_psf(&s->pup, s->defocus, 1, s->ns, s->extra_perfect)) {
        sim_free(s);
        return -1;
    }
    s->done_scope = s->scope;
    s->done_ab = s->ab;
    s->done_defocus = s->defocus;
    s->ok = 1;
    return 0;
}

double sim_fratio(const Sim *s) { return s->scope.aperture > 0 ? s->scope.focal / s->scope.aperture : 0; }
double sim_lambda_d(const Sim *s) { return ts_lambda_d_arcsec(s->lambda_nm, s->scope.aperture); }
double sim_focus_shift(const Sim *s) { return ts_focus_shift_mm(s->defocus, sim_fratio(s), s->lambda_nm); }
double sim_px_focus(const Sim *s) { return (double)s->dp / s->nf; }
double sim_px_startest(const Sim *s) { return (double)s->dp / s->ns; }
