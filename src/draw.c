/* Telescopium — el dibujo de las vistas (ver draw.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "draw.h"
#include "i18n.h"
#include "../core/sheet.h"

#include <math.h>
#include <pango/pangocairo.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

const char *const V_KEYS[V_N] = { "focus", "startest", "wavefront", "mtf", "ee", "fit", "ronchi" };

#define FONT "Sans 9"
#define FONT_SMALL "Sans 8"
#define FONT_TITLE "Sans Bold 9.5"

/* Los colores: los de la familia (fondo azul noche, tinta clara, dorado) o, de noche, todo en rojo. */
typedef struct { double bg[3], ink[3], dim[3], grid[3], gold[3], cyan[3], orange[3], star[3]; } Pal;

static Pal palette(int night)
{
    static const Pal DAY = { { 0.043, 0.071, 0.125 }, { 0.92, 0.92, 0.90 }, { 0.55, 0.58, 0.65 }, { 0.22, 0.27, 0.36 },
                             { 0.851, 0.690, 0.329 }, { 0.373, 0.827, 0.878 }, { 0.95, 0.55, 0.25 }, { 1.0, 0.97, 0.90 } };
    static const Pal NIGHT = { { 0.03, 0, 0 }, { 0.80, 0.06, 0.04 }, { 0.50, 0.02, 0.02 }, { 0.20, 0, 0 },
                               { 0.70, 0.05, 0.03 }, { 0.55, 0.03, 0.03 }, { 0.62, 0.04, 0.03 }, { 0.90, 0.05, 0.03 } };
    static const Pal PRINT = { { 1, 1, 1 }, { 0.10, 0.10, 0.13 }, { 0.38, 0.40, 0.45 }, { 0.84, 0.86, 0.89 },
                               { 0.62, 0.46, 0.12 }, { 0.10, 0.50, 0.62 }, { 0.85, 0.40, 0.08 }, { 1.0, 0.97, 0.90 } };
    return night == 2 ? PRINT : night ? NIGHT : DAY;
}

static void rgb(cairo_t *cr, const double c[3], double a) { cairo_set_source_rgba(cr, c[0], c[1], c[2], a); }

void draw_opts_default(DrawOpts *o)
{
    memset(o, 0, sizeof *o);
    o->view = V_STARTEST;
    o->stretch = ST_GAMMA;
    o->gamma = 0.5;
    o->zoom = 5;
    o->fringes = 6;
    o->show_xy = 1;
    o->ronchi_lpmm = 4;
    o->ronchi_bands = 4;
}

/* ---------- texto y ejes ---------- */

double dr_text(cairo_t *cr, const char *font, const char *markup, double x, double y, int align)
{
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(font);
    pango_layout_set_font_description(ly, fd);
    pango_font_description_free(fd);
    pango_layout_set_markup(ly, markup, -1);
    int w, h;
    pango_layout_get_pixel_size(ly, &w, &h);
    double base = pango_layout_get_baseline(ly) / (double)PANGO_SCALE;
    double x0 = align == 1 ? x - w / 2.0 : align == 2 ? x - w : x;
    cairo_move_to(cr, x0, y - base);
    pango_cairo_show_layout(cr, ly);
    g_object_unref(ly);
    return w;
}

static double nice_step(double range, int n)
{
    if (!(range > 0) || n < 1) return 1.0;
    double raw = range / n, p = pow(10, floor(log10(raw))), m = raw / p;
    return p * (m < 1.5 ? 1 : m < 3.5 ? 2 : m < 7.5 ? 5 : 10);
}

static void fmt(double v, double step, char *out, int len)
{
    int d = step > 0 ? (int)-floor(log10(step) + 1e-9) : 0;
    if (d < 0) d = 0;
    if (d > 4) d = 4;
    if (fabs(v) < step * 1e-6) v = 0;
    snprintf(out, (size_t)len, "%.*f", d, v);
}

/* ---------- la imagen de una estrella ---------- */

static double stretch(double v, const DrawOpts *o)
{
    if (v <= 0) return 0;
    if (v > 1) v = 1;
    switch (o->stretch) {
    case ST_LINEAR: return v;
    case ST_LOG: { double t = (log10(v) + 4) / 4; return t < 0 ? 0 : t; }
    default: return pow(v, o->gamma > 0.05 ? o->gamma : 0.5);
    }
}

static double sample(const float *img, int n, double x, double y)
{
    int x0 = (int)floor(x), y0 = (int)floor(y);
    if (x0 < 0 || y0 < 0 || x0 >= n - 1 || y0 >= n - 1) return 0;
    double tx = x - x0, ty = y - y0;
    const float *p = img + (size_t)y0 * n + x0;
    return (1 - tx) * (1 - ty) * p[0] + tx * (1 - ty) * p[1] + (1 - tx) * ty * p[n] + tx * ty * p[n + 1];
}

/* Una imagen de la simulación para dibujar: el brillo, los colores (o NULL), la grilla y, si es una doble, la
 * compañera (la misma imagen corrida d λ/D con brillo b; el par centrado en el medio). */
typedef struct {
    const float *l;
    float *const *c;
    int n;
    double px, dx, dy, b;
} Pic;

static Pic pic(const Sim *s, int which)
{
    Pic P;
    memset(&P, 0, sizeof P);
    int k = which;     /* SI_* */
    const float *L[SI_N] = { s->focus, s->intra, s->extra, s->focus_perfect, s->intra_perfect, s->extra_perfect };
    P.l = L[k];
    P.c = s->rgb[k][0] ? s->rgb[k] : NULL;
    P.n = k == SI_FOCUS || k == SI_FOCUS_P ? s->nf : s->ns;
    P.px = P.n == s->nf ? sim_px_focus(s) : sim_px_startest(s);
    if (!sim_companion(s, &P.dx, &P.dy, &P.b)) P.dx = P.dy = P.b = 0;
    return P;
}

static double pic_at(const Pic *P, const float *img, double u, double w)
{
    double h = P->n / 2.0;
    if (P->b <= 0) return sample(img, P->n, h + u / P->px, h + w / P->px);
    return sample(img, P->n, h + (u + P->dx / 2) / P->px, h + (w + P->dy / 2) / P->px) +
           P->b * sample(img, P->n, h + (u - P->dx / 2) / P->px, h + (w - P->dy / 2) / P->px);
}

/* La estrella de una imagen en un cuadrado de side píxeles que abarca ±half λ/D, normalizada a su propio máximo dentro
 * del cuadrado, como se la ve en el ocular. Con colores, en color (salvo de noche). */
static void star(cairo_t *cr, double x, double y, double side, const Pic *P, double half, const DrawOpts *o, const Pal *p)
{
    int S = (int)side;
    if (S < 8) return;
    int color = P->c && !o->night;
    cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, S, S);
    unsigned char *d = cairo_image_surface_get_data(sf);
    int stride = cairo_image_surface_get_stride(sf);
    int nc = color ? 3 : 1;
    double *v = malloc(sizeof(double) * S * S * nc), mx = 0;
    if (!v) { cairo_surface_destroy(sf); return; }
    for (int j = 0; j < S; j++)
        for (int i = 0; i < S; i++) {
            double u = ((i + 0.5) / S * 2 - 1) * half, w = ((j + 0.5) / S * 2 - 1) * half;
            for (int c = 0; c < nc; c++) {
                double val = pic_at(P, color ? P->c[c] : P->l, u, w);
                v[(j * S + i) * nc + c] = val;
                if (val > mx) mx = val;
            }
        }
    if (mx <= 0) mx = 1;
    cairo_surface_flush(sf);
    for (int j = 0; j < S; j++) {
        uint32_t *row = (uint32_t *)(d + (size_t)j * stride);
        for (int i = 0; i < S; i++) {
            double r, g, b;
            if (color) {
                r = stretch(v[(j * S + i) * 3] / mx, o);
                g = stretch(v[(j * S + i) * 3 + 1] / mx, o);
                b = stretch(v[(j * S + i) * 3 + 2] / mx, o);
            } else {
                double t = stretch(v[j * S + i] / mx, o);
                r = p->bg[0] * (1 - t) + p->star[0] * t; g = p->bg[1] * (1 - t) + p->star[1] * t;
                b = p->bg[2] * (1 - t) + p->star[2] * t;
                if (!o->night) { r = t * p->star[0]; g = t * p->star[1]; b = t * p->star[2]; }   /* de día, fondo negro */
            }
            row[i] = 0xFF000000u | ((uint32_t)(r * 255) << 16) | ((uint32_t)(g * 255) << 8) | (uint32_t)(b * 255);
        }
    }
    free(v);
    cairo_surface_mark_dirty(sf);
    cairo_set_source_surface(cr, sf, floor(x), floor(y));
    cairo_paint(cr);
    cairo_surface_destroy(sf);
    rgb(cr, p->grid, 1);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, floor(x) - 0.5, floor(y) - 0.5, S + 1, S + 1);
    cairo_stroke(cr);
}

/* Marcas de λ/D alrededor de un cuadrado. */
static void star_ticks(cairo_t *cr, double x, double y, double side, double half, const Pal *p)
{
    double step = nice_step(2 * half, 4);
    char s[32];
    rgb(cr, p->dim, 1);
    cairo_set_line_width(cr, 1);
    for (double t = -floor(half / step) * step; t <= half + 1e-9; t += step) {
        double X = x + (t + half) / (2 * half) * side;
        cairo_move_to(cr, floor(X) + 0.5, y + side + 1);
        cairo_line_to(cr, floor(X) + 0.5, y + side + 5);
        cairo_stroke(cr);
        fmt(t, step, s, sizeof s);
        dr_text(cr, FONT_SMALL, s, X, y + side + 16, 1);
    }
}

/* ---------- vistas ---------- */

static double caption_w = 1000;     /* el ancho de la vista: si es angosta, el título va en letra más chica */

static void caption(cairo_t *cr, const char *markup, double x, double y, const Pal *p)
{
    rgb(cr, p->ink, 1);
    dr_text(cr, caption_w < 640 ? FONT_SMALL : FONT, markup, x, y, 0);
}

static void cat(char *out, size_t n, const char *t)
{
    size_t l = strlen(out);
    if (l && l + 3 < n) { snprintf(out + l, n - l, " · "); l = strlen(out); }
    if (l < n) snprintf(out + l, n - l, "%s", t);
}

void draw_sim_conditions(const Sim *s, char *out, size_t n)
{
    char b[256];
    out[0] = 0;
    if (s->cond.spectrum == TS_SPEC_VISUAL) cat(out, n, _("luz blanca, como la ve el ojo"));
    else if (s->cond.spectrum == TS_SPEC_RGB) cat(out, n, _("luz blanca, con una cámara color"));
    if (s->cond.design) {
        if (s->design.ok) {
            int refr = s->scope.type == TS_ACHRO || s->scope.type == TS_APO;
            if (refr) snprintf(b, sizeof b, _("objetivo trazado: %s, espectro secundario %.2f mm"), s->design.name,
                               s->design.sec_spectrum);
            else snprintf(b, sizeof b, _("objetivo trazado: %s"), s->design.name);
        } else snprintf(b, sizeof b, _("sin objetivo trazado (%s)"), s->design_err[0] ? s->design_err : "?");
        cat(out, n, b);
    }
    if (s->r0_mm > 0) {
        static const char *EXP[TS_EXP_N] = { N_("un cuadro instantáneo"), N_("exposición larga"),
                                             N_("larga recentrada (apilado)") };
        snprintf(b, sizeof b, _("seeing %.1f″ (r0 %.0f mm, D/r0 %.1f), %s"), s->cond.seeing, s->r0_mm,
                 s->scope.aperture / s->r0_mm, _(EXP[s->cond.exposure % TS_EXP_N]));
        cat(out, n, b);
    }
    double dx, dy, bb;
    if (sim_companion(s, &dx, &dy, &bb)) {
        double dip = sim_double_dip(s);
        snprintf(b, sizeof b, _("doble de %.2f″ (%.2f λ/D), Δm %.1f, AP %.0f°"), s->cond.sep, hypot(dx, dy),
                 s->cond.dmag, s->cond.pa);
        cat(out, n, b);
        if (dip > 0.005) snprintf(b, sizeof b, _("caída entre las dos %.0f %%"), dip * 100);
        else snprintf(b, sizeof b, "%s", _("no se separan"));
        cat(out, n, b);
    }
}

/* El renglón de las condiciones bajo el título, partido en dos si no entra en w. Devuelve el alto que agrega una
 * segunda línea (0 si entra en una, o si no hay nada que decir). */
static double wrap2(cairo_t *cr, const char *t, double x, double y, double w, const Pal *p)
{
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(FONT_SMALL);
    pango_layout_set_font_description(ly, fd);
    pango_font_description_free(fd);
    pango_layout_set_text(ly, t, -1);
    pango_layout_set_width(ly, (int)(w * PANGO_SCALE));
    pango_layout_set_wrap(ly, PANGO_WRAP_WORD);
    if (pango_layout_get_line_count(ly) > 2) pango_layout_set_ellipsize(ly, PANGO_ELLIPSIZE_END);
    pango_layout_set_height(ly, -2);
    int lw, lh;
    pango_layout_get_pixel_size(ly, &lw, &lh);
    double base = pango_layout_get_baseline(ly) / (double)PANGO_SCALE;
    rgb(cr, p->dim, 1);
    cairo_move_to(cr, x, y - base);
    pango_cairo_show_layout(cr, ly);
    int lines = pango_layout_get_line_count(ly);
    g_object_unref(ly);
    return lines > 1 ? lh / 2.0 : 0;
}

static double conditions_line(cairo_t *cr, const Sim *s, double x, double y, double w, const Pal *p)
{
    char t[640];
    draw_sim_conditions(s, t, sizeof t);
    return t[0] ? wrap2(cr, t, x, y, w, p) : 0;
}

static void scope_line(const Sim *s, char *out, size_t n)
{
    snprintf(out, n, _("%s · %.0f mm f/%.1f · %.0f nm"), s->scope.name[0] ? s->scope.name : _("sin nombre"),
             s->scope.aperture, sim_fratio(s), s->lambda_nm);
}

static void view_focus(cairo_t *cr, double W, double H, const Sim *s, const DrawOpts *o, const Pal *p)
{
    char buf[512], sl[200];
    scope_line(s, sl, sizeof sl);
    double m = 16, top = 66;
    double side = fmin(H - top - 58, W * 0.56 - 2 * m);
    if (side < 40) return;
    double half = o->zoom > 0.5 ? o->zoom : 5, x = m + 30, y = top;
    char *esc = g_markup_escape_text(sl, -1);
    snprintf(buf, sizeof buf, _("<b>La estrella en foco</b>   Strehl %.3f   ·   %s"), s->strehl, esc);
    g_free(esc);
    caption(cr, buf, m, 22, p);
    double extra = conditions_line(cr, s, m, 40, W - 2 * m, p);
    top += extra;
    y += extra;
    side = fmin(H - top - 58, W * 0.56 - 2 * m);
    if (side < 40) return;
    Pic pf = pic(s, SI_FOCUS);
    star(cr, x, y, side, &pf, half, o, p);
    star_ticks(cr, x, y, side, half, p);
    /* el primer anillo oscuro de una abertura sin obstrucción, como referencia */
    rgb(cr, p->gold, 0.55);
    cairo_set_line_width(cr, 0.8);
    double dash[] = { 3, 3 };
    cairo_set_dash(cr, dash, 2, 0);
    cairo_new_path(cr);
    cairo_arc(cr, x + side / 2, y + side / 2, 1.22 / half * side / 2, 0, 2 * M_PI);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    rgb(cr, p->dim, 1);
    snprintf(buf, sizeof buf, _("λ/D  (1 λ/D = %.3f″)"), sim_lambda_d(s));
    dr_text(cr, FONT_SMALL, buf, x + side / 2, y + side + 30, 1);

    /* a la derecha, el perfil por el centro en escala logarítmica, contra el de la pupila perfecta */
    double gx = x + side + 50, gw = W - gx - m - 10, gy = top, gh = side;
    if (gw < 120) return;
    rgb(cr, p->ink, 1);
    dr_text(cr, FONT_TITLE, _("Perfil por el centro"), gx, gy - 8, 0);
    rgb(cr, p->grid, 1);
    cairo_set_line_width(cr, 1);
    for (int d = 0; d <= 5; d++) {   /* de 1 a 10⁻⁵ */
        double Y = gy + gh * d / 5.0;
        cairo_move_to(cr, gx, floor(Y) + 0.5); cairo_line_to(cr, gx + gw, floor(Y) + 0.5);
        cairo_stroke(cr);
        rgb(cr, p->dim, 1);
        snprintf(buf, sizeof buf, d ? "10<sup>−%d</sup>" : "1", d);
        dr_text(cr, FONT_SMALL, buf, gx - 4, Y + 4, 2);
        rgb(cr, p->grid, 1);
    }
    double step = nice_step(2 * half, 4);
    for (double t = -floor(half / step) * step; t <= half + 1e-9; t += step) {
        double X = gx + (t + half) / (2 * half) * gw;
        rgb(cr, p->grid, 1);
        cairo_move_to(cr, floor(X) + 0.5, gy); cairo_line_to(cr, floor(X) + 0.5, gy + gh);
        cairo_stroke(cr);
        rgb(cr, p->dim, 1);
        fmt(t, step, buf, sizeof buf);
        dr_text(cr, FONT_SMALL, buf, X, gy + gh + 14, 1);
    }
    /* el corte horizontal por el máximo */
    int n = s->nf, py = n / 2;
    double best = 0;
    for (int yy = n / 2 - 40; yy < n / 2 + 40; yy++)
        for (int xx = n / 2 - 40; xx < n / 2 + 40; xx++)
            if (s->focus[(size_t)yy * n + xx] > best) { best = s->focus[(size_t)yy * n + xx]; py = yy; }
    double px = sim_px_focus(s);
    for (int pass = 0; pass < 2; pass++) {
        const float *img = pass ? s->focus : s->focus_perfect;
        int row = pass ? py : n / 2;
        if (pass) { rgb(cr, o->print ? p->ink : p->star, 1); cairo_set_line_width(cr, 1.4); }
        else { rgb(cr, p->gold, 0.9); cairo_set_line_width(cr, 1); cairo_set_dash(cr, dash, 2, 0); }
        int first = 1;
        for (int i = 0; i <= 400; i++) {
            double u = -half + 2 * half * i / 400.0;
            double v = sample(img, n, n / 2 + u / px, row);
            double lv = v > 1e-6 ? log10(v) : -6;
            if (lv < -5) lv = -5;
            double X = gx + (u + half) / (2 * half) * gw, Y = gy + (-lv / 5) * gh;
            if (first) cairo_move_to(cr, X, Y); else cairo_line_to(cr, X, Y);
            first = 0;
        }
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
    }
    double ly = gy + gh + 34;
    rgb(cr, o->print ? p->ink : p->star, 1);
    cairo_rectangle(cr, gx, ly - 5, 16, 2); cairo_fill(cr);
    rgb(cr, p->ink, 1);
    dr_text(cr, FONT_SMALL, _("este telescopio"), gx + 22, ly, 0);
    double lx2 = gx + 130;
    if (gw < 330) { lx2 = gx; ly += 14; }      /* angosto: la segunda línea debajo */
    rgb(cr, p->gold, 1);
    cairo_rectangle(cr, lx2, ly - 5, 4, 2); cairo_rectangle(cr, lx2 + 8, ly - 5, 4, 2); cairo_fill(cr);
    rgb(cr, p->ink, 1);
    dr_text(cr, FONT_SMALL, _("perfecto, con la misma pupila"), lx2 + 22, ly, 0);
}

static void view_startest(cairo_t *cr, double W, double H, const Sim *s, const DrawOpts *o, const Pal *p)
{
    char buf[512], sl[200];
    scope_line(s, sl, sizeof sl);
    char *esc = g_markup_escape_text(sl, -1);
    snprintf(buf, sizeof buf, _("<b>Star test</b>   %s"), esc);
    g_free(esc);
    caption(cr, buf, 16, 22, p);
    double m = 16, gap = 18, top = 66 + conditions_line(cr, s, 16, 40, W - 32, p);
    double side = fmin((W - 2 * m - 2 * gap) / 3, (H - top - 2 * 44) / 2);
    if (side < 30) return;
    double x0 = (W - 3 * side - 2 * gap) / 2;
    double half = 4 * s->defocus + 4, hz = o->zoom > 0.5 ? o->zoom : 5;
    double mm = sim_focus_shift(s);
    const char *rows[2] = { _("Este telescopio"), _("Perfecto, con la misma pupila") };
    for (int r = 0; r < 2; r++) {
        double y = top + r * (side + 44);
        rgb(cr, p->gold, 1);
        dr_text(cr, FONT_TITLE, rows[r], x0, y - 8, 0);
        static const int IM[2][3] = { { SI_INTRA, SI_FOCUS, SI_EXTRA }, { SI_INTRA_P, SI_FOCUS_P, SI_EXTRA_P } };
        for (int c = 0; c < 3; c++) {
            double x = x0 + c * (side + gap);
            Pic P = pic(s, IM[r][c]);
            star(cr, x, y, side, &P, c == 1 ? hz : half, o, p);
            rgb(cr, p->dim, 1);
            if (side < 190) {      /* angosto (el PDF): rótulos cortos */
                if (c == 0) snprintf(buf, sizeof buf, _("intra −%.1f λ (−%.2f mm)"), s->defocus, mm);
                else if (c == 1) snprintf(buf, sizeof buf, "%s", _("en foco"));
                else snprintf(buf, sizeof buf, _("extra +%.1f λ (+%.2f mm)"), s->defocus, mm);
            } else if (c == 0) snprintf(buf, sizeof buf, _("intrafocal: −%.1f ondas  (−%.2f mm)"), s->defocus, mm);
            else if (c == 1) snprintf(buf, sizeof buf, _("en foco  (±%.0f λ/D)"), hz);
            else snprintf(buf, sizeof buf, _("extrafocal: +%.1f ondas  (+%.2f mm)"), s->defocus, mm);
            dr_text(cr, FONT_SMALL, buf, x + side / 2, y + side + 15, 1);
        }
    }
}

/* Un color de la escala del frente de onda: azul (adelantado) – blanco – naranja (atrasado); de noche, rojo. */
static void wave_color(double t, int night, double *r, double *g, double *b)
{
    if (t < -1) t = -1;
    if (t > 1) t = 1;
    if (night) { double k = 0.15 + 0.85 * (t + 1) / 2; *r = 0.85 * k; *g = 0.04 * k; *b = 0.03 * k; return; }
    if (t < 0) { double k = -t; *r = 1 - 0.8 * k; *g = 1 - 0.6 * k; *b = 1 - 0.1 * k; }
    else { double k = t; *r = 1 - 0.05 * k; *g = 1 - 0.55 * k; *b = 1 - 0.85 * k; }
}

static void view_wave(cairo_t *cr, double W, double H, const Sim *s, const DrawOpts *o, const Pal *p)
{
    char buf[512];
    snprintf(buf, sizeof buf, _("<b>Frente de onda</b>   P-V λ/%.1f (%.3f λ)  ·  RMS λ/%.0f (%.3f λ)  ·  "
                                "Strehl %.3f (Maréchal %.3f)"),
             s->pup.pv > 1e-6 ? 1 / s->pup.pv : 0, s->pup.pv, s->pup.rms > 1e-6 ? 1 / s->pup.rms : 0, s->pup.rms,
             s->strehl, s->marechal);
    if (s->pup.pv <= 1e-6) snprintf(buf, sizeof buf, _("<b>Frente de onda</b>   perfecto: sin aberraciones"));
    caption(cr, buf, 16, 22, p);
    double top = 46, side = fmin(H - top - 30, W - 160);
    if (side < 40) return;
    double x = 30, y = top;
    int S = (int)side, dp = s->pup.dp;
    double amax = 0;
    for (int k = 0; k < dp * dp; k++) if (s->pup.amp[k] > 0.5 && fabs(s->pup.wave[k]) > amax) amax = fabs(s->pup.wave[k]);
    double scale = amax > 0.05 ? amax : 0.05;
    cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, S, S);
    unsigned char *d = cairo_image_surface_get_data(sf);
    int stride = cairo_image_surface_get_stride(sf);
    cairo_surface_flush(sf);
    for (int j = 0; j < S; j++) {
        uint32_t *row = (uint32_t *)(d + (size_t)j * stride);
        for (int i = 0; i < S; i++) {
            /* bilineal, pesando cada vecino por su amplitud: el borde, la obstrucción y la araña salen suaves */
            /* girado 180°: el mapa se ve como la imagen intrafocal (ver ts_pupil_make) */
            double fx = (S - i - 0.5) / S * dp - 0.5, fy = (S - j - 0.5) / S * dp - 0.5;
            int x0 = (int)floor(fx), y0 = (int)floor(fy);
            double tx = fx - x0, ty = fy - y0, am = 0, ws = 0;
            for (int q = 0; q < 4; q++) {
                int xi = x0 + (q & 1), yi = y0 + (q >> 1);
                if (xi < 0 || yi < 0 || xi >= dp || yi >= dp) continue;
                double k = ((q & 1) ? tx : 1 - tx) * ((q >> 1) ? ty : 1 - ty), aq = s->pup.amp[yi * dp + xi];
                am += k * aq;
                ws += k * aq * s->pup.wave[yi * dp + xi];
            }
            if (am < 0.02) { row[i] = 0; continue; }
            double w = ws / am, r, g, b, al = am > 1 ? 1 : am;
            if (o->interferogram) {
                double xn = (fx + 0.5) / dp * 2 - 1;
                double f = 0.5 * (1 + cos(2 * M_PI * (w + o->fringes * xn / 2)));
                if (o->night) { r = 0.85 * f; g = 0.03 * f; b = 0.02 * f; }
                else { r = 0.08 + 0.9 * f; g = 0.08 + 0.85 * f; b = 0.1 + 0.75 * f; }
            } else wave_color(w / scale, o->night, &r, &g, &b);
            r *= al; g *= al; b *= al;   /* ARGB premultiplicado */
            row[i] = ((uint32_t)(al * 255) << 24) | ((uint32_t)(r * 255) << 16) | ((uint32_t)(g * 255) << 8) | (uint32_t)(b * 255);
        }
    }
    cairo_surface_mark_dirty(sf);
    cairo_set_source_surface(cr, sf, x, y);
    cairo_paint(cr);
    cairo_surface_destroy(sf);
    rgb(cr, p->gold, 0.9);
    cairo_set_line_width(cr, 1);
    cairo_new_path(cr);
    cairo_arc(cr, x + side / 2, y + side / 2, side / 2, 0, 2 * M_PI);
    cairo_stroke(cr);
    if (o->interferogram) {
        rgb(cr, p->dim, 1);
        snprintf(buf, sizeof buf, _("interferograma: %.0f franjas de inclinación, una franja = una onda"), o->fringes);
        dr_text(cr, FONT_SMALL, buf, x + side / 2, y + side + 18, 1);
        return;
    }
    /* la barra de colores, de −scale a +scale */
    double bx = x + side + 40, by = y + 10, bh = side - 20;
    for (int i = 0; i < (int)bh; i++) {
        double r, g, b;
        wave_color(1 - 2.0 * i / bh, o->night, &r, &g, &b);
        cairo_set_source_rgb(cr, r, g, b);
        cairo_rectangle(cr, bx, by + i, 18, 1.2);
        cairo_fill(cr);
    }
    rgb(cr, p->grid, 1);
    cairo_rectangle(cr, bx - 0.5, by - 0.5, 19, bh + 1);
    cairo_stroke(cr);
    double st = nice_step(2 * scale, 4);
    rgb(cr, p->dim, 1);
    for (double t = -floor(scale / st) * st; t <= scale + 1e-9; t += st) {
        double Y = by + (1 - (t + scale) / (2 * scale)) * bh;
        fmt(t, st, buf, sizeof buf);
        dr_text(cr, FONT_SMALL, buf, bx + 24, Y + 4, 0);
    }
    dr_text(cr, FONT_SMALL, _("ondas"), bx, by + bh + 16, 0);
}

/* Un gráfico con ejes: x de x0 a x1, y de 0 a 1 (o lo que diga y1). */
typedef struct { double gx, gy, gw, gh, x0, x1, y0, y1; } Graph;

static double GX(const Graph *g, double x) { return g->gx + (x - g->x0) / (g->x1 - g->x0) * g->gw; }
static double GY(const Graph *g, double y) { return g->gy + (1 - (y - g->y0) / (g->y1 - g->y0)) * g->gh; }

static void graph_axes(cairo_t *cr, const Graph *g, const char *xlabel, const char *ylabel, const Pal *p)
{
    char s[32];
    int nx = (int)(g->gw / 55), ny = (int)(g->gh / 28);
    double sx = nice_step(g->x1 - g->x0, nx < 2 ? 2 : nx > 6 ? 6 : nx), sy = nice_step(g->y1 - g->y0, ny < 2 ? 2 : ny > 5 ? 5 : ny);
    cairo_set_line_width(cr, 1);
    for (double t = ceil(g->x0 / sx) * sx; t <= g->x1 + 1e-9; t += sx) {
        rgb(cr, p->grid, 1);
        cairo_move_to(cr, floor(GX(g, t)) + 0.5, g->gy); cairo_line_to(cr, floor(GX(g, t)) + 0.5, g->gy + g->gh);
        cairo_stroke(cr);
        rgb(cr, p->dim, 1);
        fmt(t, sx, s, sizeof s);
        dr_text(cr, FONT_SMALL, s, GX(g, t), g->gy + g->gh + 15, 1);
    }
    for (double t = ceil(g->y0 / sy) * sy; t <= g->y1 + 1e-9; t += sy) {
        rgb(cr, p->grid, 1);
        cairo_move_to(cr, g->gx, floor(GY(g, t)) + 0.5); cairo_line_to(cr, g->gx + g->gw, floor(GY(g, t)) + 0.5);
        cairo_stroke(cr);
        rgb(cr, p->dim, 1);
        fmt(t, sy, s, sizeof s);
        dr_text(cr, FONT_SMALL, s, g->gx - 6, GY(g, t) + 4, 2);
    }
    rgb(cr, p->dim, 1);
    dr_text(cr, FONT_SMALL, xlabel, g->gx + g->gw / 2, g->gy + g->gh + 32, 1);
    dr_text(cr, FONT_SMALL, ylabel, g->gx, g->gy - 8, 0);
}

static void curve(cairo_t *cr, const Graph *g, const double *v, int n, double xmax)
{
    for (int i = 0; i < n; i++) {
        double x = xmax * i / (n - 1), X = GX(g, x), Y = GY(g, v[i] < g->y0 ? g->y0 : v[i] > g->y1 ? g->y1 : v[i]);
        if (i) cairo_line_to(cr, X, Y); else cairo_move_to(cr, X, Y);
    }
    cairo_stroke(cr);
}

/* La leyenda: una muestra de cada línea con su nombre, de arriba a la derecha hacia abajo. */
static void legend(cairo_t *cr, double x, double y, const double col[3], double w, const double *dash, int nd,
                   const char *label, const Pal *p)
{
    rgb(cr, col, 1);
    cairo_set_line_width(cr, w);
    cairo_set_dash(cr, dash, nd, 0);
    cairo_move_to(cr, x, y - 4); cairo_line_to(cr, x + 24, y - 4);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    rgb(cr, p->ink, 1);
    dr_text(cr, FONT_SMALL, label, x + 30, y, 0);
}

static void view_mtf(cairo_t *cr, double W, double H, const Sim *s, const DrawOpts *o, const Pal *p)
{
    char buf[512];
    double cut = s->lambda_nm > 0 ? s->scope.aperture / (s->lambda_nm * 1e-6) / 206264.806 : 0;   /* ciclos por ″ */
    snprintf(buf, sizeof buf, _("<b>MTF</b>   corte D/λ: %.2f ciclos/″ (%.0f líneas/mm en el foco)"), cut, s->lambda_nm > 0 ? 1 / (sim_fratio(s) * s->lambda_nm * 1e-6) : 0);
    caption(cr, buf, 16, 22, p);
    Graph g = { 60, 56, W - 60 - 30, H - 56 - 60, 0, 1, 0, 1 };
    if (g.gw < 80 || g.gh < 60) return;
    graph_axes(cr, &g, _("frecuencia espacial, en fracciones del corte D/λ"), _("contraste"), p);
    double clear[SIM_NMTF];
    for (int i = 0; i < SIM_NMTF; i++) clear[i] = ts_mtf_clear((double)i / (SIM_NMTF - 1));
    double dot[] = { 1.5, 3 }, dash[] = { 5, 4 };
    rgb(cr, p->dim, 1); cairo_set_line_width(cr, 1); cairo_set_dash(cr, dot, 2, 0);
    curve(cr, &g, clear, SIM_NMTF, 1);
    rgb(cr, p->gold, 1); cairo_set_dash(cr, dash, 2, 0);
    curve(cr, &g, s->mtf_perfect, SIM_NMTF, 1);
    cairo_set_dash(cr, NULL, 0, 0);
    if (o->show_xy) {
        rgb(cr, p->cyan, 0.9); cairo_set_line_width(cr, 1);
        curve(cr, &g, s->mtf_x, SIM_NMTF, 1);
        rgb(cr, p->orange, 0.9);
        curve(cr, &g, s->mtf_y, SIM_NMTF, 1);
    }
    const double *main_col = o->print ? p->ink : p->star;
    rgb(cr, main_col, 1); cairo_set_line_width(cr, 2);
    curve(cr, &g, s->mtf_avg, SIM_NMTF, 1);
    double lx = g.gx + g.gw - (g.gw < 450 ? 195 : 250), ly = g.gy + 18;
    legend(cr, lx, ly, main_col, 2, NULL, 0, _("este telescopio (promedio)"), p);
    if (o->show_xy) {
        legend(cr, lx, ly + 16, p->cyan, 1, NULL, 0, _("en x (horizontal)"), p);
        legend(cr, lx, ly + 32, p->orange, 1, NULL, 0, _("en y (vertical)"), p);
        ly += 32;
    }
    legend(cr, lx, ly + 16, p->gold, 1, dash, 2, _("perfecto, con la misma pupila"), p);
    legend(cr, lx, ly + 32, p->dim, 1, dot, 2, _("perfecto, sin obstrucción"), p);
}

static void view_ee(cairo_t *cr, double W, double H, const Sim *s, const DrawOpts *o, const Pal *p)
{
    (void)o;
    char buf[512];
    double ld = sim_lambda_d(s);
    if (W < 560)
        snprintf(buf, sizeof buf, _("<b>Energía encerrada</b>   50 %% en %.2f″, 80 %% en %.2f″"), s->ee50 * ld, s->ee80 * ld);
    else
        snprintf(buf, sizeof buf, _("<b>Energía encerrada</b>   50 %% en un radio de %.2f λ/D (%.2f″), 80 %% en %.2f λ/D (%.2f″)"),
                 s->ee50, s->ee50 * ld, s->ee80, s->ee80 * ld);
    caption(cr, buf, 16, 22, p);
    Graph g = { 60, 56, W - 60 - 30, H - 56 - 60, 0, SIM_EE_RMAX, 0, 1 };
    if (g.gw < 80 || g.gh < 60) return;
    snprintf(buf, sizeof buf, _("radio, en λ/D  (1 λ/D = %.3f″)"), ld);
    graph_axes(cr, &g, buf, _("fracción de la luz"), p);
    double dash[] = { 5, 4 }, dot[] = { 1.5, 3 };
    rgb(cr, p->gold, 1); cairo_set_line_width(cr, 1); cairo_set_dash(cr, dash, 2, 0);
    curve(cr, &g, s->ee_perfect, SIM_NEE, SIM_EE_RMAX);
    cairo_set_dash(cr, NULL, 0, 0);
    const double *main_col = o->print ? p->ink : p->star;
    rgb(cr, main_col, 1); cairo_set_line_width(cr, 2);
    curve(cr, &g, s->ee, SIM_NEE, SIM_EE_RMAX);
    /* 1,22 λ/D, el disco de Airy */
    rgb(cr, p->dim, 1); cairo_set_line_width(cr, 1); cairo_set_dash(cr, dot, 2, 0);
    cairo_move_to(cr, GX(&g, 1.22), g.gy); cairo_line_to(cr, GX(&g, 1.22), g.gy + g.gh);
    cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    dr_text(cr, FONT_SMALL, _("disco de Airy"), GX(&g, 1.22) + 4, g.gy + g.gh - 6, 0);
    double lx = g.gx + g.gw - (g.gw < 450 ? 195 : 250), ly = g.gy + g.gh - 40;
    legend(cr, lx, ly, main_col, 2, NULL, 0, _("este telescopio"), p);
    legend(cr, lx, ly + 16, p->gold, 1, dash, 2, _("perfecto, con la misma pupila"), p);
}

/* ---------- Ronchi y Foucault ---------- */

/* El frente de onda de la prueba (a la λ de trabajo: las aberraciones y el diseño del objetivo), extendido afuera de
 * la pupila para que las diferencias del borde no salten, y sus derivadas en coordenadas normalizadas. */
static int test_slopes(const Sim *s, int perfect, float *gx, float *gy)
{
    int dp = s->pup.dp;
    float *w = malloc(sizeof(float) * dp * dp);
    unsigned char *ok = malloc((size_t)dp * dp);
    if (!w || !ok) { free(w); free(ok); return -1; }
    double h = dp / 2.0;
    int di = 0;
    if (s->design.ok) {      /* la muestra del espectro más cerca de la λ de trabajo */
        for (int i = 1; i < s->spec.n; i++)
            if (fabs(s->spec.nm[i] - s->lambda_nm) < fabs(s->spec.nm[di] - s->lambda_nm)) di = i;
    }
    for (int j = 0; j < dp; j++)
        for (int i = 0; i < dp; i++) {
            size_t k = (size_t)j * dp + i;
            ok[k] = s->pup.amp[k] >= 0.5;
            double v = perfect ? 0 : s->pup.wave[k];
            if (!perfect && s->design.ok) {
                double x = (i + 0.5 - h) / h, y = (j + 0.5 - h) / h, r = sqrt(x * x + y * y);
                if (r > 1) r = 1;
                const double *z = s->design.z[di];
                double k0 = s->spec.nm[di] / s->lambda_nm;   /* ondas de esa λ → de la de trabajo */
                v += k0 * (z[0] * ts_term(TS_AB_DEFOCUS, r, 0, 0, 0) + z[1] * ts_term(TS_AB_SPHERICAL, r, 0, 0, 0) +
                           z[2] * ts_term(TS_AB_SPHERICAL2, r, 0, 0, 0) + z[3] * ts_term(TS_AB_SPHERICAL3, r, 0, 0, 0));
            }
            w[k] = (float)v;
        }
    /* afuera (borde, obstrucción, araña): el promedio de los vecinos ya conocidos, unas pasadas */
    for (int pass = 0; pass < 4; pass++) {
        unsigned char *nok = malloc((size_t)dp * dp);
        if (!nok) break;
        memcpy(nok, ok, (size_t)dp * dp);
        for (int j = 0; j < dp; j++)
            for (int i = 0; i < dp; i++) {
                size_t k = (size_t)j * dp + i;
                if (ok[k]) continue;
                double sm = 0;
                int c = 0;
                for (int b = -1; b <= 1; b++)
                    for (int a = -1; a <= 1; a++) {
                        int x = i + a, y = j + b;
                        if (x < 0 || y < 0 || x >= dp || y >= dp || !ok[(size_t)y * dp + x]) continue;
                        sm += w[(size_t)y * dp + x];
                        c++;
                    }
                if (c) { w[k] = (float)(sm / c); nok[k] = 1; }
            }
        memcpy(ok, nok, (size_t)dp * dp);
        free(nok);
    }
    for (int j = 0; j < dp; j++)
        for (int i = 0; i < dp; i++) {
            int i0 = i > 0 ? i - 1 : i, i1 = i < dp - 1 ? i + 1 : i, j0 = j > 0 ? j - 1 : j, j1 = j < dp - 1 ? j + 1 : j;
            gx[j * dp + i] = (float)((w[j * dp + i1] - w[j * dp + i0]) / (i1 - i0) * h);
            gy[j * dp + i] = (float)((w[j1 * dp + i] - w[j0 * dp + i]) / (j1 - j0) * h);
        }
    free(w);
    free(ok);
    return 0;
}

static double bil(const float *a, int dp, double fx, double fy)
{
    int x0 = (int)floor(fx), y0 = (int)floor(fy);
    if (x0 < 0) x0 = 0;
    if (y0 < 0) y0 = 0;
    if (x0 > dp - 2) x0 = dp - 2;
    if (y0 > dp - 2) y0 = dp - 2;
    double tx = fx - x0, ty = fy - y0;
    if (tx < 0) tx = 0;
    if (tx > 1) tx = 1;
    if (ty < 0) ty = 0;
    if (ty > 1) ty = 1;
    const float *p = a + (size_t)y0 * dp + x0;
    return (1 - tx) * (1 - ty) * p[0] + tx * (1 - ty) * p[1] + (1 - tx) * ty * p[dp] + tx * ty * p[dp + 1];
}

/* Una prueba vista en la pupila (girada 180°, como el frente de onda). Geometría de rayos: el rayo que sale del punto
 * x̂ de la pupila cruza el plano a δ del foco en −x̂·δ/(2N) − 2Nλ·∂W/∂x̂ (δ > 0 afuera del foco, W en ondas): con la
 * red de Ronchi pasa o no según la línea; con la cuchilla de Foucault en el foco, la fracción de la imagen de la
 * estrella (una gaussiana de σ = 0,42 λN) que queda del lado abierto. */
static void pupil_test(cairo_t *cr, double x, double y, double side, const Sim *s, const float *gx, const float *gy,
                       int foucault, double delta, double lpmm, const DrawOpts *o, const Pal *p)
{
    int S = (int)side, dp = s->pup.dp;
    if (S < 8) return;
    double N = sim_fratio(s), lam = s->lambda_nm * 1e-6, sig = 0.42 * lam * N, h = dp / 2.0;
    cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, S, S);
    unsigned char *d = cairo_image_surface_get_data(sf);
    int stride = cairo_image_surface_get_stride(sf);
    cairo_surface_flush(sf);
    const int SS = 3;
    for (int j = 0; j < S; j++) {
        uint32_t *row = (uint32_t *)(d + (size_t)j * stride);
        for (int i = 0; i < S; i++) {
            double acc = 0, am = 0;
            for (int b = 0; b < SS; b++)
                for (int a = 0; a < SS; a++) {
                    /* girado 180° */
                    double fx = (S - (i + (a + 0.5) / SS)) / S * dp - 0.5, fy = (S - (j + (b + 0.5) / SS)) / S * dp - 0.5;
                    double xn = (fx + 0.5 - h) / h, yn = (fy + 0.5 - h) / h;
                    if (xn * xn + yn * yn > 1) continue;
                    double aq = bil(s->pup.amp, dp, fx, fy);
                    if (aq <= 0.02) continue;
                    double xg = -xn * delta / (2 * N) - 2 * N * lam * bil(gx, dp, fx, fy), v;
                    (void)gy;
                    if (foucault) v = 0.5 * erfc(-xg / (sig * M_SQRT2));
                    else v = cos(2 * M_PI * xg * lpmm) > 0 ? 1 : 0;
                    acc += aq * v;
                    am += aq;
                }
            if (am <= 0) { row[i] = 0; continue; }
            double v = acc / (SS * SS), al = am / (SS * SS);
            double r, g, bb;
            if (o->night) { r = 0.85 * v; g = 0.03 * v; bb = 0.02 * v; }
            else { r = 0.97 * v; g = 0.95 * v; bb = 0.88 * v; }
            /* premultiplicado (ningún canal por encima del alfa), sobre la mancha oscura de la pupila */
            if (al > 1) al = 1;
            double base = 0.08 * al, c[3] = { r + base, g + base, bb + base };
            uint32_t px = (uint32_t)(al * 255) << 24;
            for (int q = 0; q < 3; q++) {
                double cq = c[q] > al ? al : c[q];
                px |= (uint32_t)(cq * 255) << (16 - 8 * q);
            }
            row[i] = px;
        }
    }
    cairo_surface_mark_dirty(sf);
    cairo_set_source_rgb(cr, 0, 0, 0);
    cairo_rectangle(cr, floor(x), floor(y), S, S);
    cairo_fill(cr);
    cairo_set_source_surface(cr, sf, floor(x), floor(y));
    cairo_paint(cr);
    cairo_surface_destroy(sf);
    rgb(cr, p->grid, 1);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, floor(x) - 0.5, floor(y) - 0.5, S + 1, S + 1);
    cairo_stroke(cr);
}

static void view_ronchi(cairo_t *cr, double W, double H, const Sim *s, const DrawOpts *o, const Pal *p)
{
    char buf[512], sl[200];
    scope_line(s, sl, sizeof sl);
    double lp = o->ronchi_lpmm > 0.1 ? o->ronchi_lpmm : 4, bands = o->ronchi_bands > 0.5 ? o->ronchi_bands : 4;
    double N = sim_fratio(s), delta = bands * N / lp;      /* la pupila mide δ/N en la red: bands líneas */
    char *esc = g_markup_escape_text(sl, -1);
    snprintf(buf, sizeof buf, _("<b>Ronchi y Foucault</b>   %s"), esc);
    g_free(esc);
    caption(cr, buf, 16, 22, p);
    snprintf(buf, sizeof buf, _("Red de %.1f líneas/mm a ±%.1f mm del foco (%.0f líneas en la pupila); la cuchilla, en el "
                                "foco. Rayos geométricos a %.0f nm, sin la atmósfera."), lp, delta, bands, s->lambda_nm);
    double m = 16, gap = 18, top = 66 + wrap2(cr, buf, 16, 40, W - 32, p);
    double side = fmin((W - 2 * m - 2 * gap) / 3, (H - top - 2 * 44) / 2);
    if (side < 30) return;
    double x0 = (W - 3 * side - 2 * gap) / 2;
    int dp = s->pup.dp;
    float *gx = malloc(sizeof(float) * dp * dp * 2);
    if (!gx) return;
    float *gy = gx + dp * dp;
    const char *rows[2] = { _("Este telescopio"), _("Perfecto, con la misma pupila") };
    for (int r = 0; r < 2; r++) {
        double y = top + r * (side + 44);
        rgb(cr, p->gold, 1);
        dr_text(cr, FONT_TITLE, rows[r], x0, y - 8, 0);
        if (test_slopes(s, r, gx, gy)) break;
        for (int c = 0; c < 3; c++) {
            double x = x0 + c * (side + gap);
            pupil_test(cr, x, y, side, s, gx, gy, c == 1, c == 0 ? -delta : c == 2 ? delta : 0, lp, o, p);
            rgb(cr, p->dim, 1);
            if (side < 190) {      /* angosto (el PDF): rótulos cortos */
                if (c == 0) snprintf(buf, sizeof buf, _("Ronchi −%.1f mm"), delta);
                else if (c == 1) snprintf(buf, sizeof buf, "%s", _("Foucault"));
                else snprintf(buf, sizeof buf, _("Ronchi +%.1f mm"), delta);
            } else if (c == 0) snprintf(buf, sizeof buf, _("Ronchi adentro del foco (−%.1f mm)"), delta);
            else if (c == 1) snprintf(buf, sizeof buf, "%s", _("Foucault en el foco"));
            else snprintf(buf, sizeof buf, _("Ronchi afuera del foco (+%.1f mm)"), delta);
            dr_text(cr, FONT_SMALL, buf, x + side / 2, y + side + 15, 1);
        }
    }
    free(gx);
}

void draw_view(cairo_t *cr, double W, double H, const Sim *s, const DrawOpts *o)
{
    Pal p = palette(o->print ? 2 : o->night);
    caption_w = W;
    rgb(cr, p.bg, 1);
    cairo_paint(cr);
    if (!s || !s->ok) {
        rgb(cr, p.dim, 1);
        dr_text(cr, FONT, _("Calculando…"), W / 2, H / 2, 1);
        return;
    }
    switch (o->view) {
    case V_FOCUS: view_focus(cr, W, H, s, o, &p); break;
    case V_WAVE: view_wave(cr, W, H, s, o, &p); break;
    case V_MTF: view_mtf(cr, W, H, s, o, &p); break;
    case V_EE: view_ee(cr, W, H, s, o, &p); break;
    case V_RONCHI: view_ronchi(cr, W, H, s, o, &p); break;
    default: view_startest(cr, W, H, s, o, &p); break;
    }
}

void draw_sim_thumb(cairo_t *cr, double size, const Sim *s, int night)
{
    DrawOpts o;
    draw_opts_default(&o);
    o.night = night;
    o.gamma = 0.7;
    Pal p = palette(night);
    if (!s->ok) return;
    Pic P = pic(s, SI_EXTRA);
    star(cr, 0, 0, size, &P, 4 * s->defocus + 3, &o, &p);
}

void draw_pupil(cairo_t *cr, double cx, double cy, double r, const TsScope *sc, int night)
{
    Pal p = palette(night);
    cairo_save(cr);
    cairo_new_path(cr);
    rgb(cr, p.star, night ? 0.9 : 0.85);
    cairo_arc(cr, cx, cy, r, 0, 2 * M_PI);
    cairo_fill(cr);
    rgb(cr, p.bg, 1);
    if (sc->obstruction > 0) { cairo_arc(cr, cx, cy, r * sc->obstruction, 0, 2 * M_PI); cairo_fill(cr); }
    if (sc->vanes > 0 && sc->aperture > 0) {
        double w = fmax(sc->vane_mm / sc->aperture * 2 * r, 0.8);
        cairo_set_line_width(cr, w);
        for (int k = 0; k < sc->vanes; k++) {
            double step = sc->vanes == 2 ? 180 : 360.0 / sc->vanes, a = (sc->vane_angle + k * step) * M_PI / 180;
            cairo_move_to(cr, cx, cy);
            cairo_line_to(cr, cx + r * cos(a), cy + r * sin(a));
            cairo_stroke(cr);
        }
    }
    rgb(cr, p.gold, 1);
    cairo_set_line_width(cr, 1);
    cairo_arc(cr, cx, cy, r, 0, 2 * M_PI);
    cairo_stroke(cr);
    cairo_restore(cr);
}

/* ---------- el ajuste del star test ---------- */

/* Una imagen del ajuste (c×c) en un cuadrado: mode 0 brillo (con el estiramiento de la vista), 1 diferencia
 * (colores del frente de onda, ±lim). */
static void crop_img(cairo_t *cr, double x, double y, double side, const float *img, int c, int mode, double lim,
                     const DrawOpts *o, const Pal *p)
{
    int S = (int)side;
    if (S < 8 || !img) return;
    cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, S, S);
    unsigned char *d = cairo_image_surface_get_data(sf);
    int stride = cairo_image_surface_get_stride(sf);
    double mx = 0;
    for (int k = 0; k < c * c; k++) if (img[k] > mx) mx = img[k];
    if (mx <= 0) mx = 1;
    cairo_surface_flush(sf);
    for (int j = 0; j < S; j++) {
        uint32_t *row = (uint32_t *)(d + (size_t)j * stride);
        for (int i = 0; i < S; i++) {
            double u = (i + 0.5) / S * c - 0.5, v = (j + 0.5) / S * c - 0.5;
            double val = 0;
            int x0 = (int)floor(u), y0 = (int)floor(v);
            if (x0 >= 0 && y0 >= 0 && x0 < c - 1 && y0 < c - 1) {
                double tx = u - x0, ty = v - y0;
                const float *q = img + (size_t)y0 * c + x0;
                val = (1 - tx) * (1 - ty) * q[0] + tx * (1 - ty) * q[1] + (1 - tx) * ty * q[c] + tx * ty * q[c + 1];
            }
            double r, g, b;
            if (mode == 0) {
                double t = stretch(val / mx, o);
                r = t * p->star[0]; g = t * p->star[1]; b = t * p->star[2];
            } else {
                wave_color(val / lim, o->night, &r, &g, &b);
            }
            row[i] = 0xFF000000u | ((uint32_t)(r * 255) << 16) | ((uint32_t)(g * 255) << 8) | (uint32_t)(b * 255);
        }
    }
    cairo_surface_mark_dirty(sf);
    cairo_set_source_surface(cr, sf, floor(x), floor(y));
    cairo_paint(cr);
    cairo_surface_destroy(sf);
    rgb(cr, p->grid, 1);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, floor(x) - 0.5, floor(y) - 0.5, S + 1, S + 1);
    cairo_stroke(cr);
}

/* El promedio por anillos de 1 px alrededor del centroide de ref (el dato), para dato y modelo. */
static int radial(const float *ref, const float *mod, int c, double *pd, double *pm, int nmax)
{
    double s = 0, sx = 0, sy = 0;
    for (int y = 0; y < c; y++)
        for (int x = 0; x < c; x++) { double v = ref[(size_t)y * c + x]; s += v; sx += v * x; sy += v * y; }
    if (s <= 0) return 0;
    double cx = sx / s, cy = sy / s;
    int n = c / 2 < nmax ? c / 2 : nmax;
    int *cnt = calloc((size_t)n, sizeof(int));
    if (!cnt) return 0;
    for (int k = 0; k < n; k++) pd[k] = pm[k] = 0;
    for (int y = 0; y < c; y++)
        for (int x = 0; x < c; x++) {
            int k = (int)hypot(x - cx, y - cy);
            if (k >= n) continue;
            pd[k] += ref[(size_t)y * c + x];
            pm[k] += mod[(size_t)y * c + x];
            cnt[k]++;
        }
    for (int k = 0; k < n; k++) if (cnt[k]) { pd[k] /= cnt[k]; pm[k] /= cnt[k]; }
    free(cnt);
    return n;
}

void draw_message(cairo_t *cr, double W, double H, const char *markup, const DrawOpts *o)
{
    Pal p = palette(o->print ? 2 : o->night);
    rgb(cr, p.bg, 1);
    cairo_paint(cr);
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(FONT);
    pango_layout_set_font_description(ly, fd);
    pango_font_description_free(fd);
    pango_layout_set_markup(ly, markup, -1);
    pango_layout_set_width(ly, (int)(fmin(W - 40, 560) * PANGO_SCALE));
    pango_layout_set_alignment(ly, PANGO_ALIGN_CENTER);
    int w, h;
    pango_layout_get_pixel_size(ly, &w, &h);
    rgb(cr, p.dim, 1);
    cairo_move_to(cr, (W - w) / 2, (H - h) / 2);
    pango_cairo_show_layout(cr, ly);
    g_object_unref(ly);
}

double draw_fit_height(double W)
{
    double m = 16, gap = 14, gw = fmax(W * 0.26, 180);
    double side = (W - 2 * m - 3 * gap - gw) / 3;
    return 58 + 2 * side + 44 + 44;
}

void draw_fit(cairo_t *cr, double W, double H, const TsStResult *r, const char *headline, const DrawOpts *o)
{
    Pal p = palette(o->print ? 2 : o->night);
    caption_w = W;
    if (!r || !r->ok || !r->dex || !r->mex) {
        draw_message(cr, W, H, _("Todavía no hay ajuste.\nElegí la imagen extrafocal y la intrafocal (o dos videos SER) a la "
                                 "derecha y apretá <b>Analizar</b>."), o);
        return;
    }
    rgb(cr, p.bg, 1);
    cairo_paint(cr);
    caption(cr, headline ? headline : "", 16, 22, &p);
    int c = r->crop;
    double m = 16, gap = 14, top = 58, rowgap = 44;
    double gw = fmax(W * 0.26, 180);                   /* el gráfico de perfiles, a la derecha */
    double side = fmin((W - 2 * m - 3 * gap - gw) / 3, (H - top - rowgap - 40) / 2);
    if (side < 40) { gw = 0; side = fmin((W - 2 * m - 2 * gap) / 3, (H - top - rowgap - 40) / 2); }
    if (side < 30) return;
    const float *dat[2] = { r->dex, r->din }, *mod[2] = { r->mex, r->min };
    const char *rows[2] = { _("Extrafocal"), _("Intrafocal") };
    double w20[2] = { r->p[0], r->p[1] };
    /* la diferencia se dibuja con el mismo tope en las dos filas: el 98 % de |dato − modelo| */
    double lim = 0.05;
    {
        size_t n = (size_t)c * c, k2 = 0;
        float *t = malloc(sizeof(float) * 2 * n);
        if (t) {
            for (int q = 0; q < 2; q++) for (size_t k = 0; k < n; k++) t[k2++] = fabsf(dat[q][k] - mod[q][k]);
            /* el percentil a ojo: el máximo de los que no son el 2 % más alto, por histograma */
            int hist[200] = { 0 };
            float mx = 0;
            for (size_t k = 0; k < k2; k++) if (t[k] > mx) mx = t[k];
            if (mx > 0) {
                for (size_t k = 0; k < k2; k++) { int b = (int)(t[k] / mx * 199); hist[b]++; }
                size_t acc = 0;
                for (int b = 0; b < 200; b++) { acc += hist[b]; if (acc >= 0.98 * k2) { lim = (b + 1) / 200.0 * mx; break; } }
            }
            free(t);
        }
        if (lim < 0.02) lim = 0.02;
    }
    float *diff = malloc(sizeof(float) * (size_t)c * c);
    double pd[2][512], pm[2][512];
    int np[2] = { 0, 0 };
    for (int q = 0; q < 2; q++) {
        double y = top + q * (side + rowgap);
        rgb(cr, p.gold, 1);
        char buf[256];
        snprintf(buf, sizeof buf, _("%s: W20 %.2f ondas"), rows[q], w20[q]);
        dr_text(cr, FONT_TITLE, buf, m, y - 8, 0);
        const char *cols[3] = { side > 200 ? _("la imagen") : _("imagen"), side > 200 ? _("el modelo ajustado") : _("modelo"), NULL };
        for (int k = 0; k < 3; k++) {
            double x = m + k * (side + gap);
            if (k < 2) crop_img(cr, x, y, side, k ? mod[q] : dat[q], c, 0, 0, o, &p);
            else if (diff) {
                for (size_t i = 0; i < (size_t)c * c; i++) diff[i] = dat[q][i] - mod[q][i];
                crop_img(cr, x, y, side, diff, c, 1, lim, o, &p);
            }
            rgb(cr, p.dim, 1);
            if (k == 2) snprintf(buf, sizeof buf, side > 200 ? _("imagen − modelo (±%.0f %% del pico)") : _("diferencia (±%.0f %%)"), 100 * lim);
            dr_text(cr, FONT_SMALL, k < 2 ? cols[k] : buf, x + side / 2, y + side + 15, 1);
        }
        np[q] = radial(dat[q], mod[q], c, pd[q], pm[q], 512);
    }
    free(diff);
    rgb(cr, p.dim, 1);
    char buf[300];
    snprintf(buf, sizeof buf, _("recorte de %d × %d (binning %d: 1 px = %.2f µm en el foco primario)   ·   residuo %.4f"),
             c, c, r->bin, r->pix_eff, r->residual);
    dr_text(cr, FONT_SMALL, buf, m, top + 2 * side + rowgap + 30, 0);
    /* los perfiles radiales */
    if (gw > 0 && np[0] > 2) {
        double gx = m + 3 * (side + gap) + 40, gww = W - gx - m - 6;
        for (int q = 0; q < 2; q++) {
            double y = top + q * (side + rowgap);
            double ymax = 0;
            for (int k = 0; k < np[q]; k++) ymax = fmax(ymax, fmax(pd[q][k], pm[q][k]));
            Graph g = { gx, y, gww, side - 12, 0, np[q] * r->bin, 0, ymax > 0 ? ymax * 1.05 : 1 };
            graph_axes(cr, &g, q ? _("radio, px de la cámara") : "", "", &p);
            for (int pass = 0; pass < 2; pass++) {
                const double *v = pass ? pm[q] : pd[q];
                double dash[] = { 4, 3 };
                if (pass) { rgb(cr, p.gold, 1); cairo_set_line_width(cr, 1.3); cairo_set_dash(cr, dash, 2, 0); }
                else { rgb(cr, o->print ? p.ink : p.star, 1); cairo_set_line_width(cr, 1.6); }
                for (int k = 0; k < np[q]; k++) {
                    double X = GX(&g, (k + 0.5) * r->bin), Y = GY(&g, v[k]);
                    if (!k) cairo_move_to(cr, X, Y); else cairo_line_to(cr, X, Y);
                }
                cairo_stroke(cr);
                cairo_set_dash(cr, NULL, 0, 0);
            }
            rgb(cr, p.gold, 1);
            dr_text(cr, FONT_TITLE, _("Perfil radial"), gx, y - 8, 0);
        }
        double ly = top + side + 22, dash[] = { 4, 3 };        /* entre los dos gráficos: el de arriba no tiene rótulo */
        legend(cr, gx, ly, o->print ? p.ink : p.star, 1.6, NULL, 0, _("imagen"), &p);
        legend(cr, gx + (gww > 200 ? 90 : 72), ly, p.gold, 1.3, dash, 2, _("modelo"), &p);
    }
}

void draw_fit_thumb(cairo_t *cr, double size, const TsStResult *r)
{
    DrawOpts o;
    draw_opts_default(&o);
    o.gamma = 0.7;
    Pal p = palette(0);
    rgb(cr, p.bg, 1);
    cairo_paint(cr);
    if (r && r->dex) crop_img(cr, 0, 0, size, r->dex, r->crop, 0, 0, &o, &p);
}

/* ---------- la medición de seeing ---------- */

/* Ejes logarítmicos (décadas) en x y/o y. Los límites del Graph son los logaritmos en base 10. */
static void log_axes(cairo_t *cr, const Graph *g, int xlog, int ylog, const char *xlabel, const char *ylabel, const Pal *p)
{
    char s[32];
    cairo_set_line_width(cr, 1);
    for (int pass = 0; pass < 2; pass++) {
        int lg = pass ? ylog : xlog;
        double a = pass ? g->y0 : g->x0, b = pass ? g->y1 : g->x1;
        if (lg) {
            for (int dd = (int)floor(a); dd <= (int)ceil(b); dd++)
                for (int m = 1; m < 10; m++) {
                    double v = dd + log10(m);
                    if (v < a - 1e-9 || v > b + 1e-9) continue;
                    rgb(cr, p->grid, m == 1 ? 1 : 0.45);
                    if (pass) { cairo_move_to(cr, g->gx, floor(GY(g, v)) + 0.5); cairo_line_to(cr, g->gx + g->gw, floor(GY(g, v)) + 0.5); }
                    else { cairo_move_to(cr, floor(GX(g, v)) + 0.5, g->gy); cairo_line_to(cr, floor(GX(g, v)) + 0.5, g->gy + g->gh); }
                    cairo_stroke(cr);
                    /* las décadas; si el rango es corto, también 2 y 5 */
                    if (m != 1 && !((m == 2 || m == 5) && b - a < 1.6)) continue;
                    rgb(cr, p->dim, 1);
                    double val = m * pow(10, dd);
                    if (dd >= 0 && dd <= 4) snprintf(s, sizeof s, "%.0f", val);
                    else if (dd < 0 && dd >= -4) snprintf(s, sizeof s, "%.*f", -dd, val);
                    else if (m == 1) snprintf(s, sizeof s, "10<sup>%d</sup>", dd);
                    else snprintf(s, sizeof s, "%d·10<sup>%d</sup>", m, dd);
                    if (pass) dr_text(cr, FONT_SMALL, s, g->gx - 5, GY(g, v) + 4, 2);
                    else dr_text(cr, FONT_SMALL, s, GX(g, v), g->gy + g->gh + 14, 1);
                }
        } else {
            double st = nice_step(b - a, pass ? (int)fmax(2, g->gh / 30) : (int)fmax(2, fmin(6, g->gw / 60)));
            for (double t = ceil(a / st) * st; t <= b + 1e-9; t += st) {
                rgb(cr, p->grid, 1);
                if (pass) { cairo_move_to(cr, g->gx, floor(GY(g, t)) + 0.5); cairo_line_to(cr, g->gx + g->gw, floor(GY(g, t)) + 0.5); }
                else { cairo_move_to(cr, floor(GX(g, t)) + 0.5, g->gy); cairo_line_to(cr, floor(GX(g, t)) + 0.5, g->gy + g->gh); }
                cairo_stroke(cr);
                rgb(cr, p->dim, 1);
                fmt(t, st, s, sizeof s);
                if (pass) dr_text(cr, FONT_SMALL, s, g->gx - 5, GY(g, t) + 4, 2);
                else dr_text(cr, FONT_SMALL, s, GX(g, t), g->gy + g->gh + 14, 1);
            }
        }
    }
    rgb(cr, p->dim, 1);
    if (xlabel) dr_text(cr, FONT_SMALL, xlabel, g->gx + g->gw / 2, g->gy + g->gh + 29, 1);
    if (ylabel) dr_text(cr, FONT_SMALL, ylabel, g->gx, g->gy - 6, 0);
}

static void panel_title(cairo_t *cr, double x, double y, const char *t, const Pal *p)
{
    rgb(cr, p->gold, 1);
    dr_text(cr, FONT_TITLE, t, x, y + 13, 0);
}

static void panel_note(cairo_t *cr, double x, double y, double w, double h, const char *t, const Pal *p)
{
    rgb(cr, p->dim, 1);
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(FONT_SMALL);
    pango_layout_set_font_description(ly, fd);
    pango_font_description_free(fd);
    pango_layout_set_text(ly, t, -1);
    pango_layout_set_width(ly, (int)((w - 20) * PANGO_SCALE));
    pango_layout_set_alignment(ly, PANGO_ALIGN_CENTER);
    int pw, ph;
    pango_layout_get_pixel_size(ly, &pw, &ph);
    cairo_move_to(cr, x + 10, y + h / 2 - ph / 2.0);
    pango_cairo_show_layout(cr, ly);
    g_object_unref(ly);
}

/* el residuo del movimiento (sin la deriva), en ″ */
static double resid(const TsSeePlot *p, int i, int axis, double sc)
{
    return axis ? (p->y[i] - p->yt[i]) * sc : (p->x[i] - p->xt[i]) * sc;
}

static void sp_series(cairo_t *cr, double x, double y, double w, double h, const TsSeeResult *r, const TsSeePlot *p,
                      const DrawOpts *o, const Pal *pl, int drift)
{
    panel_title(cr, x, y, drift ? _("Posición medida y deriva ajustada") : _("El movimiento sin la deriva (la turbulencia)"), pl);
    if (p->nv < 2) return;
    double sc = r->scale_as, t0 = p->t[0], t1 = p->t[p->nv - 1];
    double lo = 1e300, hi = -1e300, mx = 0, my = 0;
    for (int i = 0; i < p->nv; i++) { mx += p->x[i]; my += p->y[i]; }
    mx /= p->nv; my /= p->nv;
    for (int i = 0; i < p->nv; i++)
        for (int a = 0; a < 2; a++) {
            double v = drift ? (a ? p->y[i] - my : p->x[i] - mx) * sc : resid(p, i, a, sc);
            if (v < lo) lo = v;
            if (v > hi) hi = v;
        }
    double pad = 0.08 * (hi - lo + 1e-9);
    Graph g = { x + 46, y + 34, w - 46 - 12, h - 34 - 40, t0, t1 > t0 ? t1 : t0 + 1, lo - pad, hi + pad };
    if (g.gw < 60 || g.gh < 30) return;
    /* los tramos excluidos */
    for (int k = 0; k < r->nexcl && r->fps > 0; k++) {
        double a = fmax(r->excl[k][0], t0), b = fmin(r->excl[k][1], t1);
        if (b <= a) continue;
        rgb(cr, pl->grid, 0.6);
        cairo_rectangle(cr, GX(&g, a), g.gy, GX(&g, b) - GX(&g, a), g.gh);
        cairo_fill(cr);
    }
    graph_axes(cr, &g, r->fps > 0 ? _("tiempo (s)") : _("cuadro"), _("″"), pl);
    const double *col[2] = { pl->cyan, pl->orange };
    int stride = p->nv / 3000 + 1;
    for (int a = 0; a < 2; a++) {
        rgb(cr, col[a], drift ? 0.9 : 0.75);
        cairo_set_line_width(cr, 0.8);
        int first = 1;
        for (int i = 0; i < p->nv; i += stride) {
            double v = drift ? (a ? p->y[i] - my : p->x[i] - mx) * sc : resid(p, i, a, sc);
            double X = GX(&g, p->t[i]), Y = GY(&g, v);
            if (first || (i >= stride && p->t[i] - p->t[i - stride] > 0.5 * (t1 - t0) / 20)) cairo_move_to(cr, X, Y); else cairo_line_to(cr, X, Y);
            first = 0;
        }
        cairo_stroke(cr);
        if (drift) {
            rgb(cr, o->print ? pl->ink : pl->star, 1);
            cairo_set_line_width(cr, 1.6);
            first = 1;
            for (int i = 0; i < p->nv; i += stride) {
                double v = (a ? p->yt[i] - my : p->xt[i] - mx) * sc;
                double X = GX(&g, p->t[i]), Y = GY(&g, v);
                if (first || (i >= stride && p->t[i] - p->t[i - stride] > 0.5 * (t1 - t0) / 20)) cairo_move_to(cr, X, Y); else cairo_line_to(cr, X, Y);
                first = 0;
            }
            cairo_stroke(cr);
        }
    }
    double lx = g.gx + g.gw - 200, ly = y + 13;
    legend(cr, lx, ly, pl->cyan, 1.5, NULL, 0, "x", pl);
    legend(cr, lx + 70, ly, pl->orange, 1.5, NULL, 0, "y", pl);
    if (drift) legend(cr, lx + 140, ly, o->print ? pl->ink : pl->star, 1.6, NULL, 0, _("deriva"), pl);
    else {
        char b[80];
        snprintf(b, sizeof b, "σ %.2f″", r->sigma_used);
        rgb(cr, pl->dim, 1);
        dr_text(cr, FONT_SMALL, b, lx + 140, ly, 0);
    }
}

static void sp_scatter(cairo_t *cr, double x, double y, double w, double h, const TsSeeResult *r, const TsSeePlot *p,
                       const DrawOpts *o, const Pal *pl)
{
    char b[160];
    snprintf(b, sizeof b, _("Dispersión  σx %.2f″  σy %.2f″"), r->sigma_x, r->sigma_y);
    panel_title(cr, x, y, b, pl);
    if (p->nv < 2) return;
    double sc = r->scale_as, lim = 3.2 * fmax(r->sigma_x, r->sigma_y);
    if (!(lim > 0)) lim = 1;
    double side = fmin(w - 50, h - 34 - 40);
    if (side < 40) return;
    Graph g = { x + 40 + (w - 50 - side) / 2, y + 34, side, side, -lim, lim, -lim, lim };
    graph_axes(cr, &g, _("Δx (″)"), "", pl);
    int stride = p->nv / 4000 + 1;
    rgb(cr, o->print ? pl->ink : pl->star, o->print ? 0.35 : 0.45);
    for (int i = 0; i < p->nv; i += stride) {
        double X = resid(p, i, 0, sc), Y = resid(p, i, 1, sc);
        if (fabs(X) > lim || fabs(Y) > lim) continue;
        cairo_rectangle(cr, GX(&g, X) - 0.8, GY(&g, Y) - 0.8, 1.6, 1.6);
    }
    cairo_fill(cr);
    /* la elipse de 1 y 2 sigma con la covarianza */
    double sxx = 0, syy = 0, sxy = 0;
    for (int i = 0; i < p->nv; i++) { double a = resid(p, i, 0, sc), c = resid(p, i, 1, sc); sxx += a * a; syy += c * c; sxy += a * c; }
    sxx /= p->nv; syy /= p->nv; sxy /= p->nv;
    double tr = sxx + syy, det = sxx * syy - sxy * sxy, disc = sqrt(fmax(tr * tr / 4 - det, 0));
    double l1 = tr / 2 + disc, l2 = fmax(tr / 2 - disc, 0), th = 0.5 * atan2(2 * sxy, sxx - syy);
    for (int k = 1; k <= 2; k++) {
        rgb(cr, pl->gold, 1);
        cairo_set_line_width(cr, 1.2);
        for (int q = 0; q <= 72; q++) {
            double a = 2 * M_PI * q / 72, ex = k * sqrt(l1) * cos(a), ey = k * sqrt(l2) * sin(a);
            double X = ex * cos(th) - ey * sin(th), Y = ex * sin(th) + ey * cos(th);
            if (q) cairo_line_to(cr, GX(&g, X), GY(&g, Y)); else cairo_move_to(cr, GX(&g, X), GY(&g, Y));
        }
        cairo_stroke(cr);
    }
}

static void sp_sf(cairo_t *cr, double x, double y, double w, double h, const TsSeeResult *r, const TsSeePlot *p,
                  const DrawOpts *o, const Pal *pl)
{
    panel_title(cr, x, y, _("Función de estructura temporal"), pl);
    if (p->nsf < 3) {
        char b[300];
        if (r->fps > 0)
            snprintf(b, sizeof b, _("Con %.0f fps los cuadros consecutivos son casi independientes: no hay función de estructura "
                                    "(ni V ni τ0)."), r->fps);
        else snprintf(b, sizeof b, "%s", _("Sin fps ni marcas de tiempo no hay análisis temporal."));
        panel_note(cr, x, y + 20, w, h - 20, b, pl);
        return;
    }
    double xa = 1e300, xb = -1e300, ya = 1e300, yb = -1e300;
    for (int i = 0; i < p->nsf; i++) {
        double t = log10(1000 * p->sf_tau[i]);
        xa = fmin(xa, t); xb = fmax(xb, t);
        double v1 = log10(fmax(p->sf_D[i], 1e-9)), v2 = log10(fmax(p->sf_model[i], 1e-9));
        ya = fmin(ya, fmin(v1, v2)); yb = fmax(yb, fmax(v1, v2));
    }
    Graph g = { x + 46, y + 34, w - 46 - 12, h - 34 - 40, xa - 0.05, xb + 0.05, ya - 0.1, yb + 0.1 };
    if (g.gw < 60 || g.gh < 30) return;
    log_axes(cr, &g, 1, 1, _("desfase τ (ms)"), _("D(τ) por eje (″²)"), pl);
    rgb(cr, pl->gold, 1);
    cairo_set_line_width(cr, 1.5);
    for (int i = 0; i < p->nsf; i++) {
        double X = GX(&g, log10(1000 * p->sf_tau[i])), Y = GY(&g, log10(fmax(p->sf_model[i], 1e-9)));
        if (i) cairo_line_to(cr, X, Y); else cairo_move_to(cr, X, Y);
    }
    cairo_stroke(cr);
    rgb(cr, o->print ? pl->ink : pl->star, 1);
    for (int i = 0; i < p->nsf; i++) {
        cairo_new_sub_path(cr);
        cairo_arc(cr, GX(&g, log10(1000 * p->sf_tau[i])), GY(&g, log10(fmax(p->sf_D[i], 1e-9))), 2.2, 0, 2 * M_PI);
    }
    cairo_fill(cr);
    char b[120];
    if (!isnan(r->V)) snprintf(b, sizeof b, _("modelo: r0 %.1f cm, V %.1f m/s"), 100 * r->r0_C, r->V);
    else snprintf(b, sizeof b, "%s", _("modelo (V no determinado)"));
    legend(cr, g.gx + 8, g.gy + 14, pl->gold, 1.5, NULL, 0, b, pl);      /* arriba a la izquierda: ahí no hay puntos */
}

static void sp_psd(cairo_t *cr, double x, double y, double w, double h, const TsSeeResult *r, const TsSeePlot *p,
                   const DrawOpts *o, const Pal *pl)
{
    panel_title(cr, x, y, _("Espectro del movimiento"), pl);
    if (p->npsd < 4) { panel_note(cr, x, y + 20, w, h - 20, _("Sin fps ni marcas de tiempo no hay espectro."), pl); return; }
    double ya = 1e300, yb = -1e300;
    for (int i = 1; i < p->npsd; i++) { double v = log10(fmax(p->psd_P[i], 1e-12)); ya = fmin(ya, v); yb = fmax(yb, v); }
    Graph g = { x + 46, y + 34, w - 46 - 12, h - 34 - 40, log10(p->psd_f[1]), log10(p->psd_f[p->npsd - 1]), ya - 0.2, yb + 0.2 };
    if (g.gw < 60 || g.gh < 30) return;
    log_axes(cr, &g, 1, 1, _("frecuencia (Hz)"), _("″²/Hz"), pl);
    for (int k = 0; k < r->nvib; k++) {
        rgb(cr, pl->orange, 0.9);
        double dash[] = { 3, 3 };
        cairo_set_dash(cr, dash, 2, 0);
        cairo_set_line_width(cr, 1);
        double X = GX(&g, log10(r->vib[k]));
        cairo_move_to(cr, X, g.gy); cairo_line_to(cr, X, g.gy + g.gh);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
        char b[32];
        snprintf(b, sizeof b, "%.1f Hz", r->vib[k]);
        dr_text(cr, FONT_SMALL, b, X + 3, g.gy + 12 + 12 * k, 0);
    }
    rgb(cr, o->print ? pl->ink : pl->star, 1);
    cairo_set_line_width(cr, 1.3);
    for (int i = 1; i < p->npsd; i++) {
        double X = GX(&g, log10(p->psd_f[i])), Y = GY(&g, log10(fmax(p->psd_P[i], 1e-12)));
        if (i > 1) cairo_line_to(cr, X, Y); else cairo_move_to(cr, X, Y);
    }
    cairo_stroke(cr);
}

static void sp_stacks(cairo_t *cr, double x, double y, double w, double h, const TsSeeResult *r, const TsSeePlot *p,
                      const DrawOpts *o, const Pal *pl)
{
    panel_title(cr, x, y, _("Apilados"), pl);
    if (p->nstack < 8 || !p->saa || !p->le) return;
    double gap = 14, side = fmin((w - 3 * gap) / 2, h - 34 - 34);
    if (side < 30) return;
    double x0 = x + (w - 2 * side - gap) / 2;
    DrawOpts q = *o;
    q.stretch = ST_GAMMA;
    q.gamma = 0.5;
    const float *im[2] = { p->saa, p->le };
    char b[2][120];
    snprintf(b[0], sizeof b[0], "%s", side > 160 ? _("exposición corta (cuadros centrados)") : _("exp. corta"));
    snprintf(b[1], sizeof b[1], "%s", side > 160 ? _("exposición larga (sin la deriva)") : _("exp. larga"));
    double r0s[2] = { r->r0_Dse, r->r0_Dle };
    for (int k = 0; k < 2; k++) {
        double xx = x0 + k * (side + gap), yy = y + 30;
        /* se muestra el centro: ±6 λ/D o el apilado entero */
        int S = p->nstack, c = (int)fmin(S, fmax(16, 2 * ceil(6 * r->lod_px) + 1));
        float *sub = malloc(sizeof(float) * (size_t)c * c);
        if (!sub) continue;
        for (int j = 0; j < c; j++)
            for (int i = 0; i < c; i++) sub[(size_t)j * c + i] = im[k][(size_t)(j + (S - c) / 2) * S + i + (S - c) / 2];
        crop_img(cr, xx, yy, side, sub, c, 0, 0, &q, pl);
        free(sub);
        /* el primer anillo oscuro de Airy */
        rgb(cr, pl->gold, 0.6);
        double dash[] = { 3, 3 };
        cairo_set_dash(cr, dash, 2, 0);
        cairo_set_line_width(cr, 0.8);
        cairo_new_path(cr);
        cairo_arc(cr, xx + side / 2, yy + side / 2, 1.22 * r->lod_px / c * side, 0, 2 * M_PI);
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
        rgb(cr, pl->dim, 1);
        dr_text(cr, FONT_SMALL, b[k], xx + side / 2, yy + side + 13, 1);
        if (isfinite(r0s[k])) {
            char t[80];
            snprintf(t, sizeof t, _("MTF: r0 %.1f cm"), 100 * r0s[k]);
            dr_text(cr, FONT_SMALL, t, xx + side / 2, yy + side + 26, 1);
        }
    }
}

static void sp_strehl(cairo_t *cr, double x, double y, double w, double h, const TsSeeResult *r, const TsSeePlot *p,
                      const DrawOpts *o, const Pal *pl)
{
    char b[160];
    snprintf(b, sizeof b, _("Strehl instantáneo  mediana %.2f, p90 %.2f"), r->strehl_med, r->strehl_p90);
    panel_title(cr, x, y, b, pl);
    if (p->nv < 2 || !p->strehl || !p->flux) return;
    double t0 = p->t[0], t1 = p->t[p->nv - 1];
    double fm = 0;
    for (int i = 0; i < p->nv; i++) fm += p->flux[i];
    fm /= p->nv;
    double top = 1.4;
    Graph g = { x + 46, y + 34, w - 46 - 12, h - 34 - 40, t0, t1 > t0 ? t1 : t0 + 1, 0, top };
    if (g.gw < 60 || g.gh < 30) return;
    graph_axes(cr, &g, r->fps > 0 ? _("tiempo (s)") : _("cuadro"), "", pl);
    int stride = p->nv / 3000 + 1;
    rgb(cr, pl->cyan, 0.8);
    cairo_set_line_width(cr, 0.7);
    int first = 1;
    for (int i = 0; i < p->nv; i += stride) {
        double v = fmin(p->flux[i] / fm, top);
        if (first) cairo_move_to(cr, GX(&g, p->t[i]), GY(&g, v)); else cairo_line_to(cr, GX(&g, p->t[i]), GY(&g, v));
        first = 0;
    }
    cairo_stroke(cr);
    rgb(cr, o->print ? pl->ink : pl->star, 0.7);
    for (int i = 0; i < p->nv; i += stride) {
        double v = fmin(fmax(p->strehl[i], 0), top);
        cairo_rectangle(cr, GX(&g, p->t[i]) - 0.7, GY(&g, v) - 0.7, 1.4, 1.4);
    }
    cairo_fill(cr);
    double lx = g.gx + g.gw - 230, ly = g.gy + g.gh - 10;   /* abajo, donde no hay datos */
    legend(cr, lx, ly, o->print ? pl->ink : pl->star, 2, NULL, 0, _("Strehl"), pl);
    legend(cr, lx + 90, ly, pl->cyan, 1.2, NULL, 0, _("flujo / promedio"), pl);
}

void draw_seeing(cairo_t *cr, double W, double H, const TsSeeResult *r, const TsSeePlot *p, const char *headline,
                 const DrawOpts *o, int panel)
{
    Pal pl = palette(o->print ? 2 : o->night);
    caption_w = W;
    if (!r || !r->ok || !p) {
        draw_message(cr, W, H, _("Todavía no hay medición.\nElegí un video SER (o una carpeta de cuadros) de una estrella brillante, "
                                 "grabado con exposiciones de pocos milisegundos, y apretá <b>Analizar</b>."), o);
        return;
    }
    rgb(cr, pl.bg, 1);
    cairo_paint(cr);
    typedef void (*Fn)(cairo_t *, double, double, double, double, const TsSeeResult *, const TsSeePlot *, const DrawOpts *, const Pal *);
    if (panel >= 0) {
        switch (panel) {
        case SP_SERIES: sp_series(cr, 0, 0, W, H, r, p, o, &pl, 0); break;
        case SP_DRIFT: sp_series(cr, 0, 0, W, H, r, p, o, &pl, 1); break;
        case SP_SCATTER: sp_scatter(cr, 0, 0, W, H, r, p, o, &pl); break;
        case SP_SF: sp_sf(cr, 0, 0, W, H, r, p, o, &pl); break;
        case SP_PSD: sp_psd(cr, 0, 0, W, H, r, p, o, &pl); break;
        case SP_STACKS: sp_stacks(cr, 0, 0, W, H, r, p, o, &pl); break;
        default: sp_strehl(cr, 0, 0, W, H, r, p, o, &pl); break;
        }
        return;
    }
    caption(cr, headline ? headline : "", 16, 22, &pl);
    double top = 32, m = 8, avail = H - top - m;
    double h1 = avail * 0.30, h2 = avail * 0.36, h3 = avail - h1 - h2;
    sp_series(cr, m, top, W - 2 * m, h1, r, p, o, &pl, 0);
    double cw = (W - 2 * m) / 3;
    Fn row2[3] = { sp_scatter, sp_sf, sp_psd };
    for (int k = 0; k < 3; k++) row2[k](cr, m + k * cw, top + h1, cw, h2, r, p, o, &pl);
    sp_stacks(cr, m, top + h1 + h2, (W - 2 * m) * 0.45, h3, r, p, o, &pl);
    sp_strehl(cr, m + (W - 2 * m) * 0.45, top + h1 + h2, (W - 2 * m) * 0.55, h3, r, p, o, &pl);
}

void draw_seeing_thumb(cairo_t *cr, double size, const TsSeePlot *p)
{
    DrawOpts o;
    draw_opts_default(&o);
    o.gamma = 0.6;
    Pal pl = palette(0);
    rgb(cr, pl.bg, 1);
    cairo_paint(cr);
    if (p && p->saa && p->nstack > 8) {
        int S = p->nstack, c = S / 2 | 1;
        float *sub = malloc(sizeof(float) * (size_t)c * c);
        if (!sub) return;
        for (int j = 0; j < c; j++)
            for (int i = 0; i < c; i++) sub[(size_t)j * c + i] = p->saa[(size_t)(j + (S - c) / 2) * S + i + (S - c) / 2];
        crop_img(cr, 0, 0, size, sub, c, 0, 0, &o, &pl);
        free(sub);
    }
}

/* ---------- la ficha: la MTF ideal con y sin obstrucción ---------- */

void draw_mtf_compare(cairo_t *cr, double W, double H, double eps, const DrawOpts *o)
{
    Pal p = palette(o->print ? 2 : o->night);
    caption_w = W;
    rgb(cr, p.bg, 1);
    cairo_paint(cr);
    char b[200];
    if (eps > 0.005) snprintf(b, sizeof b, _("<b>MTF ideal</b>   con la obstrucción del %.0f %% y sin obstrucción"), 100 * eps);
    else snprintf(b, sizeof b, "%s", _("<b>MTF ideal</b>   abertura libre"));
    caption(cr, b, 16, 22, &p);
    Graph g = { 56, 44, W - 56 - 18, H - 44 - 46, 0, 1, 0, 1 };
    if (g.gw < 60 || g.gh < 40) return;
    graph_axes(cr, &g, _("frecuencia (fracción del corte D/λ)"), _("contraste"), &p);
    double dash[] = { 5, 4 };
    int p0 = eps > 0.005 ? 0 : 1;
    for (int pass = p0; pass < 2; pass++) {
        double e = pass ? eps : 0;
        if (pass) { rgb(cr, o->print ? p.ink : p.star, 1); cairo_set_line_width(cr, 2); }
        else { rgb(cr, p.gold, 1); cairo_set_line_width(cr, 1.3); cairo_set_dash(cr, dash, 2, 0); }
        for (int k = 0; k <= 200; k++) {
            double nu = k / 200.0, m = ts_mtf_annular(nu, e);
            if (k) cairo_line_to(cr, GX(&g, nu), GY(&g, m)); else cairo_move_to(cr, GX(&g, nu), GY(&g, m));
        }
        cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
    }
    if (p0) return;
    double lx = g.gx + g.gw - (g.gw < 450 ? 195 : 250), ly = g.gy + 18;
    snprintf(b, sizeof b, _("con obstrucción (%.0f %%)"), 100 * eps);
    legend(cr, lx, ly, o->print ? p.ink : p.star, 2, NULL, 0, b, &p);
    legend(cr, lx, ly + 16, p.gold, 1.3, dash, 2, _("abertura libre"), &p);
}

/* ---------- los sistemas ópticos ---------- */

void rt_lambda_rgb(double um, int night, double c[3])
{
    if (night) { c[0] = 0.55 + 0.4 * (um - 0.4) / 0.3; c[1] = 0.03; c[2] = 0.02; return; }
    double nm = um * 1000, r, g, b;
    if (nm < 440) { r = (440 - nm) / 60; g = 0; b = 1; }
    else if (nm < 490) { r = 0; g = (nm - 440) / 50; b = 1; }
    else if (nm < 510) { r = 0; g = 1; b = (510 - nm) / 20; }
    else if (nm < 580) { r = (nm - 510) / 70; g = 1; b = 0; }
    else if (nm < 645) { r = 1; g = (645 - nm) / 65; b = 0; }
    else { r = 1; g = 0; b = 0; }
    /* un poco más oscuros, para que se vean sobre blanco y sobre el fondo de la noche */
    c[0] = 0.15 + 0.8 * r; c[1] = 0.12 + 0.72 * g; c[2] = 0.15 + 0.8 * b;
}

static void lam_label(double um, char *b, size_t n)
{
    struct { double l; const char *s; } L[] = { { 0.4358343, "g" }, { 0.4861327, "F" }, { 0.5460740, "e" },
                                               { 0.5875618, "d" }, { 0.6562725, "C" } };
    for (size_t k = 0; k < sizeof L / sizeof *L; k++)
        if (fabs(um - L[k].l) < 2e-4) { snprintf(b, n, "%s %.1f nm", L[k].s, um * 1000); return; }
    snprintf(b, n, "%.1f nm", um * 1000);
}

static void rt_frame(cairo_t *cr, double x, double y, double w, double h, const Pal *p)
{
    rgb(cr, p->grid, 1);
    cairo_set_line_width(cr, 1);
    cairo_rectangle(cr, floor(x) + 0.5, floor(y) + 0.5, floor(w), floor(h));
    cairo_stroke(cr);
}

void draw_rt_layout(cairo_t *cr, double x, double y, double w, double h, const RtPlot *P, const DrawOpts *o)
{
    Pal p = palette(o->print ? 2 : o->night);
    const RtSystem *s = &P->sys;
    panel_title(cr, x + 8, y + 2, _("Corte"), &p);
    double top = y + 24, hh = h - 30;
    /* los límites: los vértices, el plano imagen y los rayos */
    double z0 = 1e300, z1 = -1e300, ymax = s->aperture / 2;
    for (int i = 0; i <= s->n; i++) { double z = rt_z_of(s, i); z0 = fmin(z0, z); z1 = fmax(z1, z); }
    z1 = fmax(z1, P->zimg); z0 = fmin(z0, P->zimg);
    double zin = z0 - 0.08 * (z1 - z0 + 1);
    z0 = zin;
    double semi[RT_MAXS];
    for (int i = 0; i < s->n; i++) {
        semi[i] = s->s[i].sd;
        if (semi[i] <= 0) {
            semi[i] = 0;
            for (int f = 0; f < 2; f++)
                for (int r = 0; r < RP_NRAY; r++)
                    if (P->lay_ok[f][r]) semi[i] = fmax(semi[i], fabs(P->lay[f][r][i + 1][1]));
            if (semi[i] <= 0) semi[i] = s->aperture / 2;
            semi[i] *= 1.04;
        }
        ymax = fmax(ymax, semi[i]);
    }
    double sx = (w - 20) / (z1 - z0), sy = (hh / 2 - 6) / ymax, sc = fmin(sx, sy * 6);
    double cx = x + 10 - z0 * sc, cy = top + hh / 2;
    double ysc = fmin(sy, sc * 6);
    /* el eje */
    rgb(cr, p.grid, 1);
    cairo_set_line_width(cr, 1);
    double dash[] = { 6, 4 };
    cairo_set_dash(cr, dash, 2, 0);
    cairo_move_to(cr, x + 4, cy); cairo_line_to(cr, x + w - 4, cy); cairo_stroke(cr);
    cairo_set_dash(cr, NULL, 0, 0);
    /* las lentes: entre una superficie con vidrio y la siguiente */
    for (int i = 0; i + 1 < s->n; i++) {
        const RtSurf *a = &s->s[i], *b = &s->s[i + 1];
        if (!a->glass[0] || !strcasecmp(a->glass, "MIRROR") || !strcasecmp(a->glass, "AIR")) continue;
        double za = rt_z_of(s, i), zb = rt_z_of(s, i + 1), sm = fmin(semi[i], semi[i + 1]);
        cairo_new_path(cr);
        for (int k = 0; k <= 40; k++) {
            double yy = -sm + 2 * sm * k / 40, z = 0;
            rt_sag(a, fabs(yy), &z);
            double X = cx + (za + z) * sc, Y = cy - yy * ysc;
            if (k) cairo_line_to(cr, X, Y); else cairo_move_to(cr, X, Y);
        }
        for (int k = 40; k >= 0; k--) {
            double yy = -sm + 2 * sm * k / 40, z = 0;
            rt_sag(b, fabs(yy), &z);
            cairo_line_to(cr, cx + (zb + z) * sc, cy - yy * ysc);
        }
        cairo_close_path(cr);
        cairo_set_source_rgba(cr, o->print ? 0.55 : 0.45, o->print ? 0.75 : 0.65, o->print ? 0.95 : 0.85, o->night ? 0.15 : 0.35);
        cairo_fill_preserve(cr);
        rgb(cr, p.cyan, 0.9);
        cairo_set_line_width(cr, 1);
        cairo_stroke(cr);
    }
    /* los rayos */
    for (int f = 0; f < 2; f++)
        for (int r = 0; r < RP_NRAY; r++) {
            if (!P->lay_ok[f][r]) continue;
            double c[3];
            if (f) memcpy(c, p.orange, sizeof c); else rt_lambda_rgb(s->wl[0], o->night, c);
            rgb(cr, c, 0.75);
            cairo_set_line_width(cr, 0.7);
            for (int i = 0; i <= s->n + 1; i++) {
                double X = cx + P->lay[f][r][i][2] * sc, Y = cy - P->lay[f][r][i][1] * ysc;
                if (i == 0) X = cx + zin * sc;
                if (i) cairo_line_to(cr, X, Y); else cairo_move_to(cr, X, Y);
            }
            cairo_stroke(cr);
        }
    /* las superficies */
    for (int i = 0; i < s->n; i++) {
        const RtSurf *f = &s->s[i];
        double zv = rt_z_of(s, i);
        int mir = !strcasecmp(f->glass, "MIRROR");
        cairo_new_path(cr);
        for (int k = 0; k <= 40; k++) {
            double yy = -semi[i] + 2 * semi[i] * k / 40, z = 0;
            rt_sag(f, fabs(yy), &z);
            double X = cx + (zv + z) * sc, Y = cy - yy * ysc;
            if (k) cairo_line_to(cr, X, Y); else cairo_move_to(cr, X, Y);
        }
        rgb(cr, mir ? p.ink : p.cyan, 1);
        cairo_set_line_width(cr, mir ? 2.6 : 1.2);
        cairo_stroke(cr);
    }
    /* el plano imagen */
    rgb(cr, p.gold, 1);
    cairo_set_line_width(cr, 1.4);
    double X = cx + P->zimg * sc;
    cairo_move_to(cr, X, cy - 12); cairo_line_to(cr, X, cy + 12); cairo_stroke(cr);
    char b[160];
    rgb(cr, p.dim, 1);
    snprintf(b, sizeof b, _("escala vertical × %.1f"), ysc / sc);
    if (ysc / sc > 1.05) dr_text(cr, FONT_SMALL, b, x + w - 8, y + h - 6, 2);
}

/* el radio de Airy en mm a la λ principal */
static double airy_mm(const RtPlot *P) { return 1.22 * P->sys.wl[0] * 1e-3 * P->sum.par.f_number; }

void draw_rt_spots(cairo_t *cr, double x, double y, double w, double h, const RtPlot *P, const DrawOpts *o, int all)
{
    Pal p = palette(o->print ? 2 : o->night);
    const RtSystem *s = &P->sys;
    char b[200];
    panel_title(cr, x + 8, y + 2, all ? _("Diagramas de puntos: a través del foco y en el campo") : _("Diagramas de puntos"), &p);
    int nf = all ? RP_NF : 1, nz = all ? RP_NZ : 1, z0 = all ? 0 : RP_NZ / 2;
    if (!all) nf = s->field_deg > 0 ? RP_NF : 1;
    int cols = all ? nz : nf, rows = all ? nf : 1;
    double lw = all ? 58 : 0, top = y + 26 + (all ? 16 : 0), bottom = 44;
    double cw = (w - lw - 10) / cols, ch = (h - (top - y) - bottom) / rows, cell = fmin(cw, ch) - 8;
    if (cell < 24) return;
    /* una escala para todos: la mitad del lado es el mayor de (2 Airy, el punto más lejos del centro de foco) */
    double ext = 2 * airy_mm(P);
    for (int f = 0; f < nf; f++)
        for (int z = z0; z < z0 + nz; z++)
            for (int k = 0; k < s->nw; k++) {
                if (k && s->wt[k] < 0.05) continue;     /* un color casi invisible para el ojo no fija la escala */
                for (int i = 0; i < P->nsp[f][z][k]; i++)
                    ext = fmax(ext, fmax(fabs(P->sp[f][z][k][2 * i]), fabs(P->sp[f][z][k][2 * i + 1])) * 1.05);
            }
    double sc = cell / 2 / ext;
    for (int r = 0; r < rows; r++)
        for (int c = 0; c < cols; c++) {
            int f = all ? r : c, z = all ? c : RP_NZ / 2;
            double X = x + lw + 5 + c * cw + (cw - cell) / 2, Y = top + r * ch + (all ? (ch - cell) / 2 : 4);
            rgb(cr, o->print ? p.bg : p.bg, 1);
            cairo_rectangle(cr, X, Y, cell, cell);
            cairo_fill(cr);
            rt_frame(cr, X, Y, cell, cell, &p);
            double cx = X + cell / 2, cy = Y + cell / 2;
            /* el disco de Airy */
            rgb(cr, p.dim, 0.9);
            cairo_set_line_width(cr, 0.8);
            cairo_arc(cr, cx, cy, airy_mm(P) * sc, 0, 2 * M_PI);
            cairo_stroke(cr);
            for (int k = s->nw - 1; k >= 0; k--) {
                double col[3];
                rt_lambda_rgb(s->wl[k], o->night, col);
                rgb(cr, col, 0.9);
                double rad = cell > 120 ? 1.1 : 0.8;
                for (int i = 0; i < P->nsp[f][z][k]; i++) {
                    double px = cx + P->sp[f][z][k][2 * i] * sc, py = cy - P->sp[f][z][k][2 * i + 1] * sc;
                    if (px < X || px > X + cell || py < Y || py > Y + cell) continue;
                    cairo_rectangle(cr, px - rad, py - rad, 2 * rad, 2 * rad);
                }
                cairo_fill(cr);
            }
            rgb(cr, p.dim, 1);
            if (all && r == 0) {
                double dz = (z - RP_NZ / 2) * P->zstep;
                if (z == RP_NZ / 2) snprintf(b, sizeof b, "%s", _("foco"));
                else snprintf(b, sizeof b, "%+.3f mm", dz);
                dr_text(cr, FONT_SMALL, b, X + cell / 2, top - 6, 1);
            }
            if (all && c == 0) {
                snprintf(b, sizeof b, "%.2f°", P->fields[f] * s->field_deg);
                dr_text(cr, FONT_SMALL, b, x + lw - 4, Y + cell / 2 + 4, 2);
            }
            if (!all) {
                snprintf(b, sizeof b, _("%.2f° · RMS %.1f µm"), P->fields[f] * s->field_deg, P->sp_rms[f][0]);
                dr_text(cr, FONT_SMALL, b, X + cell / 2, Y + cell + 13, 1);
            }
        }
    /* la escala y los colores: debajo de la última fila */
    double ylab = all ? y + h - 6 : top + cell + 4 + 48;
    rgb(cr, p.dim, 1);
    snprintf(b, sizeof b, _("lado del cuadro %.0f µm · círculo: disco de Airy (%.1f µm)"), 2 * ext * 1000, airy_mm(P) * 1000);
    dr_text(cr, FONT_SMALL, b, x + 8, ylab, 0);
    ylab -= 15;
    double lx = x + w - 8;
    for (int k = s->nw - 1; k >= 0; k--) {
        double col[3];
        rt_lambda_rgb(s->wl[k], o->night, col);
        lam_label(s->wl[k], b, sizeof b);
        double tw = dr_text(cr, FONT_SMALL, b, lx, -1000, 2);
        rgb(cr, col, 1);
        cairo_rectangle(cr, lx - tw - 12, ylab - 7, 7, 7);
        cairo_fill(cr);
        rgb(cr, p.ink, 1);
        dr_text(cr, FONT_SMALL, b, lx, ylab, 2);
        lx -= tw + 24;
    }
}

void draw_rt_la(cairo_t *cr, double x, double y, double w, double h, const RtPlot *P, const DrawOpts *o)
{
    Pal p = palette(o->print ? 2 : o->night);
    const RtSystem *s = &P->sys;
    panel_title(cr, x + 8, y + 2, _("Aberración longitudinal"), &p);
    double lo = 1e300, hi = -1e300;
    for (int k = 0; k < s->nw; k++) {
        if (k && s->wt[k] < 0.05) continue;
        for (int i = 0; i < RP_NH; i++) if (isfinite(P->la[k][i])) { lo = fmin(lo, P->la[k][i]); hi = fmax(hi, P->la[k][i]); }
    }
    if (!(hi >= lo)) return;
    double m = fmax(fmax(fabs(lo), fabs(hi)), 2 * s->wl[0] * 1e-3 * P->sum.par.f_number * P->sum.par.f_number) * 1.1;
    Graph g = { x + 52, y + 40, w - 52 - 14, h - 40 - 44, -m, m, 0, 1 };
    if (g.gw < 60 || g.gh < 40) return;
    graph_axes(cr, &g, _("distancia al foco paraxial (mm)"), _("altura en la pupila"), &p);
    rgb(cr, p.dim, 0.8);
    cairo_set_line_width(cr, 1);
    cairo_move_to(cr, GX(&g, 0), g.gy); cairo_line_to(cr, GX(&g, 0), g.gy + g.gh); cairo_stroke(cr);
    /* el foco elegido */
    double zf = P->zimg - P->sum.par.focus_z;
    if (fabs(zf) < m) {
        double dash[] = { 3, 3 };
        rgb(cr, p.gold, 1);
        cairo_set_dash(cr, dash, 2, 0);
        cairo_move_to(cr, GX(&g, zf), g.gy); cairo_line_to(cr, GX(&g, zf), g.gy + g.gh); cairo_stroke(cr);
        cairo_set_dash(cr, NULL, 0, 0);
    }
    for (int k = s->nw - 1; k >= 0; k--) {
        double col[3];
        rt_lambda_rgb(s->wl[k], o->night, col);
        rgb(cr, col, 1);
        cairo_set_line_width(cr, k ? 1.3 : 2);
        int st = 0;
        for (int i = 0; i < RP_NH; i++) {
            if (!isfinite(P->la[k][i])) { st = 0; continue; }
            double X = GX(&g, fmax(-m, fmin(m, P->la[k][i]))), Y = GY(&g, (i + 0.5) / RP_NH);
            if (st) cairo_line_to(cr, X, Y); else cairo_move_to(cr, X, Y);
            st = 1;
        }
        cairo_stroke(cr);
    }
}

void draw_rt_focus(cairo_t *cr, double x, double y, double w, double h, const RtPlot *P, const DrawOpts *o)
{
    Pal p = palette(o->print ? 2 : o->night);
    char b[200];
    snprintf(b, sizeof b, _("Foco contra λ (espectro secundario %.3f mm)"), P->sum.sec_spectrum);
    panel_title(cr, x + 8, y + 2, b, &p);
    double lo = 1e300, hi = -1e300;
    for (int i = 0; i < RP_NL; i++) if (isfinite(P->fl_dz[i])) { lo = fmin(lo, P->fl_dz[i]); hi = fmax(hi, P->fl_dz[i]); }
    if (!(hi >= lo)) return;
    /* la profundidad de foco (±2 λ N²) como referencia */
    double N = P->sum.par.f_number, dof = 2 * P->sys.wl[0] * 1e-3 * N * N;
    double a = fmin(lo, -dof) , c = fmax(hi, dof), pad = 0.08 * (c - a);
    Graph g = { x + 58, y + 40, w - 58 - 14, h - 40 - 44, 400, 700, a - pad, c + pad };
    if (g.gw < 60 || g.gh < 40) return;
    graph_axes(cr, &g, _("longitud de onda (nm)"), _("foco respecto de la principal (mm)"), &p);
    cairo_set_source_rgba(cr, p.gold[0], p.gold[1], p.gold[2], 0.12);
    cairo_rectangle(cr, g.gx, GY(&g, dof), g.gw, GY(&g, -dof) - GY(&g, dof));
    cairo_fill(cr);
    cairo_set_line_width(cr, 2);
    for (int i = 0; i + 1 < RP_NL; i++) {
        if (!isfinite(P->fl_dz[i]) || !isfinite(P->fl_dz[i + 1])) continue;
        double col[3];
        rt_lambda_rgb(P->fl_lam[i], o->night, col);
        rgb(cr, col, 1);
        cairo_move_to(cr, GX(&g, P->fl_lam[i] * 1000), GY(&g, P->fl_dz[i]));
        cairo_line_to(cr, GX(&g, P->fl_lam[i + 1] * 1000), GY(&g, P->fl_dz[i + 1]));
        cairo_stroke(cr);
    }
    rgb(cr, p.dim, 1);
    dr_text(cr, FONT_SMALL, _("franja: profundidad de foco ±2 λN²"), g.gx + 6, g.gy + 14, 0);
}

void draw_rt_fans(cairo_t *cr, double x, double y, double w, double h, const RtPlot *P, const DrawOpts *o)
{
    Pal p = palette(o->print ? 2 : o->night);
    const RtSystem *s = &P->sys;
    char b[200];
    panel_title(cr, x + 8, y + 2, _("Abanicos de rayos (error transversal en el plano imagen)"), &p);
    int nf = s->field_deg > 0 ? RP_NF : 1;
    double m = 2 * airy_mm(P) * 1000;
    for (int f = 0; f < nf; f++)
        for (int k = 0; k < s->nw; k++)
            for (int i = 0; i < RP_NH; i++) {
                if (k && s->wt[k] < 0.05) continue;     /* como en los puntos: no fija la escala */
                if (isfinite(P->fan_y[f][k][i])) m = fmax(m, fabs(P->fan_y[f][k][i]));
                if (isfinite(P->fan_x[f][k][i])) m = fmax(m, fabs(P->fan_x[f][k][i]));
            }
    m *= 1.05;
    /* un gráfico por campo: tangencial (línea llena, contra y) y sagital (de trazos, contra x) */
    double cw = (w - 20) / nf;
    for (int f = 0; f < nf; f++)
        for (int t = 0; t < 2; t++) {
            Graph g = { x + 10 + f * cw + 46, y + 30 + 18, cw - 46 - 12, h - 30 - 18 - 36, -1, 1, -m, m };
            if (g.gw < 40 || g.gh < 30) continue;
            snprintf(b, sizeof b, _("%.2f°: error en µm"), P->fields[f] * s->field_deg);
            if (!t) graph_axes(cr, &g, _("pupila (y llena, x de trazos)"), b, &p);
            double dash[] = { 4, 3 };
            cairo_set_dash(cr, dash, t ? 2 : 0, 0);
            for (int k = s->nw - 1; k >= 0; k--) {
                double col[3];
                rt_lambda_rgb(s->wl[k], o->night, col);
                rgb(cr, col, 1);
                cairo_set_line_width(cr, k ? 1.2 : 1.8);
                const double *v = t ? P->fan_x[f][k] : P->fan_y[f][k];
                int st = 0;
                for (int i = 0; i < RP_NH; i++) {
                    if (!isfinite(v[i])) { st = 0; continue; }
                    double X = GX(&g, -1 + 2.0 * i / (RP_NH - 1)), Y = GY(&g, fmax(-m, fmin(m, v[i])));
                    if (st) cairo_line_to(cr, X, Y); else cairo_move_to(cr, X, Y);
                    st = 1;
                }
                cairo_stroke(cr);
            }
            cairo_set_dash(cr, NULL, 0, 0);
        }
}

void draw_rt_wave(cairo_t *cr, double x, double y, double w, double h, const RtPlot *P, const DrawOpts *o)
{
    Pal p = palette(o->print ? 2 : o->night);
    const RtSystem *s = &P->sys;
    const RtWave *W0 = &P->wave_l[0];
    char b[400];
    snprintf(b, sizeof b, _("Frente de onda en el eje (%.0f nm): P-V λ/%.1f · RMS λ/%.0f · Strehl %.3f"), s->wl[0] * 1000,
             W0->pv > 1e-6 ? 1 / W0->pv : 0, W0->rms > 1e-6 ? 1 / W0->rms : 0, W0->strehl);
    panel_title(cr, x + 8, y + 2, b, &p);
    double side = fmin(h - 60, w * 0.45), mx = x + 12, my = y + 32;
    if (side < 40) return;
    double vmax = 0;
    for (int i = 0; i < RP_WN * RP_WN; i++) if (isfinite(P->wmap[i])) vmax = fmax(vmax, fabs(P->wmap[i]));
    if (vmax < 0.01) vmax = 0.01;     /* menos de una centésima de onda: sin amplificar el redondeo */
    int S = (int)side;
    cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, S, S);
    unsigned char *d = cairo_image_surface_get_data(sf);
    int stride = cairo_image_surface_get_stride(sf);
    for (int j = 0; j < S; j++)
        for (int i = 0; i < S; i++) {
            /* el mapa con y hacia arriba: como la imagen intrafocal */
            int ii = (int)((i + 0.5) / S * RP_WN), jj = RP_WN - 1 - (int)((j + 0.5) / S * RP_WN);
            float v = P->wmap[jj * RP_WN + ii];
            uint32_t *px = (uint32_t *)(d + j * stride) + i;
            if (!isfinite(v)) { *px = 0; continue; }
            double r, g, bb;
            wave_color(v / vmax, o->night, &r, &g, &bb);
            *px = 0xff000000u | ((uint32_t)(r * 255) << 16) | ((uint32_t)(g * 255) << 8) | (uint32_t)(bb * 255);
        }
    cairo_surface_mark_dirty(sf);
    cairo_set_source_surface(cr, sf, mx, my);
    cairo_paint(cr);
    cairo_surface_destroy(sf);
    rgb(cr, p.dim, 1);
    snprintf(b, sizeof b, _("escala ±%.3f λ"), vmax);
    dr_text(cr, FONT_SMALL, b, mx + side / 2, my + side + 14, 1);
    /* los Zernike más grandes */
    double tx = mx + side + 24, ty = my + 8;
    rgb(cr, p.ink, 1);
    dr_text(cr, FONT_TITLE, _("Zernike (Noll, ondas RMS)"), tx, ty, 0);
    ty += 18;
    static const char *NM[38] = { "", "", "", "", N_("desenfoque"), N_("astigmatismo 45°"), N_("astigmatismo 0°"),
                                  N_("coma en y"), N_("coma en x"), N_("trébol en y"), N_("trébol en x"), N_("esférica"),
                                  N_("astigmatismo 2.º 0°"), N_("astigmatismo 2.º 45°"), N_("cuadrifolio 0°"),
                                  N_("cuadrifolio 22,5°"), N_("coma 2.ª en x"), N_("coma 2.ª en y") };
    int idx[RT_NZ];
    int ni = 0;
    for (int j = 4; j <= RT_NZ; j++) idx[ni++] = j;
    for (int a = 0; a < ni; a++)
        for (int c = a + 1; c < ni; c++)
            if (fabs(W0->z[idx[c]]) > fabs(W0->z[idx[a]])) { int t = idx[a]; idx[a] = idx[c]; idx[c] = t; }
    for (int q = 0; q < 10 && q < ni && ty < y + h - 10; q++) {
        int j = idx[q];
        if (fabs(W0->z[j]) < 5e-4) break;
        const char *nm = j < 18 ? _(NM[j]) : j == 22 ? _("esférica 2.ª") : j == 37 ? _("esférica 3.ª") : "";
        snprintf(b, sizeof b, "Z%-2d  %+.4f  %s", j, W0->z[j], nm);
        rgb(cr, p.ink, 1);
        dr_text(cr, "Monospace 8", b, tx, ty, 0);
        ty += 14;
    }
    ty += 6;
    rgb(cr, p.dim, 1);
    for (int k = 0; k < s->nw && ty < y + h - 6; k++) {
        char l[40];
        lam_label(s->wl[k], l, sizeof l);
        snprintf(b, sizeof b, _("%s: RMS %.3f λ, Strehl %.3f"), l, P->wave_l[k].rms, P->wave_l[k].strehl);
        dr_text(cr, FONT_SMALL, b, tx, ty, 0);
        ty += 13;
    }
}

static void rt_summary_text(cairo_t *cr, double x, double y, double w, double h, const RtPlot *P, const DrawOpts *o)
{
    Pal p = palette(o->print ? 2 : o->night);
    const RtSystem *s = &P->sys;
    const RtSummary *u = &P->sum;
    char b[300];
    panel_title(cr, x + 8, y + 2, _("Resumen"), &p);
    double ty = y + 34, lh = 15;
    #define LINE(...) do { if (ty < y + h - 4) { snprintf(b, sizeof b, __VA_ARGS__); dr_text(cr, FONT_SMALL, b, x + 10, ty, 0); } ty += lh; } while (0)
    rgb(cr, p.ink, 1);
    LINE(_("Focal %.1f mm · f/%.2f · abertura %.0f mm"), u->par.efl, u->par.f_number, s->aperture);
    LINE(_("Tiraje %.1f mm detrás de la última superficie"), u->par.bfl);
    if (s->obstruction > 0) LINE(_("Obstrucción %.0f %%"), 100 * s->obstruction);
    LINE(_("Strehl policromático %.3f (pesos del ojo)"), u->strehl_poly);
    for (int k = 0; k < s->nw; k++) {
        char l[40];
        lam_label(s->wl[k], l, sizeof l);
        LINE(_("  %s: Strehl %.3f, RMS λ/%.0f, puntos %.1f µm"), l, u->strehl[k], u->rms_w[k] > 1e-6 ? 1 / u->rms_w[k] : 0,
             u->spot_rms[k] * 1000);
    }
    if (u->sec_spectrum > 0) LINE(_("Espectro secundario %.3f mm (F/%.0f)"), u->sec_spectrum, u->par.efl / u->sec_spectrum);
    LINE(_("Disco de Airy: radio %.1f µm"), u->airy_um);
    if (s->field_deg > 0) {
        LINE(_("En el borde del campo (%.2f°): Strehl %.3f"), s->field_deg, P->wave[RP_NF - 1].strehl);
        LINE(_("  coma %.3f λ, astigmatismo %.3f λ RMS"), hypot(P->wave[RP_NF - 1].z[7], P->wave[RP_NF - 1].z[8]),
             hypot(P->wave[RP_NF - 1].z[5], P->wave[RP_NF - 1].z[6]));
    }
    #undef LINE
}

void draw_rt_thumb(cairo_t *cr, double size, const RtPlot *P, int night)
{
    Pal p = palette(night);
    rgb(cr, p.bg, 1);
    cairo_paint(cr);
    if (!P || !P->ok) return;
    const RtSystem *s = &P->sys;
    double ext = 2 * airy_mm(P);
    int z = RP_NZ / 2;
    for (int k = 0; k < s->nw; k++)
        for (int i = 0; i < P->nsp[0][z][k]; i++)
            ext = fmax(ext, hypot(P->sp[0][z][k][2 * i], P->sp[0][z][k][2 * i + 1]) * 1.1);
    double sc = size / 2 / ext;
    rgb(cr, p.dim, 0.9);
    cairo_set_line_width(cr, 0.8);
    cairo_arc(cr, size / 2, size / 2, airy_mm(P) * sc, 0, 2 * M_PI);
    cairo_stroke(cr);
    for (int k = s->nw - 1; k >= 0; k--) {
        double col[3];
        rt_lambda_rgb(s->wl[k], night, col);
        rgb(cr, col, 0.9);
        for (int i = 0; i < P->nsp[0][z][k]; i++)
            cairo_rectangle(cr, size / 2 + P->sp[0][z][k][2 * i] * sc - 0.5, size / 2 - P->sp[0][z][k][2 * i + 1] * sc - 0.5, 1, 1);
        cairo_fill(cr);
    }
}

void draw_rt(cairo_t *cr, double W, double H, const RtPlot *P, int view, const DrawOpts *o)
{
    Pal p = palette(o->print ? 2 : o->night);
    caption_w = W;
    rgb(cr, p.bg, 1);
    cairo_paint(cr);
    if (!P || !P->ok) {
        draw_message(cr, W, H, P && P->err[0] ? P->err : _("Elegí una plantilla a la derecha y apretá Armar."), o);
        return;
    }
    char b[400];
    snprintf(b, sizeof b, _("<b>%s</b>   focal %.0f mm · f/%.2f · Strehl %.3f (policromático)"), P->sys.name[0] ? P->sys.name : _("Sistema óptico"),
             P->sum.par.efl, P->sum.par.f_number, P->sum.strehl_poly);
    caption(cr, b, 16, 22, &p);
    double t = 36;
    switch (view) {
    case RV_SPOTS: draw_rt_spots(cr, 8, t, W - 16, H - t - 6, P, o, 1); break;
    case RV_LA:
        draw_rt_la(cr, 8, t, W / 2 - 12, H - t - 6, P, o);
        draw_rt_focus(cr, W / 2 + 4, t, W / 2 - 12, H - t - 6, P, o);
        break;
    case RV_FANS: draw_rt_fans(cr, 8, t, W - 16, H - t - 6, P, o); break;
    case RV_WAVE: draw_rt_wave(cr, 8, t, W - 16, H - t - 6, P, o); break;
    case RV_LAYOUT: draw_rt_layout(cr, 8, t, W - 16, H - t - 6, P, o); break;
    default: {
        double hl = (H - t) * 0.34;
        draw_rt_layout(cr, 8, t, W - 16, hl, P, o);
        double y2 = t + hl + 6, h2 = H - y2 - 6;
        if (W >= 1000) {
            double w3 = (W - 16) / 3;
            draw_rt_spots(cr, 8, y2, w3, h2, P, o, 0);
            draw_rt_la(cr, 8 + w3, y2, w3, h2 / 2, P, o);
            draw_rt_focus(cr, 8 + w3, y2 + h2 / 2, w3, h2 / 2, P, o);
            rt_summary_text(cr, 8 + 2 * w3, y2, w3, h2, P, o);
        } else {
            /* angosto: los puntos arriba, la longitudinal y el color abajo (el resumen está en el panel) */
            double hs = fmin(h2 * 0.45, (W - 16) / 3 + 70);
            draw_rt_spots(cr, 8, y2, W - 16, hs, P, o, 0);
            double y3 = y2 + hs + 4, w2 = (W - 16) / 2;
            draw_rt_la(cr, 8, y3, w2, H - y3 - 6, P, o);
            draw_rt_focus(cr, 8 + w2, y3, w2, H - y3 - 6, P, o);
        }
    }
    }
}
