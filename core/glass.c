/* Telescopium — el catálogo de vidrios. Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "glass.h"
#include "gettext.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

const char *const TS_GLASS_CATS[TS_GLASS_NCAT] = { "Schott", "Ohara", N_("clásicos"), N_("cristales"), N_("del usuario") };

/* Los clásicos con plomo de los catálogos viejos de Schott, por nd y Vd: los de muchos refractores antiguos. */
static const struct { const char *name; double nd, vd; } CLASSIC[] = {
    { "K5", 1.52249, 59.48 },   { "BaK1", 1.57250, 57.55 }, { "BaK4", 1.56883, 55.98 }, { "SK16", 1.62041, 60.33 },
    { "KF9", 1.52341, 51.49 },  { "BaLF4", 1.57957, 53.71 }, { "LF5", 1.58144, 40.85 }, { "F4", 1.61659, 36.63 },
    { "SF5", 1.67270, 32.21 },  { "FK51", 1.48656, 84.47 },
};

static TsGlass *all;
static int nall = -1;

const char *ts_glass_user_path(void)
{
    static char path[1024];
    const char *x = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (x && x[0] == '/') snprintf(path, sizeof path, "%s/telescopium/vidrios.txt", x);
    else snprintf(path, sizeof path, "%s/.config/telescopium/vidrios.txt", home ? home : ".");
    return path;
}

static void push(const TsGlass *g, int *cap)
{
    if (nall >= *cap) {
        *cap = *cap ? 2 * *cap : 1024;
        TsGlass *t = realloc(all, sizeof *all * (size_t)*cap);
        if (!t) return;
        all = t;
    }
    all[nall++] = *g;
}

static void load(void)
{
    int cap = 0;
    nall = 0;
    for (int i = 0; i < TS_GLASS_NDATA; i++) push(&TS_GLASS_DATA[i], &cap);
    for (size_t i = 0; i < sizeof CLASSIC / sizeof *CLASSIC; i++) {
        TsGlass g = { .cat = TS_GLASS_CLASSIC, .kind = 0, .nd = CLASSIC[i].nd, .vd = CLASSIC[i].vd, .lo = 0.36, .hi = 1.0 };
        snprintf(g.name, sizeof g.name, "%s", CLASSIC[i].name);
        push(&g, &cap);
    }
    FILE *f = fopen(ts_glass_user_path(), "r");
    if (f) {
        char line[512];
        while (fgets(line, sizeof line, f)) {
            char name[32], w[64];
            double v[6];
            if (line[0] == '#' || sscanf(line, "%31s %63s", name, w) < 2) continue;
            TsGlass g = { .cat = TS_GLASS_USER, .lo = 0.36, .hi = 1.0 };
            snprintf(g.name, sizeof g.name, "%s", name);
            if (!strcasecmp(w, "sellmeier")) {
                if (sscanf(line, "%*s %*s %lf %lf %lf %lf %lf %lf", &v[0], &v[1], &v[2], &v[3], &v[4], &v[5]) != 6) continue;
                g.kind = 2;
                g.nc = 7;
                g.c[0] = 0;
                for (int k = 0; k < 6; k++) g.c[k + 1] = v[k];
                g.nd = ts_glass_n(&g, TS_LINE_d);
                g.vd = (g.nd - 1) / (ts_glass_n(&g, TS_LINE_F) - ts_glass_n(&g, TS_LINE_C));
            } else {
                if (sscanf(line, "%*s %lf %lf", &v[0], &v[1]) != 2 || v[0] < 1 || v[1] < 5) continue;
                g.kind = 0;
                g.nd = v[0];
                g.vd = v[1];
            }
            /* un vidrio del usuario con el nombre de uno del catálogo lo reemplaza */
            int done = 0;
            for (int i = 0; i < nall && !done; i++)
                if (!strcasecmp(all[i].name, g.name)) { all[i] = g; done = 1; }
            if (!done) push(&g, &cap);
        }
        fclose(f);
    }
}

void ts_glass_reload(void) { nall = -1; }

int ts_glass_count(void)
{
    if (nall < 0) load();
    return nall;
}

const TsGlass *ts_glass_at(int i)
{
    if (nall < 0) load();
    return i >= 0 && i < nall ? &all[i] : NULL;
}

const TsGlass *ts_glass_find(const char *name)
{
    if (!name || !name[0]) return NULL;
    if (nall < 0) load();
    for (int i = 0; i < nall; i++) if (!strcasecmp(all[i].name, name)) return &all[i];
    return NULL;
}

static double formula(int kind, int nc, const double *c, double lam)
{
    double l2 = lam * lam, s;
    if (kind == 1 || kind == 2) {
        s = 1 + c[0];
        for (int i = 1; i + 1 < nc; i += 2) s += c[i] * l2 / (l2 - (kind == 1 ? c[i + 1] * c[i + 1] : c[i + 1]));
    } else {
        s = c[0];
        for (int i = 1; i + 1 < nc; i += 2) s += c[i] * pow(lam, c[i + 1]);
    }
    return sqrt(s);
}

/* La dispersión de un vidrio «normal» con ese Vd: la forma de N-BK7 (Vd 64,2) y de F2 (36,4), interpolada. */
static double abbe_n(double nd, double vd, double lam)
{
    static const TsGlass *bk7, *f2;
    if (!bk7) {
        for (int i = 0; i < TS_GLASS_NDATA; i++) {
            if (!strcmp(TS_GLASS_DATA[i].name, "N-BK7")) bk7 = &TS_GLASS_DATA[i];
            if (!strcmp(TS_GLASS_DATA[i].name, "F2")) f2 = &TS_GLASS_DATA[i];
        }
        if (!bk7 || !f2) return nd;
    }
    double g[2];
    const TsGlass *r[2] = { bk7, f2 };
    for (int k = 0; k < 2; k++) {
        double n = formula(r[k]->kind, r[k]->nc, r[k]->c, lam), d = formula(r[k]->kind, r[k]->nc, r[k]->c, TS_LINE_d);
        double fc = formula(r[k]->kind, r[k]->nc, r[k]->c, TS_LINE_F) - formula(r[k]->kind, r[k]->nc, r[k]->c, TS_LINE_C);
        g[k] = (n - d) / fc;
    }
    double t = (vd - bk7->vd) / (f2->vd - bk7->vd);
    return nd + (nd - 1) / vd * (g[0] + t * (g[1] - g[0]));
}

double ts_glass_n(const TsGlass *g, double lam)
{
    if (!g) return 1;
    if (g->kind == 0) return abbe_n(g->nd, g->vd, lam);
    return formula(g->kind, g->nc, g->c, lam);
}
