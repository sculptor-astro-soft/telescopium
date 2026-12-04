/* Telescopium — las plantillas de sistemas ópticos: se arma un punto de partida y se resuelve con rt_optimize para que
 * dé la focal pedida y quede corregido (esférica, cromatismo y, donde se puede, coma).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "raytrace.h"
#include "glass.h"
#include "gettext.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static RtSurf *add(RtSystem *s, double r, double t, const char *glass, const char *note)
{
    RtSurf *f = &s->s[s->n++];
    memset(f, 0, sizeof *f);
    f->r = r;
    f->t = t;
    snprintf(f->glass, sizeof f->glass, "%s", glass ? glass : "");
    snprintf(f->note, sizeof f->note, "%s", note ? note : "");
    return f;
}

static double nd_of(const char *g) { const TsGlass *x = ts_glass_find(g); return x ? x->nd : 1.5; }
static double vd_of(const char *g) { const TsGlass *x = ts_glass_find(g); return x ? x->vd : 60; }

/* después de resolver: el plano imagen en el foco paraxial (el estudio usa el mejor foco) */
static void finish(RtSystem *s)
{
    RtParax P;
    if (rt_paraxial(s, s->wl[0], &P)) s->s[s->n - 1].t = P.focus_z - rt_z_of(s, s->n - 1);
}

/* Cassegrain y parientes: primario f1, aumento m del secundario, foco b detrás del vértice del primario */
static void cass(RtSystem *s, double D, double F, double n1, double b, int sct_like)
{
    double f1 = n1 * D, m = F / f1, p = (f1 + b) / (m + 1), d = f1 - p;
    double R2 = -2 * p * m / (m - 1);
    (void)sct_like;
    add(s, -2 * f1, -d, "MIRROR", N_("primario"));
    add(s, R2, d + b, "MIRROR", N_("secundario"));
    s->obstruction = fmin(0.6, p / f1 + 0.03);
}

/* Un corrector Schmidt: el perfil a4 r⁴ + a6 r⁶ corrige la esférica (Z11 y Z22) y la curvatura pone la zona neutra
 * en 0,866 de la abertura (el mínimo de cromatismo esférico): z = A (r⁴ − 1,5 h² r²) con h = 0,866 R, o sea
 * c = −2,25 A R². Se alterna: los asféricos con la curvatura fija, la curvatura con el a4 nuevo. */
static void schmidt_solve(RtSystem *s, RtSurf *c, double D)
{
    RtVar v[] = { { (int)(c - s->s), RT_V_A4, -1 }, { (int)(c - s->s), RT_V_A6, -1 } };
    RtGoal g[] = { { RT_O_Z, 0, 1, 11 }, { RT_O_Z, 0, 1, 22 } };
    double R = D / 2;
    for (int it = 0; it < 4; it++) {
        rt_optimize(s, v, 2, g, 2, 60);
        double cv = -2.25 * c->a[0] * R * R;
        c->r = fabs(cv) > 1e-12 ? 1 / cv : 0;
    }
    rt_optimize(s, v, 2, g, 2, 60);
}

int rt_template(RtSystem *s, int t, double D, double F, const char *g1, const char *g2, char *err, int nerr)
{
    rt_system_init(s);
    s->aperture = D;
    if (!(D > 0) || !(F > D)) { snprintf(err, nerr, "%s", _("la focal tiene que ser mayor que la abertura")); return 0; }
    snprintf(s->name, sizeof s->name, "%s %.0f/%.0f", _(RT_TEMPLATE_NAMES[t]), D, F);
    const char *c1 = g1 && g1[0] ? g1 : (t == RT_T_ED ? "S-FPL53" : "N-BK7");
    const char *c2 = g2 && g2[0] ? g2 : (t == RT_T_ED ? "S-BSM2" : "F2");
    if ((t == RT_T_SINGLET || t == RT_T_DOUBLET || t == RT_T_DOUBLET_AIR || t == RT_T_ED) &&
        (!ts_glass_find(c1) || ((t != RT_T_SINGLET) && !ts_glass_find(c2)))) {
        snprintf(err, nerr, _("no conozco el vidrio «%s»"), ts_glass_find(c1) ? c2 : c1);
        return 0;
    }
    double tc = fmax(3, 0.10 * D), tf = fmax(2.5, 0.06 * D);
    switch (t) {
    case RT_T_SINGLET: {
        double n = nd_of(c1);
        add(s, 2 * (n - 1) * F * 0.6, tc, c1, N_("lente"));
        add(s, -2 * (n - 1) * F * 2.0, F, "", "");
        RtVar v[] = { { 0, RT_V_R, -1 }, { 1, RT_V_R, -1 } };
        RtGoal g[] = { { RT_O_EFL, F, 100, 0 }, { RT_O_Z, 0, 1, 11 } };
        rt_optimize(s, v, 2, g, 2, 60);
        s->field_deg = 0.5;
        break;
    }
    case RT_T_DOUBLET:
    case RT_T_DOUBLET_AIR:
    case RT_T_ED: {
        /* solución de lente delgada acromática, el crown equiconvexo y el flint pegado */
        double n1 = nd_of(c1), n2 = nd_of(c2), v1 = vd_of(c1), v2 = vd_of(c2), ph = 1 / F;
        double p1 = ph * v1 / (v1 - v2), p2 = -ph * v2 / (v1 - v2);
        double R = 2 * (n1 - 1) / p1, R4 = 1 / (1 / -R - p2 / (n2 - 1));
        int air = t != RT_T_DOUBLET;
        add(s, R, tc, c1, N_("crown"));
        if (air) {
            add(s, -R, 0.3, "", "");
            add(s, -R * 0.98, tf, c2, N_("flint"));
        } else add(s, -R, tf, c2, N_("flint"));
        add(s, R4, F, "", "");
        s->field_deg = 0.5;
        if (!air) {
            RtVar v[] = { { 0, RT_V_R, -1 }, { 1, RT_V_R, -1 }, { 2, RT_V_R, -1 } };
            RtGoal g[] = { { RT_O_EFL, F, 100, 0 }, { RT_O_Z, 0, 10, 11 }, { RT_O_CHROM, 0, 1, 0 } };
            rt_optimize(s, v, 3, g, 3, 80);
        } else {
            RtVar v[] = { { 0, RT_V_R, -1 }, { 1, RT_V_R, -1 }, { 2, RT_V_R, -1 }, { 3, RT_V_R, -1 } };
            RtGoal g[] = { { RT_O_EFL, F, 100, 0 }, { RT_O_Z, 0, 10, 11 }, { RT_O_CHROM, 0, 1, 0 }, { RT_O_COMA, 0, 10, 0 } };
            rt_optimize(s, v, 4, g, 4, 120);
        }
        break;
    }
    case RT_T_SPHERE:
        add(s, -2 * F, -F, "MIRROR", N_("espejo"));
        s->field_deg = 0.25;
        break;
    case RT_T_NEWTON: {
        RtSurf *f = add(s, -2 * F, -F, "MIRROR", N_("primario"));
        f->k = -1;
        s->obstruction = fmin(0.35, 0.25 * D / (F / 4.5) + 0.12);
        s->field_deg = 0.25;
        break;
    }
    case RT_T_CASS:
    case RT_T_RC:
    case RT_T_DK: {
        double n1 = fmin(3.0, F / D / 3), b = 0.25 * D + 20;
        if (n1 < 1.5) n1 = 1.5;
        cass(s, D, F, n1, b, 0);
        s->field_deg = 0.25;
        if (t == RT_T_CASS) {
            s->s[0].k = -1;
            RtVar v[] = { { 1, RT_V_K, -1 } };
            RtGoal g[] = { { RT_O_Z, 0, 1, 11 } };
            rt_optimize(s, v, 1, g, 1, 40);
        } else if (t == RT_T_DK) {
            RtVar v[] = { { 0, RT_V_K, -1 } };
            RtGoal g[] = { { RT_O_Z, 0, 1, 11 } };
            rt_optimize(s, v, 1, g, 1, 40);
        } else {
            s->s[0].k = -1.05;
            s->s[1].k = -5;
            RtVar v[] = { { 0, RT_V_K, -1 }, { 1, RT_V_K, -1 } };
            RtGoal g[] = { { RT_O_Z, 0, 1, 11 }, { RT_O_COMA, 0, 1, 0 } };
            rt_optimize(s, v, 2, g, 2, 80);
        }
        break;
    }
    case RT_T_SCT: {
        /* primario esférico f/2, secundario esférico sobre el corrector, corrector Schmidt de N-BK7 */
        double f1 = 2 * D, b = 0.3 * D + 30, m = F / f1, p = (f1 + b) / (m + 1), d = f1 - p;
        add(s, 0, 0.065 * D, "N-BK7", N_("corrector"));
        RtSurf *c = add(s, 0, d, "", "");
        add(s, -2 * f1, -d, "MIRROR", N_("primario"));
        add(s, -2 * p * m / (m - 1), d + b, "MIRROR", N_("secundario"));
        s->obstruction = fmin(0.6, p / f1 + 0.05);
        s->field_deg = 0.25;
        c->a[0] = 1e-9;
        /* el corrector cambia un poco la focal: el radio del secundario la devuelve a la pedida */
        for (int it = 0; it < 3; it++) {
            schmidt_solve(s, c, D);
            RtVar v[] = { { 3, RT_V_R, -1 } };
            RtGoal g[] = { { RT_O_EFL, F, 1, 0 } };
            rt_optimize(s, v, 1, g, 1, 30);
        }
        schmidt_solve(s, c, D);
        break;
    }
    case RT_T_SCHMIDT: {
        double f = F;
        add(s, 0, 0.02 * D + 3, "N-BK7", N_("corrector"));
        RtSurf *c = add(s, 0, 2 * f, "", "");
        add(s, -2 * f, -f, "MIRROR", N_("espejo"));
        s->field_deg = 2;
        c->a[0] = 1e-9;
        schmidt_solve(s, c, D);
        break;
    }
    case RT_T_MAK: {
        /* Gregory: menisco de N-BK7, primario esférico, el secundario es una mancha aluminizada en la cara de atrás */
        double tm = fmax(5, 0.1 * D), f1 = F / 4.5, d = 0.85 * f1;
        double R1 = -0.35 * f1;
        add(s, R1, tm, "N-BK7", N_("menisco"));
        add(s, R1 - tm * 0.6, d, "", "");
        add(s, -2 * f1, -d, "MIRROR", N_("primario"));
        add(s, R1 - tm * 0.6, d + 0.3 * D, "MIRROR", N_("secundario (mancha)"));
        s->obstruction = 0.3;
        s->field_deg = 0.25;
        RtVar v[] = { { 0, RT_V_R, -1 }, { 1, RT_V_R, 3 }, { 2, RT_V_R, -1 } };
        RtGoal g[] = { { RT_O_EFL, F, 10, 0 }, { RT_O_Z, 0, 1, 11 }, { RT_O_CHROM, 0, 0.3, 0 } };
        rt_optimize(s, v, 3, g, 3, 150);
        break;
    }
    default:
        snprintf(err, nerr, "%s", _("plantilla desconocida"));
        return 0;
    }
    finish(s);
    return 1;
}
