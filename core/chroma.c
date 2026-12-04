/* Telescopium — la luz de varios colores en el simulador (ver chroma.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "chroma.h"
#include "raytrace.h"
#include "gettext.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

/* CIE 1931 2°, cada 30 nm de 420 a 660 */
static const double CIE[TS_NLAM][4] = {
    { 420, 0.1344, 0.0040, 0.6456 }, { 450, 0.3362, 0.0380, 1.7721 }, { 480, 0.0956, 0.1390, 0.8130 },
    { 510, 0.0093, 0.5030, 0.1582 }, { 540, 0.2904, 0.9540, 0.0203 }, { 570, 0.7621, 0.9520, 0.0021 },
    { 600, 1.0622, 0.6310, 0.0008 }, { 630, 0.6424, 0.2650, 0.0000 }, { 660, 0.1649, 0.0610, 0.0000 },
};

void ts_spectrum(int mode, double lambda0_nm, TsSpectrum *sp)
{
    memset(sp, 0, sizeof *sp);
    if (mode == TS_SPEC_VISUAL) {
        sp->n = TS_NLAM;
        for (int i = 0; i < TS_NLAM; i++) {
            double X = CIE[i][1], Y = CIE[i][2], Z = CIE[i][3];
            sp->nm[i] = CIE[i][0];
            sp->lum[i] = Y;
            sp->rgb[i][0] = 3.2406 * X - 1.5372 * Y - 0.4986 * Z;
            sp->rgb[i][1] = -0.9689 * X + 1.8758 * Y + 0.0415 * Z;
            sp->rgb[i][2] = 0.0557 * X - 0.2040 * Y + 1.0570 * Z;
        }
    } else if (mode == TS_SPEC_RGB) {
        static const double C[3] = { 610, 535, 465 }, S[3] = { 40, 40, 35 };
        sp->n = TS_NLAM;
        for (int i = 0; i < TS_NLAM; i++) {
            sp->nm[i] = CIE[i][0];
            for (int c = 0; c < 3; c++) {
                double t = (sp->nm[i] - C[c]) / S[c];
                sp->rgb[i][c] = exp(-0.5 * t * t);
                sp->lum[i] += sp->rgb[i][c];
            }
        }
    } else {
        sp->n = 1;
        sp->nm[0] = lambda0_nm > 0 ? lambda0_nm : 550;
        sp->lum[0] = 1;
        sp->rgb[0][0] = sp->rgb[0][1] = sp->rgb[0][2] = 1;
    }
}

int ts_design_template(int t)
{
    switch (t) {
    case TS_ACHRO: return RT_T_DOUBLET;
    case TS_APO: return RT_T_ED;
    case TS_NEWTON: return RT_T_NEWTON;
    case TS_CASS: return RT_T_CASS;
    case TS_RC: return RT_T_RC;
    case TS_SCT: return RT_T_SCT;
    case TS_MAK: return RT_T_MAK;
    default: return -1;
    }
}

int ts_design(const TsScope *sc, const char *g1, const char *g2, int mode, const TsSpectrum *sp, TsDesign *d,
              char *err, int nerr)
{
    memset(d, 0, sizeof *d);
    if (err && nerr) err[0] = 0;
    int t = ts_design_template(sc->type);
    if (t < 0) { if (err) snprintf(err, nerr, "%s", _("este tipo de telescopio no tiene un diseño para trazar")); return -1; }
    static RtSystem sys;
    if (!rt_template(&sys, t, sc->aperture, sc->focal, g1 ? g1 : "", g2 ? g2 : "", err, nerr)) return -1;
    sys.obstruction = sc->obstruction;
    /* el plano imagen: el mejor foco para esta luz */
    if (mode == TS_SPEC_VISUAL) {
        /* los pesos del ojo de rt_system_init (e, F, C, g) */
    } else if (mode == TS_SPEC_RGB) {
        sys.nw = 3;
        sys.wl[0] = 0.535; sys.wl[1] = 0.465; sys.wl[2] = 0.610;
        sys.wt[0] = 1; sys.wt[1] = 0.8; sys.wt[2] = 0.8;
    } else {
        sys.nw = 1;
        sys.wl[0] = sp->nm[0] / 1000;
        sys.wt[0] = 1;
    }
    sys.focus = RT_FOCUS_BEST;
    sys.focus_shift = 0;
    double z = rt_focus_z(&sys);
    for (int i = 0; i < sp->n; i++) {
        RtWave w;
        if (!rt_wavefront(&sys, 0, sp->nm[i] / 1000, z, &w) || !w.ok) {
            if (err) snprintf(err, nerr, "%s", _("los rayos no llegan al foco"));
            return -1;
        }
        d->z[i][0] = w.z[4];
        d->z[i][1] = w.z[11];
        d->z[i][2] = w.z[22];
        d->z[i][3] = w.z[37];
        RtParax p;
        d->focus_nm[i] = rt_paraxial(&sys, sp->nm[i] / 1000, &p) ? p.focus_z - z : 0;
    }
    RtSystem v = sys;
    rt_system_init(&v);   /* F, e y C para el espectro secundario */
    v.n = sys.n;
    memcpy(v.s, sys.s, sizeof v.s);
    v.aperture = sys.aperture;
    v.obstruction = sys.obstruction;
    RtSummary u;
    if (rt_summary(&v, &u)) d->sec_spectrum = u.sec_spectrum;
    if (t == RT_T_DOUBLET || t == RT_T_ED) {
        const char *a = "", *b = "";
        for (int i = 0; i < sys.n; i++)
            if (sys.s[i].glass[0] && strcmp(sys.s[i].glass, "MIRROR")) { if (!a[0]) a = sys.s[i].glass; else if (!b[0]) b = sys.s[i].glass; }
        snprintf(d->name, sizeof d->name, "%s %.31s/%.31s", _(RT_TEMPLATE_NAMES[t]), a, b);
    } else snprintf(d->name, sizeof d->name, "%s", _(RT_TEMPLATE_NAMES[t]));
    d->ok = 1;
    return 0;
}
