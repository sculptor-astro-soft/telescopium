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

const char *const V_KEYS[V_N] = { "focus", "startest", "wavefront", "mtf", "ee", "fit" };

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

/* La estrella de una imagen de n×n (px λ/D por píxel, centro en n/2) en un cuadrado de side píxeles que abarca ±half
 * λ/D, normalizada a su propio máximo dentro del cuadrado, como se la ve en el ocular. */
static void star(cairo_t *cr, double x, double y, double side, const float *img, int n, double px, double half,
                 const DrawOpts *o, const Pal *p)
{
    int S = (int)side;
    if (S < 8) return;
    cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, S, S);
    unsigned char *d = cairo_image_surface_get_data(sf);
    int stride = cairo_image_surface_get_stride(sf);
    double *v = malloc(sizeof(double) * S * S), mx = 0;
    if (!v) { cairo_surface_destroy(sf); return; }
    for (int j = 0; j < S; j++)
        for (int i = 0; i < S; i++) {
            double u = ((i + 0.5) / S * 2 - 1) * half, w = ((j + 0.5) / S * 2 - 1) * half;
            double val = sample(img, n, n / 2 + u / px, n / 2 + w / px);
            v[j * S + i] = val;
            if (val > mx) mx = val;
        }
    if (mx <= 0) mx = 1;
    cairo_surface_flush(sf);
    for (int j = 0; j < S; j++) {
        uint32_t *row = (uint32_t *)(d + (size_t)j * stride);
        for (int i = 0; i < S; i++) {
            double t = stretch(v[j * S + i] / mx, o);
            double r = p->bg[0] * (1 - t) + p->star[0] * t, g = p->bg[1] * (1 - t) + p->star[1] * t,
                   b = p->bg[2] * (1 - t) + p->star[2] * t;
            if (!o->night) { r = t * p->star[0]; g = t * p->star[1]; b = t * p->star[2]; }   /* de día, fondo negro */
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

static void scope_line(const Sim *s, char *out, size_t n)
{
    snprintf(out, n, _("%s · %.0f mm f/%.1f · %.0f nm"), s->scope.name[0] ? s->scope.name : _("sin nombre"),
             s->scope.aperture, sim_fratio(s), s->lambda_nm);
}

static void view_focus(cairo_t *cr, double W, double H, const Sim *s, const DrawOpts *o, const Pal *p)
{
    char buf[512], sl[200];
    scope_line(s, sl, sizeof sl);
    double m = 16, top = 46;
    double side = fmin(H - top - 58, W * 0.56 - 2 * m);
    if (side < 40) return;
    double half = o->zoom > 0.5 ? o->zoom : 5, x = m + 30, y = top;
    char *esc = g_markup_escape_text(sl, -1);
    snprintf(buf, sizeof buf, _("<b>La estrella en foco</b>   Strehl %.3f   ·   %s"), s->strehl, esc);
    g_free(esc);
    caption(cr, buf, m, 22, p);
    star(cr, x, y, side, s->focus, s->nf, sim_px_focus(s), half, o, p);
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
    double m = 16, gap = 18, top = 58;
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
        const float *im[3] = { r ? s->intra_perfect : s->intra, r ? s->focus_perfect : s->focus,
                               r ? s->extra_perfect : s->extra };
        for (int c = 0; c < 3; c++) {
            double x = x0 + c * (side + gap);
            if (c == 1) star(cr, x, y, side, im[c], s->nf, sim_px_focus(s), hz, o, p);
            else star(cr, x, y, side, im[c], s->ns, sim_px_startest(s), half, o, p);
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
    star(cr, 0, 0, size, s->extra, s->ns, sim_px_startest(s), 4 * s->defocus + 3, &o, &p);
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
