/* Telescopium — la ficha de un instrumento (ver sheet.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "sheet.h"
#include "gettext.h"

#include <math.h>
#include <string.h>

#ifndef M_PI
#define M_PI 3.14159265358979323846
#endif
#define RAD2AS 206264.806

const TsPlanetRef TS_PLANETS[SH_NPLAN] = {
    { N_("Luna"), 3474.8, 1870 }, { N_("Mercurio"), 4879, 8 }, { N_("Venus"), 12104, 25 }, { N_("Marte"), 6779, 20 },
    { N_("Júpiter"), 139820, 45 }, { N_("Saturno"), 116460, 19 }, { N_("Urano"), 50724, 3.7 }, { N_("Neptuno"), 49244, 2.3 },
};

void ts_sheet_in_default(TsSheetIn *in)
{
    memset(in, 0, sizeof *in);
    in->lambda_nm = 550;
    in->nelm = 6.0;
    in->eye_pupil = 7;
    in->diagonal = 1;
    in->diag_reflect = 0.96;
    in->sqm = 20.5;
    in->seeing = 2.5;
    in->qe = 0.6;
    in->read_noise = 2.5;
    in->dark = 0.02;
    in->pixel_um = 3.75;
    in->exp_s[0] = 1;
    in->exp_s[1] = 30;
    in->exp_s[2] = 300;
    in->snr = 5;
    in->band_A = 1500;
    in->eyepiece_afov = 52;
}

double ts_airy_annular(double v, double eps)
{
    double a = v < 1e-9 ? 1 : 2 * j1(v) / v;
    double ev = eps * v, b = ev < 1e-9 ? 1 : 2 * j1(ev) / ev;
    double u = a - eps * eps * b;
    return u * u;
}

/* el área común de dos círculos de radios a y b con los centros a distancia d */
static double lens_area(double a, double b, double d)
{
    if (a <= 0 || b <= 0) return 0;
    if (d >= a + b) return 0;
    if (d <= fabs(a - b)) { double m = a < b ? a : b; return M_PI * m * m; }
    double x = (d * d + a * a - b * b) / (2 * d * a), y = (d * d + b * b - a * a) / (2 * d * b);
    x = x > 1 ? 1 : x < -1 ? -1 : x;
    y = y > 1 ? 1 : y < -1 ? -1 : y;
    double k = (-d + a + b) * (d + a - b) * (d - a + b) * (d + a + b);
    return a * a * acos(x) + b * b * acos(y) - 0.5 * sqrt(k > 0 ? k : 0);
}

/* La MTF es el área común de la pupila y la pupila corrida 2νR, sobre el área de la pupila (anillo de radios 1 y ε). */
double ts_mtf_annular(double nu, double eps)
{
    double d = 2 * nu;
    double A = lens_area(1, 1, d) - lens_area(1, eps, d) - lens_area(eps, 1, d) + lens_area(eps, eps, d);
    return A / (M_PI * (1 - eps * eps));
}

void ts_sheet_compute(const TsScope *s, const TsSheetIn *in, TsSheet *o)
{
    memset(o, 0, sizeof *o);
    double D = s->aperture, F = s->focal, eps = s->obstruction;
    double lam = (in->lambda_nm > 0 ? in->lambda_nm : 550) * 1e-9;
    o->lam = lam;
    o->N = D > 0 ? F / D : 0;
    double R = D / 2;
    o->area_cm2 = M_PI * R * R / 100;
    o->obs_area = eps * eps;
    o->spider_area = s->vanes > 0 && D > 0 ? s->vanes * s->vane_mm * (R - eps * R) / (M_PI * R * R) : 0;
    o->clear = 1 - o->obs_area - o->spider_area;
    if (o->clear < 0.01) o->clear = 0.01;
    double refl = s->reflect > 0 ? s->reflect : 0.89, tr = s->transmit > 0 ? s->transmit : 0.99;
    o->T = pow(refl, s->mirrors) * pow(tr, s->glass);
    /* el diagonal: en los refractores y los catadióptricos (en un newtoniano el ocular va al costado) */
    int uses_diag = in->diagonal && s->type != TS_NEWTON;
    o->T_vis = o->T * (uses_diag ? (in->diag_reflect > 0 ? in->diag_reflect : 0.96) : 1);
    o->D_eq = D * sqrt(o->clear * o->T);
    double pupil = in->eye_pupil > 0 ? in->eye_pupil : 7;
    /* el ojo junta luz por una pupila de 7 mm; si la abertura es más chica que la pupila, igual */
    o->gain = (D / pupil) * (D / pupil) * o->clear * o->T_vis;
    o->gain_mag = 2.5 * log10(o->gain > 1e-9 ? o->gain : 1e-9);

    /* resolución (a la longitud de onda; Dawes es empírico, para estrellas blancas iguales de 6.ª magnitud) */
    double lod = D > 0 ? lam / (D * 1e-3) * RAD2AS : 0;
    o->rayleigh = 1.22 * lod;
    o->dawes = D > 0 ? 116.0 / D : 0;
    o->sparrow = 0.947 * lod;
    /* la figura de difracción con la obstrucción: el primer cero, la energía adentro y el primer anillo */
    double v = 0.001, prev = ts_airy_annular(0, eps), dv = 0.001, ee = 0;
    double total = 2 * (1 - eps * eps);
    while (v < 20) {
        double I = ts_airy_annular(v, eps);
        ee += 0.5 * (I * v + prev * (v - dv)) * dv;
        if (I > prev && v > 1) break;          /* pasó el mínimo */
        prev = I;
        v += dv;
    }
    double v0 = v - dv;
    o->first_zero = v0 / M_PI;
    o->ee_core = ee / total;
    double mx = 0;
    for (double w = v0; w < v0 + 6; w += 0.002) {
        double I = ts_airy_annular(w, eps);
        if (I > mx) mx = I;
        else if (mx > 0 && I < 0.5 * mx && w > v0 + 1.5) break;
    }
    double I0 = ts_airy_annular(0, eps);
    o->ring1 = I0 > 0 ? mx / I0 : 0;
    o->peak_rel = 1 - eps * eps;               /* con la misma luz: el pico baja como 1 − ε² */
    o->airy_as = o->first_zero * lod;
    o->airy_um = o->first_zero * lam * 1e6 * o->N;

    /* aumentos */
    o->mag_min = D / pupil;
    o->mag_res_lo = D * 1.0;
    o->mag_res_hi = D * 1.4;
    o->mag_max = 2 * D;
    static const double EYE[SH_NEYE] = { 32, 25, 15, 10, 6, 4 };
    for (int k = 0; k < SH_NEYE; k++) {
        o->eye_f[k] = EYE[k];
        o->eye_mag[k] = F / EYE[k];
        o->eye_pupil[k] = D / o->eye_mag[k];
        o->eye_field[k] = (in->eyepiece_afov > 0 ? in->eyepiece_afov : 52) / o->eye_mag[k] * 60;
    }

    /* magnitud límite visual: la del ojo más la luz que junta el telescopio (y lo que pierde) */
    o->mlim_vis = in->nelm + 5 * log10(D / pupil) + 2.5 * log10(o->clear * o->T_vis);
    o->mlim_vis_trained = o->mlim_vis + 1.0;

    /* con la cámara: fotones de una estrella de V = 0 (1000 por s, cm² y Å), banda efectiva, eficiencia cuántica */
    o->cam_pixel = s->pixel_um > 0 ? s->pixel_um : (in->pixel_um > 0 ? in->pixel_um : 3.75);
    o->cam_assumed = !(s->pixel_um > 0);
    o->plate_scale = F > 0 ? RAD2AS / F : 0;
    o->cam_scale = o->cam_pixel * 1e-3 * o->plate_scale;
    o->fwhm_eff = sqrt(in->seeing * in->seeing + pow(1.03 * lod, 2));
    double sig = o->fwhm_eff / 2.3548, r = 0.68 * o->fwhm_eff;
    if (r < o->cam_scale) r = o->cam_scale;
    double fenc = 1 - exp(-r * r / (2 * sig * sig));
    double npix = M_PI * r * r / (o->cam_scale * o->cam_scale);
    if (npix < 1) npix = 1;
    double rate0 = 1000.0 * in->band_A * o->area_cm2 * o->clear * o->T * in->qe;    /* e⁻/s de V = 0 */
    double sky = rate0 * pow(10, -0.4 * in->sqm) * o->cam_scale * o->cam_scale;      /* e⁻/s/px */
    for (int k = 0; k < SH_NEXP; k++) {
        double t = in->exp_s[k], n2 = in->snr * in->snr;
        double B = npix * (sky * t + in->dark * t + in->read_noise * in->read_noise);
        double x = (n2 + sqrt(n2 * n2 + 4 * n2 * B)) / 2;     /* e⁻ de la estrella para esa relación señal/ruido */
        o->mlim_ccd[k] = t > 0 ? -2.5 * log10(x / (fenc * rate0 * t)) : 0;
    }
    o->px_per_lod = o->cam_scale > 0 ? lod / o->cam_scale : 0;
    o->N_nyquist = 2 * o->cam_pixel / (lam * 1e6);
    o->barlow_nyquist = o->N > 0 ? o->N_nyquist / o->N : 0;

    /* detalle: la Luna a 384 400 km, los planetas con su diámetro aparente típico */
    o->moon_km = o->dawes / RAD2AS * 384400;
    o->moon_km_seeing = fmax(o->dawes, in->seeing) / RAD2AS * 384400;
    for (int k = 0; k < SH_NPLAN; k++) {
        o->plan_elems[k] = o->dawes > 0 ? TS_PLANETS[k].diam_as / o->dawes : 0;
        o->plan_km[k] = TS_PLANETS[k].diam_as > 0 ? o->dawes / TS_PLANETS[k].diam_as * TS_PLANETS[k].diam_km : 0;
    }
    o->ca_index = (s->type == TS_ACHRO && D > 0) ? o->N / (D / 25.4) : 0;
    o->coma_field_mm = s->type == TS_NEWTON ? pow(o->N, 3) / 90 : 0;
}
