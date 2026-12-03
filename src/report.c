/* Telescopium — informes en PDF (Cairo), para imprimir o mandar.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * A4 vertical, en el idioma de la aplicación. Cada página: una franja azul noche con el medallón, el nombre del
 * estudio y su tipo; el cuerpo; y el pie con la fecha, la versión y el número de página. La primera página empieza
 * con las cifras principales en tarjetas; las tablas tienen las columnas alineadas (los números a la derecha) y
 * renglones alternados. Las vistas son las mismas de la ventana (draw.c), con la paleta de papel. */
#include "report.h"
#include "i18n.h"
#include "version.h"
#include "sttext.h"
#include "app_icon_img.h"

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
#define BAND 66.0          /* la franja de arriba */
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
    cairo_surface_t *medal;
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

static cairo_status_t read_mem(void *closure, unsigned char *data, unsigned int len)
{
    const unsigned char **p = closure;
    memcpy(data, *p, len);
    *p += len;
    return CAIRO_STATUS_SUCCESS;
}

static void header(Doc *d)
{
    cairo_t *cr = d->cr;
    navy(cr);
    cairo_rectangle(cr, 0, 0, PW, BAND);
    cairo_fill(cr);
    gold(cr);
    cairo_rectangle(cr, 0, BAND, PW, 1.6);
    cairo_fill(cr);
    double x = M;
    if (d->medal) {
        double s = 46, k = s / cairo_image_surface_get_width(d->medal);
        cairo_save(cr);
        cairo_translate(cr, M, (BAND - s) / 2);
        cairo_scale(cr, k, k);
        cairo_set_source_surface(cr, d->medal, 0, 0);
        cairo_paint(cr);
        cairo_restore(cr);
        x += s + 12;
    }
    cairo_set_source_rgb(cr, 0.851, 0.690, 0.329);
    dr_text(cr, "Sans Bold 7.5", "S C U L P T O R   T E L E S C O P I U M", x, 24, 0);
    cairo_set_source_rgb(cr, 0.96, 0.95, 0.92);
    char *e = g_markup_escape_text(d->title, -1);
    PangoLayout *ly = layout(cr, "Serif Bold 14", e);
    g_free(e);
    pango_layout_set_width(ly, (int)((PW - M - x - 110) * PANGO_SCALE));
    pango_layout_set_ellipsize(ly, PANGO_ELLIPSIZE_END);
    cairo_move_to(cr, x, 29);
    pango_cairo_show_layout(cr, ly);
    g_object_unref(ly);
    cairo_set_source_rgb(cr, 0.62, 0.65, 0.72);
    put(cr, "Sans 8", d->kind, PW - M, 24, 2);
    put(cr, "Sans 8", d->stamp, PW - M, 38, 2);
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
    const unsigned char *p = app_icon_png[G_N_ELEMENTS(app_icon_png) - 1].png;
    d->medal = cairo_image_surface_create_from_png_stream(read_mem, &p);
    if (cairo_surface_status(d->medal) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(d->medal); d->medal = NULL; }
    cairo_pdf_surface_set_metadata(*sf, CAIRO_PDF_METADATA_TITLE, title);
    cairo_pdf_surface_set_metadata(*sf, CAIRO_PDF_METADATA_CREATOR, "Sculptor Telescopium " TS_VERSION);
    return 1;
}

static int doc_end(Doc *d, cairo_surface_t *sf)
{
    footer(d);
    cairo_show_page(d->cr);
    cairo_destroy(d->cr);
    if (d->medal) cairo_surface_destroy(d->medal);
    cairo_surface_finish(sf);
    int ok = cairo_surface_status(sf) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(sf);
    return ok;
}

/* ---------- piezas ---------- */

/* Título de sección: dorado, con una raya fina debajo a todo el ancho w. Devuelve la y donde sigue. */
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
        double t = text_w(cr, "Sans 8.5", e);
        g_free(e);
        if (t > wn) wn = t;
    }
    for (int i = 0; i < n; i++) {
        if (i % 2) { zebra(cr); cairo_rectangle(cr, x, y - 10, w, 13.5); cairo_fill(cr); }
        dim(cr);
        put(cr, "Sans 8.5", rows[2 * i], x + 4, y, 0);
        ink(cr);
        put_max(cr, "Sans 8.5", rows[2 * i + 1], x + wn + 12, y, w - wn - 2);   /* puede entrar un poco en el espacio entre columnas */
        y += 13.5;
    }
    return y;
}

/* Tabla de columnas: alineación por columna (0 izquierda, 2 derecha, con x en el borde derecho). */
typedef struct { const char *head; double x; int align; double maxw; } Col;   /* maxw: 0 sin límite */

static double grid_head(cairo_t *cr, double x, double y, double w, const Col *c, int nc)
{
    (void)w;
    dim(cr);
    for (int k = 0; k < nc; k++) put(cr, "Sans Bold 7.5", c[k].head, x + c[k].x, y, c[k].align);
    return y + 13;
}

static void grid_row(cairo_t *cr, double x, double y, double w, int i, const Col *c, int nc, char cells[][64])
{
    if (i % 2) { zebra(cr); cairo_rectangle(cr, x, y - 10, w, 13.5); cairo_fill(cr); }
    for (int k = 0; k < nc; k++) {
        if (k == 0) dim(cr); else ink(cr);
        if (c[k].maxw > 0) put_max(cr, "Sans 8.5", cells[k], x + c[k].x, y, c[k].maxw);
        else put(cr, "Sans 8.5", cells[k], x + c[k].x, y, c[k].align);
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
    snprintf(c[1].value, sizeof c[1].value, _("%.3f λ"), s->pup.rms);
    snprintf(c[1].note, sizeof c[1].note, s->pup.rms > 1e-6 ? "λ/%.1f" : "—", s->pup.rms > 1e-6 ? 1 / s->pup.rms : 0);
    c[2].label = _("Frente de onda P-V");
    snprintf(c[2].value, sizeof c[2].value, _("%.3f λ"), s->pup.pv);
    snprintf(c[2].note, sizeof c[2].note, s->pup.pv > 1e-6 ? "λ/%.1f" : "—", s->pup.pv > 1e-6 ? 1 / s->pup.pv : 0);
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
    notes(cr, y, _("La imagen de la estrella se calcula por difracción de Fraunhofer (FFT de la pupila) con "
                   "las aberraciones como polinomios de Zernike normalizados de Noll; cada imagen se "
                   "normaliza al pico de la imagen perfecta de la misma pupila, así que el máximo en foco "
                   "es la razón de Strehl. El desenfoque del star test es W020 en ondas P-V: "
                   "Δz = 8·N²·λ·W020."), st->notes);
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
    c[0].label = t->include_coma ? _("Strehl, con coma") : _("Strehl, sin coma");
    snprintf(c[0].value, sizeof c[0].value, "%.3f", h->strehl);
    snprintf(c[0].note, sizeof c[0].note, t->include_coma ? _("sin coma %.3f") : _("con coma %.3f"),
             t->include_coma ? r->nocoma.strehl : r->all.strehl);
    c[1].label = _("Frente de onda RMS");
    snprintf(c[1].value, sizeof c[1].value, _("%.3f λ"), h->rms);
    snprintf(c[1].note, sizeof c[1].note, "λ/%.0f", h->rms > 0 ? 1 / h->rms : 0);
    c[2].label = _("Frente de onda P-V");
    snprintf(c[2].value, sizeof c[2].value, _("%.2f λ"), h->pv);
    snprintf(c[2].note, sizeof c[2].note, "λ/%.1f", h->pv > 0 ? 1 / h->pv : 0);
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
    double y1 = table(cr, M, y, colw, _("La prueba"), rows, n);

    /* el resultado: Strehl, RMS y P-V con coma, sin coma y sin coma ni astigmatismo */
    double x2 = M + colw + 18;
    double y2 = section(cr, x2, y, colw, _("Resultado en el mejor foco"));
    Col col[4] = { { "", 4, 0, colw - 140 }, { _("Strehl"), colw - 96, 2, 0 }, { _("RMS"), colw - 50, 2, 0 }, { _("P-V"), colw - 4, 2, 0 } };
    y2 = grid_head(cr, x2, y2, colw, col, 4);
    const TsStStats *ss[3] = { &r->all, &r->nocoma, &r->nocoma_astig };
    const char *sn[3] = { _("con coma"), _("sin coma"), _("sin coma ni astig.") };
    for (int k = 0; k < 3; k++) {
        char cells[4][64];
        snprintf(cells[0], 64, "%s", sn[k]);
        snprintf(cells[1], 64, "%.3f", ss[k]->strehl);
        snprintf(cells[2], 64, "%.3f", ss[k]->rms);
        snprintf(cells[3], 64, "%.2f", ss[k]->pv);
        grid_row(cr, x2, y2, colw, k, col, 4, cells);
        y2 += 13.5;
    }
    n = 0;
    /* xgettext:no-c-format */
    ROW(_("68 % (con coma)"), _("RMS %.3f – %.3f"), r->rms_lo, r->rms_hi);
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
