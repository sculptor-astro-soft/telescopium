/* Telescopium — lo que se dibuja de un sistema óptico. Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "rtplot.h"
#include "gettext.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

const char *const RV_KEYS[RV_N] = { "dashboard", "spots", "longitudinal", "fans", "wavefront", "layout" };
const char *const RV_NAMES[RV_N] = { N_("Tablero"), N_("Diagramas de puntos"), N_("Aberración longitudinal y color"),
                                     N_("Abanicos de rayos"), N_("Frente de onda"), N_("Corte") };

void rt_plot_free(RtPlot *p)
{
    for (int f = 0; f < RP_NF; f++)
        for (int z = 0; z < RP_NZ; z++)
            for (int w = 0; w < RT_MAXW; w++) { free(p->sp[f][z][w]); p->sp[f][z][w] = NULL; }
    p->ok = 0;
}

int rt_plot_compute(RtPlot *p, const RtSystem *s)
{
    rt_plot_free(p);
    memset(p, 0, sizeof *p);
    p->sys = *s;
    if (!rt_system_valid(s, p->err, sizeof p->err)) return 0;
    if (!rt_summary(s, &p->sum)) { snprintf(p->err, sizeof p->err, "%s", _("los rayos no llegan al foco")); return 0; }
    p->zimg = p->sum.zimg;
    double lam0 = s->wl[0], N = p->sum.par.f_number;
    /* el paso entre planos: medio ancho de la cáustica o media onda de desenfoque, lo que sea mayor */
    double la_edge = fabs(rt_longitudinal(s, 1, lam0, p->sum.par.focus_z));
    if (!isfinite(la_edge)) la_edge = 0;
    p->zstep = fmax(4 * lam0 * 1e-3 * N * N, 0.25 * la_edge);
    p->fields[0] = 0; p->fields[1] = 0.7; p->fields[2] = 1;
    double xy[2 * 400], c[2];
    for (int f = 0; f < RP_NF; f++)
        for (int z = 0; z < RP_NZ; z++)
            for (int w = 0; w < s->nw; w++) {
                double rms, rg, zz = p->zimg + (z - RP_NZ / 2) * p->zstep;
                int n = rt_spot(s, p->fields[f], s->wl[w], zz, 9, xy, 400, c, &rms, &rg);
                p->sp[f][z][w] = malloc(sizeof(float) * 2 * (n ? n : 1));
                if (!p->sp[f][z][w]) return 0;
                for (int k = 0; k < 2 * n; k++) p->sp[f][z][w][k] = (float)xy[k];
                p->nsp[f][z][w] = n;
                if (z == RP_NZ / 2) p->sp_rms[f][w] = rms * 1000;
            }
    for (int w = 0; w < s->nw; w++)
        for (int h = 0; h < RP_NH; h++) {
            double hh = (h + 0.5) / RP_NH;
            p->la[w][h] = rt_longitudinal(s, hh, s->wl[w], p->sum.par.focus_z);
        }
    for (int k = 0; k < RP_NL; k++) {
        RtParax P;
        p->fl_lam[k] = 0.40 + 0.30 * k / (RP_NL - 1);
        p->fl_dz[k] = rt_paraxial(s, p->fl_lam[k], &P) ? P.focus_z - p->sum.par.focus_z : NAN;
    }
    for (int f = 0; f < RP_NF; f++)
        for (int w = 0; w < s->nw; w++)
            for (int h = 0; h < RP_NH; h++) {
                double pp = -1 + 2.0 * h / (RP_NH - 1), ey, ex;
                rt_fan(s, p->fields[f], s->wl[w], p->zimg, pp, &ey, &ex);
                p->fan_y[f][w][h] = ey * 1000;
                p->fan_x[f][w][h] = ex * 1000;
            }
    for (int f = 0; f < RP_NF; f++) rt_wavefront(s, p->fields[f], lam0, p->zimg, &p->wave[f]);
    for (int w = 0; w < s->nw; w++) rt_wavefront(s, 0, s->wl[w], p->zimg, &p->wave_l[w]);
    rt_wave_map(s, 0, lam0, p->zimg, RP_WN, p->wmap);
    for (int f = 0; f < 2; f++)
        for (int r = 0; r < RP_NRAY; r++) {
            RtRay o;
            double py = -1 + 2.0 * r / (RP_NRAY - 1);
            if (s->obstruction > 0 && fabs(py) < s->obstruction) py = py < 0 ? -s->obstruction : s->obstruction;
            if (r == RP_NRAY / 2) py = 0;
            p->lay_ok[f][r] = rt_trace(s, 0, py, f ? 1 : 0, lam0, p->zimg, &o, p->lay[f][r]) ||
                              (r == RP_NRAY / 2 && s->obstruction > 0);
            if (r == RP_NRAY / 2 && s->obstruction > 0) p->lay_ok[f][r] = 0;   /* el rayo central lo tapa la obstrucción */
        }
    p->ok = 1;
    return 1;
}
