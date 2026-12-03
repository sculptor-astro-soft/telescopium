/* Telescopium — informes en PDF (Cairo), para imprimir o mandar.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * A4 vertical. Cada página: el encabezado con el nombre del estudio, el cuerpo y el pie con la fecha, la versión y el
 * número de página. Las vistas son las mismas de la ventana (draw.c), con la paleta de papel. */
#include "report.h"
#include "i18n.h"
#include "version.h"

#include <cairo-pdf.h>
#include <pango/pangocairo.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define PW 595.0           /* A4 en puntos */
#define PH 842.0
#define M 34.0             /* margen */

static void ink(cairo_t *cr) { cairo_set_source_rgb(cr, 0.10, 0.10, 0.13); }
static void dim(cairo_t *cr) { cairo_set_source_rgb(cr, 0.38, 0.40, 0.45); }
static void gold(cairo_t *cr) { cairo_set_source_rgb(cr, 0.62, 0.46, 0.12); }

typedef struct {
    cairo_t *cr;
    int page;
    const char *title;
    char stamp[64];
} Doc;

static void header(Doc *d, const char *subtitle)
{
    cairo_t *cr = d->cr;
    gold(cr);
    cairo_rectangle(cr, M, M + 30, PW - 2 * M, 1.2);
    cairo_fill(cr);
    dim(cr);
    dr_text(cr, "Sans 8", "SCULPTOR TELESCOPIUM", M, M + 8, 0);
    char *e = g_markup_escape_text(subtitle, -1);
    dr_text(cr, "Sans 8", e, PW - M, M + 8, 2);
    g_free(e);
    ink(cr);
    e = g_markup_escape_text(d->title, -1);
    dr_text(cr, "Serif Bold 15", e, M, M + 25, 0);
    g_free(e);
}

static void footer(Doc *d)
{
    cairo_t *cr = d->cr;
    char s[200];
    dim(cr);
    snprintf(s, sizeof s, _("Sculptor Telescopium %s · %s"), TS_VERSION, d->stamp);
    dr_text(cr, "Sans 7", s, M, PH - M + 12, 0);
    snprintf(s, sizeof s, _("página %d"), d->page);
    dr_text(cr, "Sans 7", s, PW - M, PH - M + 12, 2);
}

static void next_page(Doc *d, const char *subtitle)
{
    if (d->page) {
        footer(d);
        cairo_show_page(d->cr);
    }
    d->page++;
    header(d, subtitle);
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
    cairo_set_source_rgb(cr, 0.84, 0.86, 0.89);
    cairo_set_line_width(cr, 0.6);
    cairo_rectangle(cr, x, y, w, h);
    cairo_stroke(cr);
}

/* Una tabla de dos columnas (nombre: valor) desde (x, y); devuelve la y de abajo. */
static double table(cairo_t *cr, double x, double y, double wname, const char *title, const char *const *rows, int n)
{
    gold(cr);
    char *e = g_markup_escape_text(title, -1);
    char t[300];
    snprintf(t, sizeof t, "<b>%s</b>", e);
    g_free(e);
    dr_text(cr, "Sans 9", t, x, y, 0);
    y += 15;
    for (int i = 0; i + 1 < 2 * n; i += 2) {
        dim(cr);
        dr_text(cr, "Sans 8.5", rows[i], x, y, 0);
        ink(cr);
        dr_text(cr, "Sans 8.5", rows[i + 1], x + wname, y, 0);
        y += 13;
    }
    return y;
}

int ts_report_simulation(const char *path, const TsStudy *st, const Sim *s, const DrawOpts *base)
{
    cairo_surface_t *sf = cairo_pdf_surface_create(path, PW, PH);
    if (cairo_surface_status(sf) != CAIRO_STATUS_SUCCESS) { cairo_surface_destroy(sf); return 0; }
    Doc d = { .cr = cairo_create(sf), .title = st->name[0] ? st->name : _("Simulación de difracción") };
    time_t now = time(NULL);
    struct tm tm;
    localtime_r(&now, &tm);
    strftime(d.stamp, sizeof d.stamp, "%Y-%m-%d %H:%M", &tm);
    cairo_t *cr = d.cr;
    const TsScope *sc = &s->scope;
    char sub[200];
    snprintf(sub, sizeof sub, _("Simulación de difracción · %s"), st->created);

    /* Página 1: los datos, los números y el star test */
    next_page(&d, sub);
    char v[24][96];
    const char *rows[48];
    int n = 0;
#define ROW(name, ...) do { snprintf(v[n], sizeof v[n], __VA_ARGS__); rows[2 * n] = (name); rows[2 * n + 1] = v[n]; n++; } while (0)
    ROW(_("Instrumento"), "%s", sc->name[0] ? sc->name : _("sin nombre"));
    ROW(_("Tipo"), "%s", _(TS_TYPE_NAMES[sc->type]));
    ROW(_("Abertura, focal"), "%.0f / %.0f mm, f/%.1f", sc->aperture, sc->focal, sim_fratio(s));
    ROW(_("Obstrucción central"), sc->obstruction > 0 ? "%.0f %%" : "—", 100 * sc->obstruction);
    if (sc->vanes > 0) ROW(_("Araña"), _("%d brazos de %.1f mm a %.0f°"), sc->vanes, sc->vane_mm, sc->vane_angle);
    else ROW(_("Araña"), "—");
    ROW(_("Longitud de onda"), "%.0f nm", s->lambda_nm);
    ROW(_("λ/D"), "%.3f″", sim_lambda_d(s));
    if (sc->pixel_um > 0) {
        double ps = ts_plate_scale(sc->pixel_um, sc->focal);
        ROW(_("Cámara"), "%s, %.2f µm", sc->camera[0] ? sc->camera : "—", sc->pixel_um);
        ROW(_("Escala de placa"), _("%.3f″/px, %.2f px por λ/D"), ps, ps > 0 ? sim_lambda_d(s) / ps : 0);
    }
    double ybot = table(cr, M, M + 58, 112, _("El telescopio"), rows, n);

    n = 0;
    for (int k = 0; k < TS_AB_N; k++)
        ROW(_(TS_AB_NAMES[k]), s->ab.c[k] != 0 ? (TS_AB_HAS_ANGLE[k] ? _("%.3f RMS (%.3f P-V), %.0f°") : _("%.3f RMS (%.3f P-V)")) : "—",
            s->ab.c[k], s->ab.c[k] * ts_term_pv(k, s->ab.tde_start), s->ab.angle[k]);
    double y2 = table(cr, M + 274, M + 58, 108, _("Aberraciones (ondas)"), rows, n);
    if (y2 > ybot) ybot = y2;

    n = 0;
    ROW(_("Strehl"), "%.3f", s->strehl);
    ROW(_("Maréchal"), "%.3f", s->marechal);
    ROW(_("Frente de onda P-V"), s->pup.pv > 1e-6 ? _("%.3f ondas (λ/%.1f)") : "0", s->pup.pv, s->pup.pv > 1e-6 ? 1 / s->pup.pv : 0);
    ROW(_("Frente de onda RMS"), s->pup.rms > 1e-6 ? _("%.3f ondas (λ/%.1f)") : "0", s->pup.rms, s->pup.rms > 1e-6 ? 1 / s->pup.rms : 0);
    ROW(_("Energía 50 % / 80 %"), _("%.2f / %.2f λ/D  (%.2f″ / %.2f″)"), s->ee50, s->ee80, s->ee50 * sim_lambda_d(s),
        s->ee80 * sim_lambda_d(s));
    ROW(_("Star test"), _("±%.1f ondas = ±%.2f mm en el enfocador"), s->defocus, sim_focus_shift(s));
#undef ROW
    ybot = table(cr, M, ybot + 12, 120, _("Resultados"), rows, n) + 8;

    view(&d, M, ybot, PW - 2 * M, PH - M - 20 - ybot, s, base, V_STARTEST);

    /* Página 2: en foco y frente de onda */
    next_page(&d, sub);
    double h = (PH - 2 * M - 70) / 2;
    view(&d, M, M + 44, PW - 2 * M, h, s, base, V_FOCUS);
    view(&d, M, M + 54 + h, PW - 2 * M, h, s, base, V_WAVE);

    /* Página 3: MTF y energía encerrada, y las notas */
    next_page(&d, sub);
    h = (PH - 2 * M - 140) / 2;
    view(&d, M, M + 44, PW - 2 * M, h, s, base, V_MTF);
    view(&d, M, M + 54 + h, PW - 2 * M, h, s, base, V_EE);
    double yn = M + 64 + 2 * h + 6;
    dim(cr);
    PangoLayout *ly = pango_cairo_create_layout(cr);
    PangoFontDescription *fd = pango_font_description_from_string("Sans 7.5");
    pango_layout_set_font_description(ly, fd);
    pango_font_description_free(fd);
    pango_layout_set_width(ly, (int)((PW - 2 * M) * PANGO_SCALE));
    pango_layout_set_wrap(ly, PANGO_WRAP_WORD);
    GString *g = g_string_new(_("La imagen de la estrella se calcula por difracción de Fraunhofer (FFT de la pupila) con "
                                "las aberraciones como polinomios de Zernike normalizados de Noll; cada imagen se "
                                "normaliza al pico de la imagen perfecta de la misma pupila, así que el máximo en foco "
                                "es la razón de Strehl. El desenfoque del star test es W020 en ondas P-V: "
                                "Δz = 8·N²·λ·W020."));
    if (st->notes[0]) { g_string_append(g, "\n\n"); g_string_append(g, st->notes); }
    pango_layout_set_text(ly, g->str, -1);
    g_string_free(g, TRUE);
    cairo_move_to(cr, M, yn);
    pango_cairo_show_layout(cr, ly);
    g_object_unref(ly);

    footer(&d);
    cairo_show_page(cr);
    cairo_destroy(cr);
    cairo_surface_finish(sf);
    int ok = cairo_surface_status(sf) == CAIRO_STATUS_SUCCESS;
    cairo_surface_destroy(sf);
    return ok;
}
