/* Telescopium — informes en PDF (Cairo), para imprimir o mandar.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * A4 vertical, en el idioma de la aplicación, claro para la impresora. Cada página: el nombre del estudio y su tipo
 * sobre una raya dorada; el cuerpo; y el pie con la fecha, la versión y el número de página. La primera página empieza
 * con las cifras principales en tarjetas; las tablas tienen las columnas alineadas (los números a la derecha) y
 * renglones alternados. Las vistas son las mismas de la ventana (draw.c), con la paleta de papel. */
#include "report.h"
#include "i18n.h"
#include "version.h"
#include "sttext.h"

#include <cairo-pdf.h>
#include <glib.h>
#include <pango/pangocairo.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define PW 595.0           /* A4 en puntos */
#define PH 842.0
#define M 36.0             /* margen */
#define BAND 62.0          /* el membrete */
#define TOP (BAND + 20.0)  /* donde empieza el cuerpo */
#define BOTTOM (PH - 40.0) /* donde termina */
#define CW (PW - 2 * M)    /* ancho útil */

static void ink(cairo_t *cr) { cairo_set_source_rgb(cr, 0.10, 0.10, 0.13); }
static void dim(cairo_t *cr) { cairo_set_source_rgb(cr, 0.40, 0.42, 0.47); }
static void gold(cairo_t *cr) { cairo_set_source_rgb(cr, 0.62, 0.46, 0.12); }
static void navy(cairo_t *cr) { cairo_set_source_rgb(cr, 0.043, 0.071, 0.125); }
static void rule(cairo_t *cr) { cairo_set_source_rgb(cr, 0.84, 0.86, 0.89); }
static void zebra(cairo_t *cr) { cairo_set_source_rgb(cr, 0.955, 0.958, 0.965); }

typedef struct {
    cairo_t *cr;
    int page;
    const char *title, *kind;
    char stamp[64];
} Doc;

/* ---------- texto ---------- */

static PangoLayout *layout(cairo_t *cr, const char *font, const char *markup)
{
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(font);
    pango_layout_set_font_description(ly, fd);
    pango_font_description_free(fd);
    pango_layout_set_markup(ly, markup, -1);
    return ly;
}

static double text_w(cairo_t *cr, const char *font, const char *markup)
{
    PangoLayout *ly = layout(cr, font, markup);
    int w, h;
    pango_layout_get_pixel_size(ly, &w, &h);
    g_object_unref(ly);
    return w;
}

/* Texto sin marcado (se escapa). */
static void put(cairo_t *cr, const char *font, const char *text, double x, double y, int align)
{
    char *e = g_markup_escape_text(text, -1);
    dr_text(cr, font, e, x, y, align);
    g_free(e);
}

/* Texto sin marcado que no pasa de maxw: lo que sobra se corta con «…». */
static void put_max(cairo_t *cr, const char *font, const char *text, double x, double y, double maxw)
{
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string(font);
    pango_layout_set_font_description(ly, fd);
    pango_font_description_free(fd);
    pango_layout_set_text(ly, text, -1);
    pango_layout_set_width(ly, (int)(maxw * PANGO_SCALE));
    pango_layout_set_ellipsize(ly, PANGO_ELLIPSIZE_END);
    double base = pango_layout_get_baseline(ly) / (double)PANGO_SCALE;
    cairo_move_to(cr, x, y - base);
    pango_cairo_show_layout(cr, ly);
    g_object_unref(ly);
}

/* Un párrafo corrido con marcado; devuelve la y de abajo. */
static double para(cairo_t *cr, double x, double y, double w, const char *font, const char *markup)
{
    PangoLayout *ly = layout(cr, font, markup);
    pango_layout_set_width(ly, (int)(w * PANGO_SCALE));
    pango_layout_set_wrap(ly, PANGO_WRAP_WORD);
    int pw, ph;
    pango_layout_get_pixel_size(ly, &pw, &ph);
    cairo_move_to(cr, x, y);
    pango_cairo_show_layout(cr, ly);
    g_object_unref(ly);
    return y + ph;
}

/* ---------- página ---------- */

static void header(Doc *d)
{
    /* claro, para la impresora: sin fondo; el nombre en tinta, la raya dorada debajo */
    cairo_t *cr = d->cr;
    gold(cr);
    dr_text(cr, "Sans Bold 7.5", "S C U L P T O R   T E L E S C O P I U M", M, 30, 0);
    navy(cr);
    char *e = g_markup_escape_text(d->title, -1);
    PangoLayout *ly = layout(cr, "Serif Bold 15", e);
    g_free(e);
    pango_layout_set_width(ly, (int)((CW - 130) * PANGO_SCALE));
    pango_layout_set_ellipsize(ly, PANGO_ELLIPSIZE_END);
    cairo_move_to(cr, M, 35);
    pango_cairo_show_layout(cr, ly);
    g_object_unref(ly);
    dim(cr);
    put(cr, "Sans 8", d->kind, PW - M, 30, 2);
    put(cr, "Sans 8", d->stamp, PW - M, 44, 2);
    gold(cr);
    cairo_rectangle(cr, M, BAND - 2, CW, 1.4);
    cairo_fill(cr);
}

static void footer(Doc *d)
{
    cairo_t *cr = d->cr;
    rule(cr);
    cairo_rectangle(cr, M, PH - 30, CW, 0.6);
    cairo_fill(cr);
    char s[200];
    dim(cr);
    snprintf(s, sizeof s, _("Sculptor Telescopium %s · %s"), TS_VERSION, d->stamp);
    put(cr, "Sans 7", s, M, PH - 18, 0);
    snprintf(s, sizeof s, _("página %d"), d->page);
    put(cr, "Sans 7", s, PW - M, PH - 18, 2);
}

static void next_page(Doc *d)
{
    if (d->page) {
        footer(d);
        cairo_show_page(d->cr);
    }
    d->page++;
    header(d);
}

static int doc_begin(Doc *d, cairo_surface_t **sf, const char *path, const char *title, const char *kind)
{
    memset(d, 0, sizeof *d);
    *sf = cairo_pdf_surface_create(path, PW, PH);
    if (cairo_surface_status(*sf) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(*sf); return 0; }
    d->cr = cairo_create(*sf);
    d->title = title;
    d->kind = kind;
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(d->stamp, sizeof d->stamp, "%Y-%m-%d %H:%M", &tm);
    cairo_pdf_surface_set_metadata(*sf, CAIRO_PDF_METADATA_TITLE, title);
    cairo_pdf_surface_set_metadata(*sf, CAIRO_PDF_METADATA_CREATOR, "Sculptor Telescopium " TS_VERSION);
    return 1;
}

static int doc_end(Doc *d, cairo_surface_t *sf)
{
    footer(d);
    cairo_show_page(d->cr);
    cairo_destroy(d->cr);
    cairo_surface_finish(sf);
    int ok = cairo_surface_status(sf) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(sf);
    return ok;
}

/* ---------- piezas ---------- */

/* Título de sección: dorado, con una raya fina debajo a todo el ancho w. Devuelve la y donde sigue. */
/* La letra y el alto de las filas de las tablas (la ficha del instrumento usa una más chica para entrar en una página). */
static const char *RF = "Sans 8.5";
static double RH = 13.5;

static double section(cairo_t *cr, double x, double y, double w, const char *title)
{
    gold(cr);
    char *e = g_markup_escape_text(title, -1);
    char t[400];
    snprintf(t, sizeof t, "<b>%s</b>", e);
    g_free(e);
    dr_text(cr, "Sans 9", t, x, y, 0);
    rule(cr);
    cairo_rectangle(cr, x, y + 4, w, 0.7);
    cairo_fill(cr);
    return y + 17;
}

/* Las cifras principales: n tarjetas en una fila, con un número grande, el nombre y una aclaración. */
typedef struct { const char *label; char value[48]; char note[96]; } Card;

/* Un error del frente de onda en la tarjeta: λ/n grande (como se lo nombra) y en ondas debajo. */
static void lam_card(Card *c, double w, int pv)
{
    if (w > 1e-6) {
        snprintf(c->value, sizeof c->value, pv ? "λ/%.1f" : "λ/%.0f", 1 / w);
        snprintf(c->note, sizeof c->note, _("%.3f ondas"), w);
    } else {
        snprintf(c->value, sizeof c->value, "0");
        snprintf(c->note, sizeof c->note, "%s", _("sin aberraciones"));
    }
}

static double cards(cairo_t *cr, double y, const Card *c, int n)
{
    double gap = 10, w = (CW - gap * (n - 1)) / n, h = 54;
    for (int i = 0; i < n; i++) {
        double x = M + i * (w + gap);
        cairo_set_source_rgb(cr, 0.972, 0.962, 0.935);
        cairo_rectangle(cr, x, y, w, h);
        cairo_fill(cr);
        gold(cr);
        cairo_rectangle(cr, x, y, 3, h);
        cairo_fill(cr);
        dim(cr);
        put_max(cr, "Sans 7.5", c[i].label, x + 12, y + 14, w - 16);
        ink(cr);
        put(cr, "Serif Bold 17", c[i].value, x + 12, y + 35, 0);
        dim(cr);
        put_max(cr, "Sans 7", c[i].note, x + 12, y + 48, w - 16);
    }
    return y + h;
}

/* Tabla de nombre y valor: la columna de los valores empieza después del nombre más largo. Devuelve la y de abajo. */
static double table(cairo_t *cr, double x, double y, double w, const char *title, const char *const *rows, int n)
{
    y = section(cr, x, y, w, title);
    double wn = 0;
    for (int i = 0; i < n; i++) {
        char *e = g_markup_escape_text(rows[2 * i], -1);
        double t = text_w(cr, RF, e);
        g_free(e);
        if (t > wn) wn = t;
    }
    for (int i = 0; i < n; i++) {
        if (i % 2) { zebra(cr); cairo_rectangle(cr, x, y - RH + 3.5, w, RH); cairo_fill(cr); }
        dim(cr);
        put(cr, RF, rows[2 * i], x + 4, y, 0);
        ink(cr);
        put_max(cr, RF, rows[2 * i + 1], x + wn + 12, y, w - wn - 2);   /* puede entrar un poco en el espacio entre columnas */
        y += RH;
    }
    return y;
}

/* Tabla de columnas: alineación por columna (0 izquierda, 2 derecha, con x en el borde derecho). */
typedef struct { const char *head; double x; int align; double maxw; } Col;   /* maxw: 0 sin límite */

static double grid_head(cairo_t *cr, double x, double y, double w, const Col *c, int nc)
{
    (void)w;
    dim(cr);
    for (int k = 0; k < nc; k++) put(cr, RH < 13 ? "Sans Bold 6.5" : "Sans Bold 7.5", c[k].head, x + c[k].x, y, c[k].align);
    return y + RH - 0.5;
}

static void grid_row(cairo_t *cr, double x, double y, double w, int i, const Col *c, int nc, char cells[][64])
{
    if (i % 2) { zebra(cr); cairo_rectangle(cr, x, y - RH + 3.5, w, RH); cairo_fill(cr); }
    for (int k = 0; k < nc; k++) {
        if (k == 0) dim(cr); else ink(cr);
        if (c[k].maxw > 0) put_max(cr, RF, cells[k], x + c[k].x, y, c[k].maxw);
        else put(cr, RF, cells[k], x + c[k].x, y, c[k].align);
    }
}

/* Una vista de la ventana en un rectángulo de la página, con un borde fino. */
static void view(Doc *d, double x, double y, double w, double h, const Sim *s, const DrawOpts *base, int v)
{
    DrawOpts o = *base;
    o.view = v;
    o.print = 1;
    o.night = 0;
    cairo_t *cr = d->cr;
    cairo_save(cr);
    cairo_rectangle(cr, x, y, w, h);
    cairo_clip(cr);
    cairo_translate(cr, x, y);
    draw_view(cr, w, h, s, &o);
    cairo_restore(cr);
    rule(cr);
    cairo_set_line_width(cr, 0.6);
    cairo_rectangle(cr, x, y, w, h);
    cairo_stroke(cr);
}

static void fit_view(Doc *d, double x, double y, double w, double h, const TsStResult *r, const char *head, const DrawOpts *base)
{
    DrawOpts o = *base;
    o.print = 1;
    o.night = 0;
    cairo_t *cr = d->cr;
    cairo_save(cr);
    cairo_rectangle(cr, x, y, w, h);
    cairo_clip(cr);
    cairo_translate(cr, x, y);
    draw_fit(cr, w, h, r, head, &o);
    cairo_restore(cr);
    rule(cr);
    cairo_set_line_width(cr, 0.6);
    cairo_rectangle(cr, x, y, w, h);
    cairo_stroke(cr);
}

/* La MTF y la energía encerrada, una debajo de la otra, menos apaisadas que la página. Devuelve la y de abajo. */
static double mtf_ee(Doc *d, double y, double h, const Sim *s, const DrawOpts *base)
{
    double w = 400, x = (PW - w) / 2;
    view(d, x, y, w, h, s, base, V_MTF);
    view(d, x, y + h + 14, w, h, s, base, V_EE);
    return y + 2 * h + 14;
}

static double notes(cairo_t *cr, double y, const char *method, const char *user)
{
    GString *g = g_string_new("");
    char *e = g_markup_escape_text(method, -1);
    g_string_append(g, e);
    g_free(e);
    if (user && user[0]) {
        e = g_markup_escape_text(user, -1);
        g_string_append_printf(g, "\n\n<b>%s</b>\n%s", _("Notas"), e);
        g_free(e);
    }
    dim(cr);
    y = para(cr, M, y, CW, "Sans 7.5", g->str);
    g_string_free(g, TRUE);
    return y;
}

#define ROW(name, ...) do { snprintf(v[n], sizeof v[n], __VA_ARGS__); rows[2 * n] = (name); rows[2 * n + 1] = v[n]; n++; } while (0)

/* ---------- la simulación ---------- */

int ts_report_simulation(const char *path, const TsStudy *st, const Sim *s, const DrawOpts *base)
{
    char title[200];
    study_name(st, title, sizeof title);
    cairo_surface_t *sf;
    Doc d;
    if (!doc_begin(&d, &sf, path, title, _("Simulación de difracción"))) return 0;
    cairo_t *cr = d.cr;
    const TsScope *sc = &s->scope;

    /* Página 1: las cifras, el telescopio, las aberraciones y el star test */
    next_page(&d);
    Card c[4];
    double ld = sim_lambda_d(s);
    c[0].label = _("Strehl");
    snprintf(c[0].value, sizeof c[0].value, "%.3f", s->strehl);
    snprintf(c[0].note, sizeof c[0].note, _("Maréchal %.3f"), s->marechal);
    c[1].label = _("Frente de onda RMS");
    lam_card(&c[1], s->pup.rms, 0);
    c[2].label = _("Frente de onda P-V");
    lam_card(&c[2], s->pup.pv, 1);
    /* xgettext:no-c-format */
    c[3].label = _("80 % de la energía");
    snprintf(c[3].value, sizeof c[3].value, "%.2f″", s->ee80 * ld);
    snprintf(c[3].note, sizeof c[3].note, _("50 %%: %.2f″"), s->ee50 * ld);
    double y = cards(cr, TOP, c, 4) + 22;

    char v[16][96];
    const char *rows[32];
    int n = 0;
    double colw = (CW - 18) / 2;
    ROW(_("Instrumento"), "%s", sc->name[0] ? sc->name : _("sin nombre"));
    ROW(_("Tipo"), "%s", _(TS_TYPE_NAMES[sc->type]));
    ROW(_("Abertura, focal"), "%.0f / %.0f mm, f/%.1f", sc->aperture, sc->focal, sim_fratio(s));
    ROW(_("Obstrucción central"), sc->obstruction > 0 ? "%.0f %%" : "—", 100 * sc->obstruction);
    if (sc->vanes > 0) ROW(_("Araña"), _("%d brazos de %.1f mm a %.0f°"), sc->vanes, sc->vane_mm, sc->vane_angle);
    else ROW(_("Araña"), "—");
    ROW(_("Longitud de onda"), "%.0f nm", s->lambda_nm);
    ROW(_("λ/D"), "%.3f″", ld);
    ROW(_("Star test"), _("±%.1f λ = ±%.2f mm"), s->defocus, sim_focus_shift(s));
    if (sc->pixel_um > 0) {
        double ps = ts_plate_scale(sc->pixel_um, sc->focal);
        ROW(_("Cámara"), "%s, %.2f µm", sc->camera[0] ? sc->camera : "—", sc->pixel_um);
        ROW(_("Escala de placa"), _("%.3f″/px, %.2f px por λ/D"), ps, ps > 0 ? ld / ps : 0);
    }
    double y1 = table(cr, M, y, colw, _("El telescopio"), rows, n);

    /* las aberraciones: término, RMS, P-V y ángulo, los números alineados a la derecha */
    double x2 = M + colw + 18;
    double y2 = section(cr, x2, y, colw, _("Aberraciones (ondas)"));
    Col col[4] = { { "", 4, 0, colw - 128 }, { _("RMS"), colw - 92, 2, 0 }, { _("P-V"), colw - 46, 2, 0 }, { _("ángulo"), colw - 4, 2, 0 } };
    y2 = grid_head(cr, x2, y2, colw, col, 4);
    for (int k = 0; k < TS_AB_N; k++) {
        char cells[4][64];
        snprintf(cells[0], 64, "%s", _(TS_AB_NAMES[k]));
        if (s->ab.c[k] != 0) {
            snprintf(cells[1], 64, "%.3f", s->ab.c[k]);
            snprintf(cells[2], 64, "%.3f", s->ab.c[k] * ts_term_pv(k, s->ab.tde_start));
            if (TS_AB_HAS_ANGLE[k]) snprintf(cells[3], 64, "%.0f°", s->ab.angle[k]);
            else snprintf(cells[3], 64, "%s", "");
        } else {
            snprintf(cells[1], 64, "—");
            snprintf(cells[2], 64, "—");
            snprintf(cells[3], 64, "%s", "");
        }
        grid_row(cr, x2, y2, colw, k, col, 4, cells);
        y2 += 13.5;
    }
    if (s->ab.c[TS_AB_TDE] != 0) {
        dim(cr);
        char b[120];
        snprintf(b, sizeof b, _("borde caído desde el %.0f %% del radio"), 100 * s->ab.tde_start);
        put(cr, "Sans 7.5", b, x2 + 4, y2 + 2, 0);
        y2 += 12;
    }
    {
        const TsAberr *ab = &s->ab;
        char b[200];
        dim(cr);
        if (ab->zone_h != 0) {
            snprintf(b, sizeof b, _("zona %+.3f λ P-V en %.0f %% del radio, ancho %.0f %%"), ab->zone_h,
                     100 * ab->zone_r, 100 * ab->zone_w);
            put(cr, "Sans 7.5", b, x2 + 4, y2 + 2, 0);
            y2 += 12;
        }
        if (ab->rough_rms > 0) {
            snprintf(b, sizeof b, _("rugosidad %.3f λ RMS, ondulaciones de %.0f %% de D"), ab->rough_rms,
                     100 * ab->rough_scale);
            put(cr, "Sans 7.5", b, x2 + 4, y2 + 2, 0);
            y2 += 12;
        }
        if (ab->tube_pv != 0) {
            snprintf(b, sizeof b, _("corrientes del tubo %.3f λ P-V, del lado de %.0f°"), ab->tube_pv, ab->tube_angle);
            put(cr, "Sans 7.5", b, x2 + 4, y2 + 2, 0);
            y2 += 12;
        }
    }
    y = fmax(y1, y2) + 14;
    view(&d, M, y, CW, BOTTOM - y, s, base, V_STARTEST);

    /* Página 2: en foco y frente de onda */
    next_page(&d);
    double h = (BOTTOM - TOP - 14) / 2;
    view(&d, M, TOP, CW, h, s, base, V_FOCUS);
    view(&d, M, TOP + h + 14, CW, h, s, base, V_WAVE);

    /* Página 3: MTF y energía encerrada, y las notas */
    next_page(&d);
    y = mtf_ee(&d, TOP, 318, s, base) + 14;
    /* Página 4: Ronchi y Foucault */
    next_page(&d);
    view(&d, M, TOP, CW, 400, s, base, V_RONCHI);
    y = TOP + 400 + 14;
    notes(cr, y, _("La imagen de la estrella se calcula por difracción de Fraunhofer (FFT de la pupila) con "
                   "las aberraciones como polinomios de Zernike normalizados de Noll; cada imagen se "
                   "normaliza al pico de la imagen perfecta de la misma pupila, así que el máximo en foco "
                   "es la razón de Strehl. El desenfoque del star test es W020 en ondas P-V: "
                   "Δz = 8·N²·λ·W020. Con luz blanca se suman nueve longitudes de onda (ojo CIE 1931 o cámara "
                   "color); el objetivo trazado agrega por color el desenfoque y la esférica del diseño. La "
                   "turbulencia: pantallas de Kolmogorov (un cuadro) o la MTF atmosférica de Fried (exposición "
                   "larga, o recentrada). Ronchi y Foucault, con rayos geométricos."), st->notes);
    return doc_end(&d, sf);
}

/* ---------- el star test ---------- */

int ts_report_startest(const char *path, const TsStudy *st, const TsStResult *r, const Sim *s, const DrawOpts *base)
{
    char title[200], kind[200];
    study_name(st, title, sizeof title);
    const TsStarTest *t = &st->st;
    snprintf(kind, sizeof kind, "%s", _("Prueba de star test"));
    cairo_surface_t *sf;
    Doc d;
    if (!doc_begin(&d, &sf, path, title, kind)) return 0;
    cairo_t *cr = d.cr;
    const TsScope *sc = &st->scope;

    /* Página 1: las cifras, la prueba, el resultado, los Zernike y el frente de onda */
    next_page(&d);
    const TsStStats *h = ts_startest_headline(st);
    Card c[4];
    c[0].label = _("Strehl, sin coma");
    snprintf(c[0].value, sizeof c[0].value, "%.3f", h->strehl);
    snprintf(c[0].note, sizeof c[0].note, _("con coma %.3f"), r->all.strehl);
    c[1].label = _("Frente de onda RMS");
    lam_card(&c[1], h->rms, 0);
    c[2].label = _("Frente de onda P-V");
    lam_card(&c[2], h->pv, 1);
    c[3].label = _("Residuo del ajuste");
    snprintf(c[3].value, sizeof c[3].value, "%.4f", r->residual);
    snprintf(c[3].note, sizeof c[3].note, r->nwarn ? ngettext("%d aviso", "%d avisos", r->nwarn) : _("sin avisos"), r->nwarn);
    double y = cards(cr, TOP, c, 4) + 22;

    char v[16][96];
    const char *rows[32];
    int n = 0;
    double colw = (CW - 18) / 2;
    ROW(_("Instrumento"), "%s", sc->name[0] ? sc->name : _("sin nombre"));
    ROW(_("Abertura, focal"), "%.0f / %.0f mm, f/%.1f", sc->aperture, sc->focal, r->N);
    ROW(_("Obstrucción"), sc->obstruction > 0 ? "%.0f %%" : "—", 100 * sc->obstruction);
    ROW(_("Luz"), "%.0f nm", st->lambda_nm);
    if (t->barlow != 1) ROW(_("Píxel"), _("%.2f µm, Barlow %.2g×"), t->pixel_um, t->barlow);
    else ROW(_("Píxel"), _("%.2f µm"), t->pixel_um);
    ROW(_("Muestreo"), _("λN/píxel %.2f, binning %d"), r->q, r->bin);
    char *be = g_path_get_basename(t->extra), *bi = g_path_get_basename(t->intra);
    ROW(_("Extrafocal"), "%s", be);
    ROW(_("Intrafocal"), "%s", bi);
    g_free(be);
    g_free(bi);
    ROW(_("Desenfoque"), _("%.2f / %.2f mm"), r->dz_extra, r->dz_intra);
    if (t->star_distance_m > 0) {
        ROW(_("Estrella artificial"), _("a %.4g m: focal %.0f mm"), t->star_distance_m, r->focal_eff);
        if (r->sa_removed) ROW(_("Esférica quitada"), _("%+.1f nm (la de la distancia)"), r->sa_distance * st->lambda_nm);
        else ROW(_("Esférica quitada"), _("no se calcula para este tipo"));
    }
    double y1 = table(cr, M, y, colw, _("La prueba"), rows, n);

    /* el resultado: Strehl, RMS y P-V con coma, sin coma y sin coma ni astigmatismo */
    double x2 = M + colw + 18;
    double y2 = section(cr, x2, y, colw, _("Resultado en el mejor foco"));
    Col col[4] = { { "", 4, 0, colw - 140 }, { _("Strehl"), colw - 96, 2, 0 }, { _("RMS"), colw - 50, 2, 0 }, { _("P-V"), colw - 4, 2, 0 } };
    y2 = grid_head(cr, x2, y2, colw, col, 4);
    const TsStStats *ss[3] = { &r->nocoma, &r->nocoma_astig, &r->all };
    const char *sn[3] = { _("sin coma"), _("sin coma ni astig."), _("con coma") };
    for (int k = 0; k < 3; k++) {
        char cells[4][64];
        snprintf(cells[0], 64, "%s", sn[k]);
        snprintf(cells[1], 64, "%.3f", ss[k]->strehl);
        snprintf(cells[2], 64, "λ/%.0f", ss[k]->rms > 0 ? 1 / ss[k]->rms : 0);
        snprintf(cells[3], 64, "λ/%.1f", ss[k]->pv > 0 ? 1 / ss[k]->pv : 0);
        grid_row(cr, x2, y2, colw, k, col, 4, cells);
        y2 += 13.5;
    }
    n = 0;
    /* xgettext:no-c-format */
    ROW(_("68 % (con coma)"), _("RMS λ/%.0f – λ/%.0f"), r->rms_hi > 0 ? 1 / r->rms_hi : 0, r->rms_lo > 0 ? 1 / r->rms_lo : 0);
    ROW(_("Mejor foco"), _("%+.3f ondas de W20"), fabs(r->w_best) < 5e-4 ? 0.0 : r->w_best);
    ROW(_("W20 ajustado"), _("%.2f / %.2f ondas"), r->p[0], r->p[1]);
    ROW(_("Seeing y cámara"), _("blur %.2f px, gamma %.2f"), r->p[6], r->p[8]);
    y2 += 4;
    double wn = 0;
    for (int i = 0; i < n; i++) {
        char *e = g_markup_escape_text(rows[2 * i], -1);
        wn = fmax(wn, text_w(cr, "Sans 8.5", e));
        g_free(e);
    }
    for (int i = 0; i < n; i++) {
        dim(cr);
        put(cr, "Sans 8.5", rows[2 * i], x2 + 4, y2, 0);
        ink(cr);
        put_max(cr, "Sans 8.5", rows[2 * i + 1], x2 + wn + 12, y2, colw - wn - 2);
        y2 += 13.5;
    }
    y = fmax(y1, y2) + 14;

    /* los Zernike: término, ondas, nm, ±1σ y una barra con el signo y el tamaño de cada uno */
    y = section(cr, M, y, CW, _("Zernike (Noll, ondas RMS a la longitud de onda de la prueba)"));
    Col zc[6] = { { "", 4, 0, 0 }, { _("término"), 36, 0, 140 }, { _("ondas"), 222, 2, 0 }, { "nm", 272, 2, 0 },
                  { _("± 1σ formal"), 340, 2, 0 }, { "", 0, 0, 0 } };
    y = grid_head(cr, M, y, CW, zc, 5);
    double zmax = 0.02;
    for (int k = 0; k < ST_NZ; k++) zmax = fmax(zmax, fabs(r->p[9 + k]));
    double bx0 = M + 360, bw = CW - 360 - 8, bmid = bx0 + bw / 2;
    for (int k = 0; k < ST_NZ; k++) {
        char cells[5][64];
        double z = r->p[9 + k];
        snprintf(cells[0], 64, "Z%d", ST_ZKEYS[k]);
        snprintf(cells[1], 64, "%s", st_zname(ST_ZKEYS[k]));
        snprintf(cells[2], 64, "%+.4f", z);
        snprintf(cells[3], 64, "%+.1f", z * st->lambda_nm);
        snprintf(cells[4], 64, "%.4f", r->sig[9 + k]);
        grid_row(cr, M, y, CW, k, zc, 5, cells);
        double L = z / zmax * (bw / 2 - 2);
        if (z >= 0) gold(cr); else cairo_set_source_rgb(cr, 0.25, 0.45, 0.75);
        cairo_rectangle(cr, z >= 0 ? bmid : bmid + L, y - 7.5, fabs(L), 7);
        cairo_fill(cr);
        y += 13.5;
    }
    rule(cr);
    cairo_rectangle(cr, bmid - 0.3, y - 13.5 * ST_NZ - 10, 0.6, 13.5 * ST_NZ);
    cairo_fill(cr);
    y += 10;
    view(&d, M, y, CW, BOTTOM - y, s, base, V_WAVE);

    /* Página 2: el ajuste, los avisos, las notas y el star test del telescopio con esas aberraciones */
    next_page(&d);
    char head[400];
    st_headline(st, head, sizeof head);
    double hf = draw_fit_height(CW);
    fit_view(&d, M, TOP, CW, hf, r, head, base);
    y = TOP + hf + 12;
    if (r->nwarn) {
        GString *g = g_string_new("");
        g_string_append_printf(g, "<b>%s</b>", _("Avisos"));
        for (int k = 0; k < r->nwarn; k++) {
            char w[600];
            st_warning_text(&r->warn[k], st->lambda_nm, w, sizeof w);
            char *e = g_markup_escape_text(w, -1);
            g_string_append_printf(g, "\n• %s", e);
            g_free(e);
        }
        cairo_set_source_rgb(cr, 0.62, 0.32, 0.05);
        y = para(cr, M, y, CW, "Sans 7.5", g->str) + 8;
        g_string_free(g, TRUE);
    }
    y = notes(cr, y, _("Recuperación de fase con diversidad de foco: las dos imágenes se ajustan juntas con un modelo "
                       "de difracción (PSF = |FFT{P·exp(i2πW)}|², Zernike de Noll) con las mismas aberraciones, "
                       "el desenfoque y el centrado de cada una, un desenfoque gaussiano común (seeing y cámara) "
                       "y una gamma. El Strehl es el pico de la imagen en el mejor foco sobre el de la pupila "
                       "perfecta. Las incertidumbres son formales e indicativas, y el P-V depende de pocos puntos "
                       "del borde: usá el RMS y el Strehl como indicadores principales. La coma suele ser de "
                       "colimación, por eso las cifras principales van sin ella salvo que se pida."), st->notes) + 12;
    view(&d, M, y, CW, BOTTOM - y, s, base, V_STARTEST);

    /* Página 3: MTF y energía encerrada */
    next_page(&d);
    mtf_ee(&d, TOP, (BOTTOM - TOP - 14) / 2, s, base);
    return doc_end(&d, sf);
}

/* ---------- la medición de seeing ---------- */

static void see_view(Doc *d, double x, double y, double w, double h, const TsSeeResult *r, const TsSeePlot *p,
                     const DrawOpts *base, int panel)
{
    DrawOpts o = *base;
    o.print = 1;
    o.night = 0;
    cairo_t *cr = d->cr;
    cairo_save(cr);
    cairo_rectangle(cr, x, y, w, h);
    cairo_clip(cr);
    cairo_translate(cr, x + 6, y + 4);
    draw_seeing(cr, w - 12, h - 8, r, p, NULL, &o, panel);
    cairo_restore(cr);
    rule(cr);
    cairo_set_line_width(cr, 0.6);
    cairo_rectangle(cr, x, y, w, h);
    cairo_stroke(cr);
}

int ts_report_seeing(const char *path, const TsStudy *st, const TsSeePlot *p, const DrawOpts *base)
{
    char title[200];
    study_name(st, title, sizeof title);
    cairo_surface_t *sf;
    Doc d;
    if (!doc_begin(&d, &sf, path, title, _("Medición de seeing"))) return 0;
    cairo_t *cr = d.cr;
    const TsSeeResult *r = &st->see.res;
    const TsSeeing *g = &st->see;
    const TsScope *sc = &st->scope;

    /* Página 1: las cifras, la medición, los métodos y los avisos */
    next_page(&d);
    Card c[4];
    c[0].label = _("Seeing a 500 nm");
    snprintf(c[0].value, sizeof c[0].value, "%.2f″", r->eps_500);
    snprintf(c[0].note, sizeof c[0].note, _("Antoniadi %s · Pick. %d"), ts_antoniadi_roman(r->antoniadi), r->pickering);
    c[1].label = _("Al cenit");
    if (isfinite(r->eps_500z)) {
        snprintf(c[1].value, sizeof c[1].value, "%.2f″", r->eps_500z);
        snprintf(c[1].note, sizeof c[1].note, _("estrella a %.0f° de altura"), r->altitude);
    } else {
        snprintf(c[1].value, sizeof c[1].value, "—");
        snprintf(c[1].note, sizeof c[1].note, "%s", _("sin la altura"));
    }
    c[2].label = _("r0 a 500 nm");
    snprintf(c[2].value, sizeof c[2].value, "%.1f cm", 100 * r->r0_500);
    snprintf(c[2].note, sizeof c[2].note, "D/r0 = %.1f", r->D_r0);
    c[3].label = _("τ0 a 500 nm");
    if (isfinite(r->tau0_500)) {
        snprintf(c[3].value, sizeof c[3].value, "%.1f ms", 1000 * r->tau0_500);
        snprintf(c[3].note, sizeof c[3].note, _("viento V %.1f m/s"), r->V);
    } else {
        snprintf(c[3].value, sizeof c[3].value, "—");
        snprintf(c[3].note, sizeof c[3].note, "%s", _("V sin determinar"));
    }
    double y = cards(cr, TOP, c, 4) + 22;

    char v[16][96];
    const char *rows[32];
    int n = 0;
    double colw = (CW - 18) / 2;
    char *vb = g_path_get_basename(g->video);
    ROW(_("Video"), "%s", vb);
    g_free(vb);
    char when[64];
    jd_text(r->start_jd, when, sizeof when);
    if (when[0]) ROW(_("Fecha"), "%s", when);
    if (r->fps > 0) ROW(_("Cuadros"), _("%d de %d, %.0f fps, %.0f s"), r->nvalid, r->N, r->fps, r->duration);
    else ROW(_("Cuadros"), _("%d de %d, sin fps"), r->nvalid, r->N);
    ROW(_("Exposición"), g->exp_ms > 0 ? "%.1f ms" : "—", g->exp_ms);
    ROW(_("Instrumento"), "%s", sc->name[0] ? sc->name : _("sin nombre"));
    ROW(_("Abertura"), "%.0f mm", sc->aperture);
    ROW(_("Escala"), r->scale_from_drift ? _("%.3f″/px (por la deriva)") : _("%.3f″/px"), r->scale_as);
    ROW(_("Luz"), "%.0f nm", st->lambda_nm);
    if (r->star[0]) ROW(_("Estrella"), r->altitude > 0 ? _("%s a %.0f°") : "%s", r->star, r->altitude);
    else if (r->altitude > 0) ROW(_("Altura"), "%.0f°", r->altitude);
    double y1 = table(cr, M, y, colw, _("La medición"), rows, n);

    n = 0;
    ROW(_("Movimiento usado"), _("σ %.3f″ (%s)"), r->sigma_used,
        r->axis_used == SE_AXIS_BOTH ? _("x e y") : r->drift_axis ? _("perpendicular a la deriva") : _("eje de menor movimiento"));
    ROW(_("σx / σy"), "%.3f″ / %.3f″", r->sigma_x, r->sigma_y);
    if (isfinite(r->vdx)) ROW(_("Deriva"), "%.2f″/s", hypot(r->vdx, r->vdy));
    ROW(_("Rechazadas"), _("%d posiciones"), r->nrej);
    ROW(_("Strehl instantáneo"), _("mediana %.2f, p90 %.2f"), r->strehl_med, r->strehl_p90);
    ROW(_("Seeing a la λ"), "%.2f″", r->eps_lam);
    if (isfinite(r->r0_B_lo))
        ROW(_("Si V = 4 a 25 m/s"), _("seeing %.2f″ a %.2f″"), 0.98 * 500e-9 / (r->r0_B_hi * pow(500e-9 / (st->lambda_nm * 1e-9), 1.2)) * 206264.806,
            0.98 * 500e-9 / (r->r0_B_lo * pow(500e-9 / (st->lambda_nm * 1e-9), 1.2)) * 206264.806);
    double y2 = table(cr, M + colw + 18, y, colw, _("El movimiento"), rows, n);
    y = fmax(y1, y2) + 14;

    /* r0 y seeing por método */
    y = section(cr, M, y, CW, _("r0 y seeing (500 nm, a la altura observada) por método"));
    Col mc[3] = { { "", 4, 0, 330 }, { _("r0 a la λ"), CW - 110, 2, 0 }, { _("seeing a 500 nm"), CW - 4, 2, 0 } };
    y = grid_head(cr, M, y, CW, mc, 3);
    double lam = st->lambda_nm * 1e-9;
    struct { const char *name; double r0; } MT[5] = {
        { _("A · varianza, fórmula clásica (Kolmogorov)"), r->r0_A },
        { _("B · varianza con el modelo completo (principal)"), r->r0_B },
        { _("C · función de estructura temporal"), r->r0_C },
        { _("D · MTF del apilado de exposición larga"), r->r0_Dle },
        { _("D · MTF del apilado de exposición corta"), r->r0_Dse } };
    for (int k = 0; k < 5; k++) {
        char cells[3][64];
        snprintf(cells[0], 64, "%s", MT[k].name);
        if (isfinite(MT[k].r0)) {
            snprintf(cells[1], 64, "%.2f cm", 100 * MT[k].r0);
            snprintf(cells[2], 64, "%.2f″", 0.98 * 500e-9 / (MT[k].r0 * pow(500e-9 / lam, 1.2)) * 206264.806);
        } else { snprintf(cells[1], 64, "—"); snprintf(cells[2], 64, "—"); }
        grid_row(cr, M, y, CW, k, mc, 3, cells);
        y += 13.5;
    }
    y += 10;

    GString *gs = g_string_new("");
    if (r->nwarn) {
        g_string_append_printf(gs, "<b>%s</b>", _("Avisos"));
        for (int k = 0; k < r->nwarn; k++) {
            char *e = g_markup_escape_text(r->warn[k], -1);
            g_string_append_printf(gs, "\n• %s", e);
            g_free(e);
        }
        cairo_set_source_rgb(cr, 0.62, 0.32, 0.05);
        y = para(cr, M, y, CW, "Sans 7.5", gs->str) + 8;
    }
    g_string_free(gs, TRUE);
    y = notes(cr, y, _("El seeing se mide con el movimiento de la imagen (tip-tilt) cuadro a cuadro, sin la deriva, comparado con un "
                       "modelo de la turbulencia (G-tilt, von Kármán con escala externa L0, flujo congelado) que tiene en cuenta la "
                       "exposición, la deriva quitada y el pasa-altos, con el mismo tratamiento que los datos (método B). Seeing = "
                       "0,98 λ/r0; r0 escala como λ^1,2 y, al cenit, como cos(z)^0,6. τ0 = 0,314 r0/V. Antoniadi y Pickering son "
                       "equivalencias aproximadas. Es el análisis de seeing-android (seeing_tau0.py 2.5)."), st->notes) + 10;
    if (BOTTOM - y > 150) see_view(&d, M, y, CW, BOTTOM - y, r, p, base, SP_SERIES);

    /* Página 2: la deriva y el Strehl */
    next_page(&d);
    double h2 = (BOTTOM - TOP - 12) / 2;
    see_view(&d, M, TOP, CW, h2, r, p, base, SP_DRIFT);
    see_view(&d, M, TOP + h2 + 12, CW, h2, r, p, base, SP_STREHL);

    /* Página 3: dispersión, función de estructura, espectro y apilados */
    next_page(&d);
    double hw = (CW - 12) / 2, hh = (BOTTOM - TOP - 12) / 2;
    see_view(&d, M, TOP, hw, hh, r, p, base, SP_SCATTER);
    see_view(&d, M + hw + 12, TOP, hw, hh, r, p, base, SP_SF);
    see_view(&d, M, TOP + hh + 12, hw, hh, r, p, base, SP_PSD);
    see_view(&d, M + hw + 12, TOP + hh + 12, hw, hh, r, p, base, SP_STACKS);
    return doc_end(&d, sf);
}

/* ---------- la ficha del instrumento ---------- */

/* Una vista dibujada más grande y achicada, para que las letras de los gráficos acompañen el tamaño de la ficha. */
static void small_view(cairo_t *cr, double x, double y, double w, double h, double k, const Sim *s, const DrawOpts *base,
                       int v, double eps)
{
    DrawOpts o = *base;
    o.view = v;
    o.print = 1;
    o.night = 0;
    cairo_save(cr);
    cairo_rectangle(cr, x, y, w, h);
    cairo_clip(cr);
    cairo_translate(cr, x, y);
    cairo_scale(cr, 1 / k, 1 / k);   /* k > 1: se dibuja k veces más grande y se achica */
    if (v < 0) draw_mtf_compare(cr, w * k, h * k, eps, &o);
    else draw_view(cr, w * k, h * k, s, &o);
    cairo_restore(cr);
    rule(cr);
    cairo_set_line_width(cr, 0.6);
    cairo_rectangle(cr, x, y, w, h);
    cairo_stroke(cr);
}

static void sheet_body(Doc *d, const TsScope *sc, const TsSheetIn *in, const TsSheet *h, const Sim *perfect,
                       const DrawOpts *base)
{
    cairo_t *cr = d->cr;
    char v[16][96];
    const char *rows[32];
    int n = 0;
    double gap = 16, colw = (CW - gap) / 2, x2 = M + colw + gap;
    const char *rf = RF;
    double rh = RH;
    RF = "Sans 7.5";
    RH = 11.2;

    Card c[4];
    c[0].label = _("Resolución (Dawes)");
    snprintf(c[0].value, sizeof c[0].value, "%.2f″", h->dawes);
    snprintf(c[0].note, sizeof c[0].note, _("Rayleigh %.2f″"), h->rayleigh);
    c[1].label = _("Luz respecto del ojo");
    snprintf(c[1].value, sizeof c[1].value, "%.0f×", h->gain);
    snprintf(c[1].note, sizeof c[1].note, _("%+.1f magnitudes"), h->gain_mag);
    c[2].label = _("Magnitud límite visual");
    snprintf(c[2].value, sizeof c[2].value, "%.1f", h->mlim_vis);
    snprintf(c[2].note, sizeof c[2].note, _("ojo entrenado: %.1f"), h->mlim_vis_trained);
    c[3].label = _("Con la cámara");
    snprintf(c[3].value, sizeof c[3].value, "%.1f", h->mlim_ccd[1]);
    snprintf(c[3].note, sizeof c[3].note, _("%.0f s, señal/ruido %.0f"), in->exp_s[1], in->snr);
    double y = cards(cr, TOP - 4, c, 4) + 18;

    /* izquierda: el instrumento y la cámara; derecha: la resolución y los aumentos */
    ROW(_("Tipo"), "%s", _(TS_TYPE_NAMES[sc->type]));
    ROW(_("Abertura, focal"), "%.0f / %.0f mm, f/%.1f", sc->aperture, sc->focal, h->N);
    if (sc->obstruction > 0) ROW(_("Obstrucción"), _("%.0f %% (área %.0f %%)"), 100 * sc->obstruction, 100 * h->obs_area);
    else ROW(_("Obstrucción"), "—");
    if (sc->vanes > 0) ROW(_("Araña"), _("%d × %.1f mm (área %.1f %%)"), sc->vanes, sc->vane_mm, 100 * h->spider_area);
    if (sc->mirrors) {
        int k = ts_coat_find(TS_MIRROR_COATS, TS_NMIRRCOAT, sc->reflect);
        if (k >= 0) ROW(_("Espejos"), _("%d, %s (%.1f %%)"), sc->mirrors, _(TS_MIRROR_COATS[k].name), 100 * sc->reflect);
        else ROW(_("Espejos"), _("%d × %.1f %%"), sc->mirrors, 100 * sc->reflect);
    }
    if (sc->glass) {
        int k = ts_coat_find(TS_LENS_COATS, TS_NLENSCOAT, sc->transmit);
        ROW(_("Superficies de vidrio"), _("%d × %.1f %%"), sc->glass, 100 * sc->transmit);
        if (k >= 0) ROW(_("Tratamiento"), "%s", _(TS_LENS_COATS[k].name));
    }
    if (sc->type != TS_NEWTON) {
        int k = in->diagonal >= 0 && in->diagonal < TS_NDIAG ? in->diagonal : 0;
        ROW(_("En visual"), "%s", _(TS_DIAGONALS[k].name));
    }
    ROW(_("Transmisión"), _("%.0f %% (visual %.0f %%)"), 100 * h->T, 100 * h->T_vis);
    ROW(_("Abertura equivalente"), _("%.0f mm libres"), h->D_eq);
    ROW(_("Escala en el foco"), "%.1f″/mm", h->plate_scale);
    double y1 = table(cr, M, y, colw, _("El instrumento"), rows, n) + 6;
    n = 0;
    ROW(_("Píxel"), h->cam_assumed ? _("%.2f µm (supuesto)") : "%.2f µm", h->cam_pixel);
    ROW(_("Escala"), _("%.3f″/px (%.2f px por λ/D)"), h->cam_scale, h->px_per_lod);
    ROW(_("Nyquist"), h->barlow_nyquist >= 1 ? _("f/%.1f (Barlow %.2g×)") : _("f/%.1f (reductor %.2g×)"), h->N_nyquist, h->barlow_nyquist);
    ROW(_("Estrella (FWHM)"), _("%.2f″ con seeing de %.1f″"), h->fwhm_eff, in->seeing);
    ROW(_("Magnitud límite"), "%.1f · %.1f · %.1f", h->mlim_ccd[0], h->mlim_ccd[1], h->mlim_ccd[2]);
    static char expl[64];
    snprintf(expl, sizeof expl, _("en %.0f · %.0f · %.0f s"), in->exp_s[0], in->exp_s[1], in->exp_s[2]);
    rows[2 * n] = "";
    rows[2 * n + 1] = expl;
    n++;
    y1 = table(cr, M, y1, colw, _("Con la cámara"), rows, n);

    n = 0;
    ROW(_("Rayleigh · Dawes · Sparrow"), "%.2f″ · %.2f″ · %.2f″", h->rayleigh, h->dawes, h->sparrow);
    ROW(_("Disco de Airy"), _("radio %.2f″ = %.1f µm"), h->airy_as, h->airy_um);
    ROW(_("Primer cero"), "%.3f λ/D", h->first_zero);
    ROW(_("Energía en el disco"), "%.1f %%", 100 * h->ee_core);
    ROW(_("Primer anillo"), _("%.1f %% del pico"), 100 * h->ring1);
    if (sc->obstruction > 0) ROW(_("Pico relativo"), _("%.0f %% de la abertura libre"), 100 * h->peak_rel);
    if (h->ca_index > 0)
        ROW(_("Índice CA"), _("%.1f · %s (%d de 4)"), h->ca_index, _(TS_CA_CRITERIA[h->ca_grade]), h->ca_grade);
    if (h->ca_index > 0) ROW(_("Color"), "%s", _(TS_CA_TEXT[h->ca_grade]));
    if (h->coma_field_mm > 0) ROW(_("Campo sin coma"), _("%.1f mm (%.0f″)"), h->coma_field_mm, h->coma_field_mm * h->plate_scale);
    double y2 = table(cr, x2, y, colw, _("Resolución y difracción"), rows, n) + 6;
    n = 0;
    ROW(_("Mínimo útil"), _("%.0f× (pupila de %.0f mm)"), h->mag_min, in->eye_pupil);
    ROW(_("Resolutivo"), "%.0f× – %.0f×", h->mag_res_lo, h->mag_res_hi);
    ROW(_("Máximo habitual"), _("%.0f× (pupila de 0,5 mm)"), h->mag_max);
    ROW(_("Estrellas dobles"), _("%.0f× (pupila de 0,33 mm)"), h->mag_doubles);
    ROW(_("Extremo"), _("%.0f× (0,25 mm, seeing excelente)"), h->mag_extreme);
    y2 = table(cr, x2, y2, colw, _("Aumentos"), rows, n) + 2;
    Col ec[4] = { { _("ocular"), 4, 0, 0 }, { _("aumento"), colw * 0.47, 2, 0 }, { _("pupila"), colw * 0.72, 2, 0 },
                  { _("campo"), colw - 4, 2, 0 } };
    y2 = grid_head(cr, x2, y2, colw, ec, 4);
    for (int k = 0; k < SH_NEYE; k++) {
        char cells[4][64];
        snprintf(cells[0], 64, _("%.0f mm (%.0f°)"), h->eye_f[k], in->eyepiece_afov);
        snprintf(cells[1], 64, "%.0f×", h->eye_mag[k]);
        snprintf(cells[2], 64, "%.2f mm", h->eye_pupil[k]);
        snprintf(cells[3], 64, "%.0f′", h->eye_field[k]);
        grid_row(cr, x2, y2, colw, k, ec, 4, cells);
        if (h->eye_mag[k] > h->mag_extreme + 0.5 || h->eye_pupil[k] > in->eye_pupil) {
            cairo_set_source_rgba(cr, 1, 1, 1, 0.55);
            cairo_rectangle(cr, x2, y2 - RH + 3.5, colw, RH);
            cairo_fill(cr);
        }
        y2 += RH;
    }
    y = fmax(y1, y2) + 8;

    /* la Luna y los planetas, en dos mitades */
    y = section(cr, M, y, CW, _("Detalle mínimo en la Luna y los planetas (límite de Dawes)"));
    double y0 = y;
    for (int half = 0; half < 2; half++) {
        double x = half ? x2 : M;
        Col pc[3] = { { "", 4, 0, 0 }, { _("diámetro aparente"), colw * 0.42, 2, 0 }, { _("detalle mínimo"), colw - 4, 2, 0 } };
        y = grid_head(cr, x, y0, colw, pc, 3);
        for (int k = half * 4; k < half * 4 + 4; k++) {
            char cells[3][64];
            snprintf(cells[0], 64, "%s", _(TS_PLANETS[k].name));
            snprintf(cells[1], 64, k ? "%.1f″" : "%.0f″", TS_PLANETS[k].diam_as);
            snprintf(cells[2], 64, k ? "%.0f km" : _("%.1f km (%.1f con seeing)"), h->plan_km[k], h->moon_km_seeing);
            grid_row(cr, x, y, colw, k - half * 4, pc, 3, cells);
            y += RH;
        }
    }
    y += 4;

    /* los gráficos: la estrella ideal y su perfil; la MTF y la energía encerrada en un renglón */
    double rest = BOTTOM - y, hf = rest * 0.5, hm = rest - hf - 8;
    small_view(cr, M, y, CW, hf, 1.45, perfect, base, V_FOCUS, 0);
    small_view(cr, M, y + hf + 8, colw, hm, 1.6, perfect, base, -1, sc->obstruction);
    small_view(cr, x2, y + hf + 8, colw, hm, 1.6, perfect, base, V_EE, 0);
    RF = rf;
    RH = rh;
}

void ts_sheet_page(cairo_t *cr, const TsScope *sc, const TsSheetIn *in, const TsSheet *sh, const Sim *perfect,
                   const DrawOpts *base)
{
    Doc d;
    memset(&d, 0, sizeof d);
    d.cr = cr;
    d.page = 1;
    d.title = sc->name[0] ? sc->name : _("sin nombre");
    d.kind = _("Características del instrumento");
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(d.stamp, sizeof d.stamp, "%Y-%m-%d %H:%M", &tm);
    cairo_save(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_rectangle(cr, 0, 0, PW, PH);
    cairo_fill(cr);
    header(&d);
    sheet_body(&d, sc, in, sh, perfect, base);
    footer(&d);
    cairo_restore(cr);
}

int ts_report_sheet(const char *path, const TsScope *sc, const TsSheetIn *in, const TsSheet *sh, const Sim *perfect,
                    const DrawOpts *base)
{
    cairo_surface_t *sf = cairo_pdf_surface_create(path, PW, PH);
    if (cairo_surface_status(sf) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(sf); return 0; }
    cairo_pdf_surface_set_metadata(sf, CAIRO_PDF_METADATA_TITLE, sc->name);
    cairo_pdf_surface_set_metadata(sf, CAIRO_PDF_METADATA_CREATOR, "Sculptor Telescopium " TS_VERSION);
    cairo_t *cr = cairo_create(sf);
    ts_sheet_page(cr, sc, in, sh, perfect, base);
    cairo_show_page(cr);
    cairo_destroy(cr);
    cairo_surface_finish(sf);
    int ok = cairo_surface_status(sf) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(sf);
    return ok;
}

/* ---------- el informe de un sistema óptico ---------- */

static void sys_body(Doc *d, int page, const RtPlot *P, const char *notes)
{
    cairo_t *cr = d->cr;
    const RtSystem *s = &P->sys;
    const RtSummary *u = &P->sum;
    DrawOpts o;
    draw_opts_default(&o);
    o.print = 1;
    o.night = 0;
    const char *rf = RF;
    double rh = RH;
    RF = "Sans 7.5";
    RH = 11.2;
    if (page == 0) {
        Card c[4];
        c[0].label = _("Focal");
        snprintf(c[0].value, sizeof c[0].value, "%.0f mm", u->par.efl);
        snprintf(c[0].note, sizeof c[0].note, _("f/%.2f, abertura %.0f mm"), u->par.f_number, s->aperture);
        c[1].label = _("Strehl policromático");
        snprintf(c[1].value, sizeof c[1].value, "%.3f", u->strehl_poly);
        snprintf(c[1].note, sizeof c[1].note, _("%.3f a %.0f nm"), u->strehl[0], s->wl[0] * 1000);
        c[2].label = _("Espectro secundario");
        if (u->sec_spectrum > 1e-6) {
            snprintf(c[2].value, sizeof c[2].value, "%.2f mm", u->sec_spectrum);
            snprintf(c[2].note, sizeof c[2].note, "F/%.0f", u->par.efl / u->sec_spectrum);
        } else {
            snprintf(c[2].value, sizeof c[2].value, "—");
            snprintf(c[2].note, sizeof c[2].note, "%s", _("sin color (espejos)"));
        }
        c[3].label = _("Puntos en foco (RMS)");
        snprintf(c[3].value, sizeof c[3].value, "%.1f µm", u->spot_rms[0] * 1000);
        snprintf(c[3].note, sizeof c[3].note, _("Airy %.1f µm de radio"), u->airy_um);
        double y = cards(cr, TOP - 4, c, 4) + 16;
        /* la tabla de superficies */
        y = section(cr, M, y, CW, _("Superficies"));
        Col sc[8] = { { "#", 4, 0, 0 }, { "", 22, 0, 90 }, { _("radio"), 200, 2, 0 }, { _("cónica"), 262, 2, 0 },
                      { "a4", 326, 2, 0 }, { "a6", 392, 2, 0 }, { _("espesor"), 450, 2, 0 }, { _("vidrio"), 462, 0, 70 } };
        y = grid_head(cr, M, y, CW, sc, 8);
        for (int i = 0; i < s->n && i < 16; i++) {
            const RtSurf *f = &s->s[i];
            char cells[8][64];
            snprintf(cells[0], 64, "%d", i + 1);
            snprintf(cells[1], 64, "%s", f->note[0] ? _(f->note) : "");
            if (f->r == 0 || fabs(f->r) > 1e5) snprintf(cells[2], 64, "%s", _("plana")); else snprintf(cells[2], 64, "%.3f", f->r);
            snprintf(cells[3], 64, f->k ? "%.5f" : "0", f->k);
            snprintf(cells[4], 64, f->a[0] ? "%.3e" : "0", f->a[0]);
            snprintf(cells[5], 64, f->a[1] ? "%.3e" : "0", f->a[1]);
            snprintf(cells[6], 64, "%.3f", f->t);
            snprintf(cells[7], 64, "%s", !strcasecmp(f->glass, "MIRROR") ? _("espejo") : f->glass[0] ? f->glass : _("aire"));
            grid_row(cr, M, y, CW, i, sc, 8, cells);
            y += RH;
        }
        y += 6;
        /* los números por λ */
        y = section(cr, M, y, CW, _("Por longitud de onda (en el eje, en el plano imagen)"));
        Col lc[6] = { { "λ", 4, 0, 0 }, { _("foco paraxial"), 150, 2, 0 }, { _("RMS del frente de onda"), 270, 2, 0 },
                      { "Strehl", 340, 2, 0 }, { _("puntos RMS"), 430, 2, 0 }, { _("peso"), CW - 4, 2, 0 } };
        y = grid_head(cr, M, y, CW, lc, 6);
        for (int k = 0; k < s->nw; k++) {
            char cells[6][64];
            snprintf(cells[0], 64, "%.1f nm", s->wl[k] * 1000);
            snprintf(cells[1], 64, "%+.4f mm", u->focus_lam[k]);
            snprintf(cells[2], 64, "%.4f λ (λ/%.0f)", u->rms_w[k], u->rms_w[k] > 1e-6 ? 1 / u->rms_w[k] : 0);
            snprintf(cells[3], 64, "%.3f", u->strehl[k]);
            snprintf(cells[4], 64, "%.2f µm", u->spot_rms[k] * 1000);
            snprintf(cells[5], 64, "%.2f", s->wt[k]);
            grid_row(cr, M, y, CW, k, lc, 6, cells);
            y += RH;
        }
        y += 8;
        double hl = 150;
        draw_rt_layout(cr, M, y, CW, hl, P, &o);
        y += hl + 6;
        double hg = BOTTOM - y - (notes && notes[0] ? 40 : 4);
        draw_rt_la(cr, M, y, (CW - 10) / 2, hg, P, &o);
        draw_rt_focus(cr, M + (CW + 10) / 2, y, (CW - 10) / 2, hg, P, &o);
        if (notes && notes[0]) { dim(cr); para(cr, M, BOTTOM - 34, CW, "Sans 7.5", notes); }
    } else {
        double h1 = 320;
        draw_rt_spots(cr, M, TOP - 6, CW, h1, P, &o, 1);
        double y = TOP - 6 + h1 + 6, h2 = 190;
        draw_rt_fans(cr, M, y, CW, h2, P, &o);
        draw_rt_wave(cr, M, y + h2 + 6, CW, BOTTOM - (y + h2 + 6), P, &o);
    }
    RF = rf;
    RH = rh;
}

void ts_system_page(cairo_t *cr, int page, const RtPlot *P, const char *notes)
{
    Doc d;
    memset(&d, 0, sizeof d);
    d.cr = cr;
    d.page = page + 1;
    d.title = P->sys.name[0] ? P->sys.name : _("Sistema óptico");
    d.kind = _("Sistema óptico");
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(d.stamp, sizeof d.stamp, "%Y-%m-%d %H:%M", &tm);
    cairo_save(cr);
    cairo_set_source_rgb(cr, 1, 1, 1);
    cairo_rectangle(cr, 0, 0, PW, PH);
    cairo_fill(cr);
    header(&d);
    sys_body(&d, page, P, notes);
    footer(&d);
    cairo_restore(cr);
}

int ts_report_system(const char *path, const RtPlot *P, const char *notes)
{
    cairo_surface_t *sf = cairo_pdf_surface_create(path, PW, PH);
    if (cairo_surface_status(sf) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(sf); return 0; }
    cairo_pdf_surface_set_metadata(sf, CAIRO_PDF_METADATA_TITLE, P->sys.name);
    cairo_pdf_surface_set_metadata(sf, CAIRO_PDF_METADATA_CREATOR, "Sculptor Telescopium " TS_VERSION);
    cairo_t *cr = cairo_create(sf);
    for (int p = 0; p < TS_SYSTEM_PAGES; p++) {
        ts_system_page(cr, p, P, notes);
        cairo_show_page(cr);
    }
    cairo_destroy(cr);
    cairo_surface_finish(sf);
    int ok = cairo_surface_status(sf) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(sf);
    return ok;
}
