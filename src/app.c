/* Telescopium — ventana principal.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Izquierda: los instrumentos (los telescopios del perfil compartido y los propios), con la pupila de miniatura.
 * Centro: la vista: la estrella en foco, el star test, el frente de onda, la MTF o la energía encerrada.
 * Derecha: las aberraciones, el star test, la luz y cómo se dibuja.
 * Abajo: Strehl, error del frente de onda y escalas; la barra de estado.
 */
#include "app.h"
#include "cli.h"
#include "draw.h"
#include "version.h"
#include "splash.h"
#include "splash_img.h"
#include "app_icon.h"
#include "i18n.h"
#include "sculptor_icons.h"
#include "tp_icons.h"
#include "sttext.h"

#include <gdk/gdkkeysyms.h>
#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "../core/sas_compat.h"

#define CONNECT(w, sig, cb) g_signal_connect(w, sig, G_CALLBACK(cb), a)

enum { SC_PIX, SC_TEXT, SC_INDEX, SC_N };

static void schedule(App *a);
static void set_view(App *a, int v);

/* ---------- utilidades ---------- */

void app_status(App *a, const char *fmt, ...)
{
    char s[1024];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(s, sizeof s, fmt, ap);
    va_end(ap);
    gtk_statusbar_pop(GTK_STATUSBAR(a->statusbar), 1);
    gtk_statusbar_push(GTK_STATUSBAR(a->statusbar), 1, s);
}

static void spin_set(GtkWidget *w, double v) { gtk_spin_button_set_value(GTK_SPIN_BUTTON(w), v); }
static double spin_get(GtkWidget *w) { return gtk_spin_button_get_value(GTK_SPIN_BUTTON(w)); }
static int toggle_get(GtkWidget *w) { return gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(w)); }

static void redraw(App *a) { if (a->area) gtk_widget_queue_draw(a->area); }
void app_redraw(App *a) { redraw(a); }

void app_apply_theme(App *a)
{
    char **files = g_new0(char *, a->n_rc_default + 3);
    int k = 0;
    for (int i = 0; i < a->n_rc_default; i++) files[k++] = g_strdup(a->rc_default[i]);
    if (a->st.classic_theme) files[k++] = g_build_filename(app_datadir(), "themes", "classic.gtkrc", NULL);
    if (a->st.draw.night) files[k++] = g_build_filename(app_datadir(), "themes", "night.gtkrc", NULL);
    gtk_rc_set_default_files(files);
    gtk_rc_reparse_all_for_settings(gtk_settings_get_default(), TRUE);
    gtk_rc_reset_styles(gtk_settings_get_default());
    g_strfreev(files);
    if (a->toolbar) sculptor_toolbar_apply(a->toolbar, a->st.draw.night);
    if (a->scope_store) app_fill_scopes(a);
    redraw(a);
}

/* Un dibujo de Cairo como GdkPixbuf (GTK 2 no tiene gdk_pixbuf_get_from_surface). */
static GdkPixbuf *pixbuf_from_surface(cairo_surface_t *sf)
{
    int w = cairo_image_surface_get_width(sf), h = cairo_image_surface_get_height(sf);
    int ss = cairo_image_surface_get_stride(sf);
    const unsigned char *src = cairo_image_surface_get_data(sf);
    GdkPixbuf *pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, TRUE, 8, w, h);
    unsigned char *dst = gdk_pixbuf_get_pixels(pb);
    int ds = gdk_pixbuf_get_rowstride(pb);
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) {
            uint32_t v = *(const uint32_t *)(src + (size_t)y * ss + 4 * x);
            unsigned al = v >> 24;
            unsigned char *d = dst + (size_t)y * ds + 4 * x;
            for (int c = 0; c < 3; c++) {
                unsigned comp = (v >> (16 - 8 * c)) & 255;
                d[c] = (unsigned char)(al ? comp * 255 / al : 0);   /* Cairo guarda el color premultiplicado */
            }
            d[3] = (unsigned char)al;
        }
    return pb;
}

static GdkPixbuf *pupil_thumb(const TsScope *s, int night, int size)
{
    cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_ARGB32, size, size);
    cairo_t *cr = cairo_create(sf);
    draw_pupil(cr, size / 2.0, size / 2.0, size / 2.0 - 1.5, s, night);
    cairo_destroy(cr);
    cairo_surface_flush(sf);
    GdkPixbuf *pb = pixbuf_from_surface(sf);
    cairo_surface_destroy(sf);
    return pb;
}

/* ---------- la simulación ---------- */

static double fratio(const TsScope *s) { return s->aperture > 0 ? s->focal / s->aperture : 0; }

static void update_info(App *a)
{
    const Sim *s = &a->sim;
    const TsStudy *st = app_study(a);
    if (st && st->kind == TS_STUDY_SYSTEM) {
        char h[600];
        if (a->rt && a->rt->ok)
            snprintf(h, sizeof h, _("<b>%s</b> · focal %.0f mm · f/%.2f · Strehl %.3f policromático"), st->sys.name,
                     a->rt->sum.par.efl, a->rt->sum.par.f_number, a->rt->sum.strehl_poly);
        else snprintf(h, sizeof h, "%s", _("Sistema óptico"));
        gtk_label_set_markup(GTK_LABEL(a->info_label), h);
        return;
    }
    if (st && st->kind == TS_STUDY_SEEING) {
        char h[600];
        if (st->see.done) see_headline(st, h, sizeof h);
        else snprintf(h, sizeof h, "%s", _("Medición de seeing sin analizar"));
        gtk_label_set_markup(GTK_LABEL(a->info_label), h);
        return;
    }
    if (st && st->kind == TS_STUDY_STARTEST) {
        char h[600];
        if (st->st.done) st_headline(st, h, sizeof h);
        else snprintf(h, sizeof h, "%s", _("Star test sin analizar"));
        gtk_label_set_markup(GTK_LABEL(a->info_label), h);
        return;
    }
    if (!s->ok) { gtk_label_set_text(GTK_LABEL(a->info_label), ""); return; }
    char buf[1024], cam[300] = "";
    const TsScope *sc = &s->scope;
    if (sc->pixel_um > 0) {
        double ps = ts_plate_scale(sc->pixel_um, sc->focal);
        snprintf(cam, sizeof cam, _("   ·   %s %.2f µm: %.3f″/px, %.2f px por λ/D (Nyquist a f/%.1f)"),
                 sc->camera[0] ? sc->camera : _("cámara"), sc->pixel_um, ps, ps > 0 ? sim_lambda_d(s) / ps : 0,
                 ts_nyquist_fratio(sc->pixel_um, s->lambda_nm));
    }
    char pv[32] = "0", rms[32] = "0";
    if (s->pup.pv > 1e-6) snprintf(pv, sizeof pv, "λ/%.1f", 1 / s->pup.pv);
    if (s->pup.rms > 1e-6) snprintf(rms, sizeof rms, "λ/%.0f", 1 / s->pup.rms);
    if (sim_poly(s) || s->cond.design || s->r0_mm > 0)
        snprintf(buf, sizeof buf, _("<b>Strehl %.3f</b> con la luz, el objetivo y la atmósfera (Maréchal de las aberraciones "
                                    "%.3f)   ·   P-V %s   ·   RMS %s   ·   λ/D %.3f″%s"),
                 s->strehl, s->marechal, pv, rms, sim_lambda_d(s), cam);
    else
        snprintf(buf, sizeof buf, _("<b>Strehl %.3f</b> (Maréchal %.3f)   ·   P-V %s   ·   RMS %s   ·   λ/D %.3f″   ·   "
                                    "star test ±%.1f λ = ±%.2f mm%s"),
                 s->strehl, s->marechal, pv, rms, sim_lambda_d(s), s->defocus, sim_focus_shift(s), cam);
    gtk_label_set_markup(GTK_LABEL(a->info_label), buf);
}

static gboolean run_sim(gpointer d)
{
    App *a = d;
    a->pending = 0;
    GdkWindow *w = a->win ? gtk_widget_get_window(a->win) : NULL;
    GdkCursor *cur = w ? gdk_cursor_new(GDK_WATCH) : NULL;
    if (w) { gdk_window_set_cursor(w, cur); gdk_flush(); }
    const TsStudy *st = app_study(a);
    if (st && st->kind == TS_STUDY_STARTEST) {
        /* el telescopio con las aberraciones del ajuste, y el desenfoque de las imágenes */
        a->sim.scope = st->scope;
        a->sim.lambda_nm = st->lambda_nm;
        if (st->st.done) ts_startest_to_aberr(&st->st.res, 0, &a->sim.ab);   /* sin la coma, como las cifras */
        else ts_aberr_zero(&a->sim.ab);
        ts_cond_default(&a->sim.cond);
        double w = st->st.done ? (st->st.res.p[0] + st->st.res.p[1]) / 2 : 5;
        a->sim.defocus = w < 0.5 ? 0.5 : w > SIM_DEFOCUS_MAX ? SIM_DEFOCUS_MAX : round(w * 2) / 2;
    } else {
        a->sim.lambda_nm = a->st.lambda_nm;
        a->sim.defocus = a->st.defocus;
        a->sim.ab = a->st.ab;
        a->sim.cond = a->st.cond;
    }
    if (sim_run(&a->sim)) app_status(a, _("No hay memoria para la simulación."));
    simextra_after_sim(a);
    if (w) { gdk_window_set_cursor(w, NULL); gdk_cursor_unref(cur); }
    update_info(a);
    redraw(a);
    studies_after_sim(a);
    return FALSE;
}

void app_sim_now(App *a)
{
    if (a->pending) { g_source_remove(a->pending); run_sim(a); }
}

static void schedule(App *a)
{
    if (a->filling) return;
    if (a->pending) g_source_remove(a->pending);
    a->pending = g_timeout_add(90, run_sim, a);
}

void app_schedule_sim(App *a) { schedule(a); }

/* ---------- los controles de las aberraciones ---------- */

static double pv_factor(App *a, int k) { return ts_term_pv(k, a->st.ab.tde_start); }

static void pv_labels(App *a)
{
    char s[64];
    for (int k = 0; k < TS_AB_N; k++) {
        double rms = a->st.ab.c[k];
        if (a->st.units_pv) snprintf(s, sizeof s, _("%.3f RMS"), rms);
        else snprintf(s, sizeof s, _("%.3f P-V"), rms * pv_factor(a, k));
        gtk_label_set_text(GTK_LABEL(a->ab_pv_label[k]), rms != 0 ? s : "");
    }
}

static void ab_to_ui(App *a)
{
    a->filling++;
    for (int k = 0; k < TS_AB_N; k++) {
        spin_set(a->ab_spin[k], a->st.ab.c[k] * (a->st.units_pv ? pv_factor(a, k) : 1));
        if (a->ab_angle[k]) spin_set(a->ab_angle[k], a->st.ab.angle[k]);
    }
    spin_set(a->tde_start, a->st.ab.tde_start);
    a->filling--;
    pv_labels(a);
    simextra_to_ui(a);
}

static void on_ab(GtkWidget *w, App *a)
{
    (void)w;
    if (a->filling) return;
    a->st.ab.tde_start = spin_get(a->tde_start);
    for (int k = 0; k < TS_AB_N; k++) {
        double v = spin_get(a->ab_spin[k]);
        a->st.ab.c[k] = a->st.units_pv ? v / pv_factor(a, k) : v;
        if (a->ab_angle[k]) a->st.ab.angle[k] = spin_get(a->ab_angle[k]);
    }
    pv_labels(a);
    schedule(a);
}

static void on_units(GtkComboBox *c, App *a)
{
    if (a->filling) return;
    a->st.units_pv = gtk_combo_box_get_active(c) == 1;
    ab_to_ui(a);
}

static void perfect(App *a)
{
    double start = a->st.ab.tde_start;
    ts_aberr_zero(&a->st.ab);
    a->st.ab.tde_start = start;
    ab_to_ui(a);
    schedule(a);
    app_status(a, _("Sin aberraciones: el telescopio perfecto, con su obstrucción y su araña."));
}

static void on_perfect(GtkWidget *w, App *a) { (void)w; perfect(a); }

/* ---------- los demás controles ---------- */

static void defocus_label(App *a)
{
    char s[96];
    snprintf(s, sizeof s, _("= ±%.2f mm en el enfocador a f/%.1f"),
             ts_focus_shift_mm(a->st.defocus, fratio(&a->sim.scope), a->st.lambda_nm), fratio(&a->sim.scope));
    gtk_label_set_text(GTK_LABEL(a->defocus_mm), s);
}

static void on_sim_param(GtkWidget *w, App *a)
{
    (void)w;
    if (a->filling) return;
    a->st.defocus = spin_get(a->defocus_spin);
    a->st.lambda_nm = spin_get(a->lambda_spin);
    defocus_label(a);
    schedule(a);
}

static void on_draw_param(GtkWidget *w, App *a)
{
    (void)w;
    if (a->filling) return;
    DrawOpts *o = &a->st.draw;
    o->stretch = gtk_combo_box_get_active(GTK_COMBO_BOX(a->stretch_combo));
    o->gamma = spin_get(a->gamma_spin);
    o->zoom = spin_get(a->zoom_spin);
    o->interferogram = toggle_get(a->interf_check);
    o->fringes = spin_get(a->fringes_spin);
    o->show_xy = toggle_get(a->xy_check);
    gtk_widget_set_sensitive(a->gamma_spin, o->stretch == ST_GAMMA);
    redraw(a);
}

static void draw_to_ui(App *a)
{
    a->filling++;
    const DrawOpts *o = &a->st.draw;
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->stretch_combo), o->stretch);
    spin_set(a->gamma_spin, o->gamma);
    spin_set(a->zoom_spin, o->zoom);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(a->interf_check), o->interferogram);
    spin_set(a->fringes_spin, o->fringes);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(a->xy_check), o->show_xy);
    gtk_widget_set_sensitive(a->gamma_spin, o->stretch == ST_GAMMA);
    spin_set(a->defocus_spin, a->st.defocus);
    spin_set(a->lambda_spin, a->st.lambda_nm);
    a->filling--;
    defocus_label(a);
}

/* ---------- los instrumentos ---------- */

void app_fill_scopes(App *a)
{
    a->filling++;
    gtk_list_store_clear(a->scope_store);
    GtkTreeIter sel;
    int have = 0;
    for (int i = 0; i < a->scopes.n; i++) {
        if (a->scopes.hidden[i]) continue;
        const TsScope *s = &a->scopes.s[i];
        GdkPixbuf *pb = pupil_thumb(s, a->st.draw.night, 40);
        char *name = g_markup_escape_text(s->name, -1);
        char extra[160] = "";
        if (s->obstruction > 0) snprintf(extra, sizeof extra, _(" · obstr. %.0f %%"), 100 * s->obstruction);
        char *t = g_strdup_printf("<b>%s</b>\n<small>%s\n%.0f mm f/%.1f%s%s</small>", name, _(TS_TYPE_NAMES[s->type]),
                                  s->aperture, fratio(s), extra, s->id[0] ? "" : _(" · ejemplo"));
        GtkTreeIter it;
        gtk_list_store_append(a->scope_store, &it);
        gtk_list_store_set(a->scope_store, &it, SC_PIX, pb, SC_TEXT, t, SC_INDEX, i, -1);
        if (i == a->cur) { sel = it; have = 1; }
        g_object_unref(pb);
        g_free(name);
        g_free(t);
    }
    if (have) gtk_tree_selection_select_iter(gtk_tree_view_get_selection(GTK_TREE_VIEW(a->scope_view)), &sel);
    a->filling--;
}

void app_title(App *a)
{
    const TsStudy *st = app_study(a);
    char t[300];
    char dn[200];
    if (st) study_name(st, dn, sizeof dn);
    snprintf(t, sizeof t, "Sculptor Telescopium — %s", st ? dn : a->sim.scope.name);
    gtk_window_set_title(GTK_WINDOW(a->win), t);
}

void app_select_scope(App *a, int i)
{
    if (i < 0 || i >= a->scopes.n) return;
    a->cur = i;
    a->sim.scope = a->scopes.s[i];
    snprintf(a->st.instrument, sizeof a->st.instrument, "%s", a->sim.scope.id[0] ? a->sim.scope.id : a->sim.scope.name);
    studies_scope_changed(a);
    defocus_label(a);
    schedule(a);
}

/* Lo que tiene el estudio abierto (ya copiado en a->st y a->sim.scope) pasa a los controles; se recalcula. */
void app_sim_to_ui(App *a)
{
    draw_to_ui(a);
    ab_to_ui(a);
    a->cur = -1;   /* el instrumento de la lista que coincide con el del estudio, si está */
    for (int i = 0; i < a->scopes.n && a->cur < 0; i++)
        if (!a->scopes.hidden[i] && ((a->sim.scope.id[0] && !strcmp(a->scopes.s[i].id, a->sim.scope.id)) ||
                                     (!a->sim.scope.id[0] && !strcmp(a->scopes.s[i].name, a->sim.scope.name))))
            a->cur = i;
    app_fill_scopes(a);
    if (a->cur < 0) gtk_tree_selection_unselect_all(gtk_tree_view_get_selection(GTK_TREE_VIEW(a->scope_view)));
    defocus_label(a);
    schedule(a);
}

static void on_scope_pick(GtkTreeSelection *sel, App *a)
{
    if (a->filling) return;
    GtkTreeModel *m;
    GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(sel, &m, &it)) return;
    int i;
    gtk_tree_model_get(m, &it, SC_INDEX, &i, -1);
    app_select_scope(a, i);
}

static void store_scope(App *a, TsScope *s)
{
    int k = ts_scopes_store(&a->scopes, s);
    if (k < 0) { app_status(a, _("No se pudo guardar %s."), ts_scopes_path()); return; }
    app_fill_scopes(a);
    app_select_scope(a, k);
    app_fill_scopes(a);
    app_status(a, _("Guardado «%s» (en el perfil compartido y en %s)."), s->name, ts_scopes_path());
}

static void scope_new(App *a)
{
    TsScope s = a->sim.scope;
    s.id[0] = 0;
    snprintf(s.name, sizeof s.name, "%s", _("Telescopio nuevo"));
    if (ts_scope_dialog(a, &s, _("Instrumento nuevo"))) store_scope(a, &s);
}

static void scope_edit(App *a)
{
    if (a->cur < 0 || a->cur >= a->scopes.n) return;
    TsScope s = a->scopes.s[a->cur];
    if (ts_scope_dialog(a, &s, _("Instrumento"))) store_scope(a, &s);
}

static void scope_delete(App *a)
{
    if (a->cur < 0 || a->cur >= a->scopes.n) return;
    const TsScope *s = &a->scopes.s[a->cur];
    GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(a->win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
                                          _("¿Sacar «%s» de la lista de Telescopium?"), s->name);
    if (s->id[0])
        gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d), _("Sigue en el perfil compartido, para las "
                                                 "otras apps de Sculptor Astro Soft."));
    gtk_dialog_add_buttons(GTK_DIALOG(d), GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_REMOVE, GTK_RESPONSE_OK, NULL);
    int r = gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    if (r != GTK_RESPONSE_OK) return;
    ts_scopes_hide(&a->scopes, a->cur);
    if (!ts_scopes_visible(&a->scopes)) ts_scopes_examples(&a->scopes);
    a->cur = -1;
    for (int i = 0; i < a->scopes.n && a->cur < 0; i++) if (!a->scopes.hidden[i]) a->cur = i;
    app_fill_scopes(a);
    app_select_scope(a, a->cur);
}

static void on_scope_activate(GtkTreeView *tv, GtkTreePath *p, GtkTreeViewColumn *c, App *a)
{
    (void)tv; (void)p; (void)c;
    scope_edit(a);
}

static void on_scope_new(GtkWidget *w, App *a) { (void)w; scope_new(a); }
static void on_scope_edit(GtkWidget *w, App *a) { (void)w; scope_edit(a); }
static void on_scope_delete(GtkWidget *w, App *a) { (void)w; scope_delete(a); }

static void scope_sheet(App *a)
{
    if (a->cur < 0 || a->cur >= a->scopes.n) return;
    ts_sheet_dialog(a, &a->scopes.s[a->cur]);
}
static void on_scope_sheet(GtkWidget *w, App *a) { (void)w; scope_sheet(a); }

/* ---------- la vista ---------- */

/* Lo que se ve en el centro: la vista de la óptica, el ajuste del star test o el tablero del seeing. */
static void draw_current(App *a, cairo_t *cr, double W, double H)
{
    const TsStudy *st = app_study(a);
    if (st && st->kind == TS_STUDY_SYSTEM) {
        draw_rt(cr, W, H, a->rt, st->sys_view, &a->st.draw);
        return;
    }
    if (st && st->kind == TS_STUDY_SEEING) {
        char h[600] = "";
        if (st->see.done) see_headline(st, h, sizeof h);
        draw_seeing(cr, W, H, st->see.done ? &st->see.res : NULL, &a->see_plot, h, &a->st.draw, SP_DASH);
    } else if (st && st->kind == TS_STUDY_STARTEST && (a->st.draw.view == V_FIT || !st->st.done)) {
        char h[600];
        if (st->st.done) st_headline(st, h, sizeof h);
        draw_fit(cr, W, H, st->st.done ? &a->fit : NULL, h, &a->st.draw);
    } else if (a->st.draw.view == V_FIT) {
        draw_message(cr, W, H, _("La comparación con las imágenes es de los star tests."), &a->st.draw);
    } else {
        draw_view(cr, W, H, &a->sim, &a->st.draw);
    }
}

static gboolean on_expose(GtkWidget *w, GdkEventExpose *e, App *a)
{
    (void)e;
    GtkAllocation al;
    gtk_widget_get_allocation(w, &al);
    cairo_t *cr = gdk_cairo_create(gtk_widget_get_window(w));
    draw_current(a, cr, al.width, al.height);
    cairo_destroy(cr);
    return TRUE;
}

static gboolean on_scroll(GtkWidget *w, GdkEventScroll *e, App *a)
{
    (void)w;
    if (a->st.draw.view != V_FOCUS && a->st.draw.view != V_STARTEST) return FALSE;
    double z = spin_get(a->zoom_spin);
    spin_set(a->zoom_spin, e->direction == GDK_SCROLL_UP ? z / 1.25 : z * 1.25);
    return TRUE;
}

static gboolean on_press(GtkWidget *w, GdkEventButton *e, App *a)
{
    (void)e; (void)a;
    gtk_widget_grab_focus(w);
    return FALSE;
}

static void set_view(App *a, int v)
{
    if (v < 0 || v >= V_N) return;
    static const char *ACT[V_N] = { "ViewFocus", "ViewStarTest", "ViewWave", "ViewMtf", "ViewEe", "ViewFit", "ViewRonchi" };
    GtkAction *ac = gtk_action_group_get_action(a->actions, ACT[v]);
    gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(ac), TRUE);
}

void app_study_kind_changed(App *a)
{
    const TsStudy *st = app_study(a);
    int kind = st ? st->kind : TS_STUDY_SIM;
    static int last = -1;
    gtk_action_set_sensitive(gtk_action_group_get_action(a->actions, "ViewFit"), kind == TS_STUDY_STARTEST);
    gtk_action_set_sensitive(gtk_action_group_get_action(a->actions, "Perfect"), kind == TS_STUDY_SIM);
    gtk_action_set_sensitive(gtk_action_group_get_action(a->actions, "FitSim"), kind == TS_STUDY_STARTEST);
    /* el seeing tiene su propio tablero: las vistas de la óptica no se aplican */
    static const char *VIEWS[] = { "ViewFocus", "ViewStarTest", "ViewWave", "ViewMtf", "ViewEe", "ViewRonchi" };
    for (size_t k = 0; k < G_N_ELEMENTS(VIEWS); k++)
        gtk_action_set_sensitive(gtk_action_group_get_action(a->actions, VIEWS[k]), kind != TS_STUDY_SEEING && kind != TS_STUDY_SYSTEM);
    if (kind != last) {
        /* al pasar a un star test se ve el ajuste; al volver a una simulación, el star test simulado */
        if (kind == TS_STUDY_STARTEST) set_view(a, V_FIT);
        else if (a->st.draw.view == V_FIT) set_view(a, V_STARTEST);
        last = kind;
    }
    update_info(a);
}

/* ---------- acciones ---------- */

static void act_view(GtkRadioAction *x, GtkRadioAction *cur, App *a)
{
    (void)x;
    a->st.draw.view = gtk_radio_action_get_current_value(cur);
    redraw(a);
}

static void act_night(GtkToggleAction *t, App *a)
{
    if (a->filling) return;
    a->st.draw.night = gtk_toggle_action_get_active(t);
    settings_save(&a->st);
    app_apply_theme(a);
}

static void set_full(App *a, int on)
{
    a->full = on;
    if (on) {
        gtk_widget_hide(a->left_nb);
        gtk_widget_hide(a->right_nb);
        gtk_window_fullscreen(GTK_WINDOW(a->win));
    } else {
        gtk_widget_show(a->left_nb);
        gtk_widget_show(a->right_nb);
        gtk_window_unfullscreen(GTK_WINDOW(a->win));
    }
}

static void export_png(App *a)
{
    GtkWidget *d = gtk_file_chooser_dialog_new(_("Guardar la vista en PNG"), GTK_WINDOW(a->win), GTK_FILE_CHOOSER_ACTION_SAVE,
                                               GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_SAVE, GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(d), TRUE);
    char name[160];
    const TsStudy *cs = app_study(a);
    snprintf(name, sizeof name, "telescopium-%s.png", cs && cs->kind == TS_STUDY_SEEING ? "seeing" : V_KEYS[a->st.draw.view]);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(d), name);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
        GtkAllocation al;
        gtk_widget_get_allocation(a->area, &al);
        int W = al.width > 400 ? al.width : 1000, H = al.height > 300 ? al.height : 640;
        cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H);
        cairo_t *cr = cairo_create(sf);
        draw_current(a, cr, W, H);
        cairo_destroy(cr);
        if (cairo_surface_write_to_png(sf, f) == CAIRO_STATUS_SUCCESS) app_status(a, _("Guardado %s"), f);
        else app_status(a, _("No se pudo guardar %s"), f);
        cairo_surface_destroy(sf);
        g_free(f);
    }
    gtk_widget_destroy(d);
}

static void act_export(GtkAction *x, App *a) { (void)x; export_png(a); }
static void act_pdf(GtkAction *x, App *a) { (void)x; studies_export_pdf(a); }
static void act_new_sim(GtkAction *x, App *a) { (void)x; studies_new(a, TS_STUDY_SIM); }
static void act_new_startest(GtkAction *x, App *a) { (void)x; studies_new(a, TS_STUDY_STARTEST); }
static void act_new_seeing(GtkAction *x, App *a) { (void)x; studies_new(a, TS_STUDY_SEEING); }
static void act_new_system(GtkAction *x, App *a) { (void)x; studies_new(a, TS_STUDY_SYSTEM); }
static void act_glasses(GtkAction *x, App *a) { (void)x; system_glass_catalog(a); }
static void act_fit_sim(GtkAction *x, App *a) { (void)x; startest_new_sim(a); }
static void act_rename(GtkAction *x, App *a) { (void)x; studies_rename(a); }
static void act_duplicate(GtkAction *x, App *a) { (void)x; studies_duplicate(a); }
static void act_study_delete(GtkAction *x, App *a) { (void)x; studies_delete(a); }
static void act_new(GtkAction *x, App *a) { (void)x; scope_new(a); }
static void act_edit(GtkAction *x, App *a) { (void)x; scope_edit(a); }
static void act_sheet(GtkAction *x, App *a) { (void)x; scope_sheet(a); }
static void act_delete(GtkAction *x, App *a) { (void)x; scope_delete(a); }
static void act_perfect(GtkAction *x, App *a) { (void)x; perfect(a); }
static void act_full(GtkAction *x, App *a) { (void)x; set_full(a, !a->full); }
static void act_quit(GtkAction *x, App *a) { (void)x; (void)a; gtk_main_quit(); }
static void act_prefs(GtkAction *x, App *a) { (void)x; ts_prefs_dialog(a); }
static void act_keys(GtkAction *x, App *a) { (void)x; ts_keys_dialog(a); }
static void act_guide(GtkAction *x, App *a) { (void)x; ts_help_dialog(a); }
static void act_about(GtkAction *x, App *a) { (void)x; ts_about_dialog(a); }

static const GtkActionEntry ACTIONS[] = {
    { "FileMenu", NULL, N_("_Archivo"), NULL, NULL, NULL },
    { "NewMenu", GTK_STOCK_NEW, N_("_Nuevo"), NULL, NULL, NULL },
    { "StudyMenu", NULL, N_("_Estudio"), NULL, NULL, NULL },
    { "ScopeMenu", NULL, N_("_Instrumento"), NULL, NULL, NULL },
    { "SimMenu", NULL, N_("_Simulación"), NULL, NULL, NULL },
    { "ViewMenu", NULL, N_("_Ver"), NULL, NULL, NULL },
    { "EditMenu", NULL, N_("P_referencias"), NULL, NULL, NULL },
    { "HelpMenu", NULL, N_("Ay_uda"), NULL, NULL, NULL },
    { "NewSim", GTK_STOCK_NEW, N_("_Simulación de difracción"), "<control>n", N_("Una simulación nueva con el instrumento elegido (Ctrl+N)"), G_CALLBACK(act_new_sim) },
    { "NewStarTest", NULL, N_("_Prueba de star test…"), NULL, N_("Ajustar las aberraciones a imágenes intra y extrafocales reales"), G_CALLBACK(act_new_startest) },
    { "NewSeeing", NULL, N_("_Medición de seeing…"), NULL, N_("r0, seeing y τ0 con un video corto de una estrella"), G_CALLBACK(act_new_seeing) },
    { "NewSystem", NULL, N_("Sistema ó_ptico…"), NULL, N_("Un sistema óptico con trazado de rayos: diagramas de puntos, aberraciones, color"), G_CALLBACK(act_new_system) },
    { "Glasses", NULL, N_("Catálogo de _vidrios…"), NULL, N_("Schott, Ohara, clásicos y los propios"), G_CALLBACK(act_glasses) },
    { "Pdf", "tp-pdf", N_("_Exportar el informe en PDF…"), "<control>p", N_("El informe del estudio, para imprimir o mandar (Ctrl+P)"), G_CALLBACK(act_pdf) },
    { "Export", GTK_STOCK_SAVE_AS, N_("_Guardar la vista en PNG…"), "<control>s", N_("La vista tal como se ve (Ctrl+S)"), G_CALLBACK(act_export) },
    { "Quit", NULL, N_("_Salir"), "<control>q", NULL, G_CALLBACK(act_quit) },
    { "Rename", NULL, N_("_Nombre y notas…"), "F2", NULL, G_CALLBACK(act_rename) },
    { "FitSim", NULL, N_("_Simular con las aberraciones medidas"), NULL, N_("Una simulación nueva con el resultado del star test"), G_CALLBACK(act_fit_sim) },
    { "Duplicate", NULL, N_("_Duplicar"), NULL, N_("Una copia del estudio, para probar cambios sin perder el original"), G_CALLBACK(act_duplicate) },
    { "StudyDelete", NULL, N_("_Borrar…"), NULL, NULL, G_CALLBACK(act_study_delete) },
    { "New", "tp-scope", N_("Instrumento _nuevo…"), NULL, N_("Agregar un telescopio, también al perfil compartido (N)"), G_CALLBACK(act_new) },
    { "Edit", NULL, N_("_Editar el instrumento…"), NULL, N_("Tipo, abertura, focal, obstrucción, araña y cámara (E)"), G_CALLBACK(act_edit) },
    { "Sheet", "tp-scope", N_("_Características…"), NULL, N_("Todo lo que se puede calcular del instrumento, con su ficha en PDF (C)"), G_CALLBACK(act_sheet) },
    { "Delete", NULL, N_("_Sacar de la lista…"), NULL, NULL, G_CALLBACK(act_delete) },
    { "Perfect", "tp-perfect", N_("_Perfecto"), NULL, N_("Todas las aberraciones a cero (Z)"), G_CALLBACK(act_perfect) },
    { "Full", GTK_STOCK_FULLSCREEN, N_("_Pantalla completa"), "F11", N_("P o F11; Esc para salir"), G_CALLBACK(act_full) },
    { "Prefs", NULL, N_("_Preferencias…"), NULL, N_("Presentación, tema, idioma"), G_CALLBACK(act_prefs) },
    { "Guide", GTK_STOCK_HELP, N_("_Guía de uso"), NULL, NULL, G_CALLBACK(act_guide) },
    { "Keys", NULL, N_("_Teclas"), "F1", NULL, G_CALLBACK(act_keys) },
    { "About", NULL, N_("_Acerca de Sculptor Telescopium"), NULL, NULL, G_CALLBACK(act_about) },
};

static const GtkToggleActionEntry TOGGLE_ACTIONS[] = {
    { "Night", "tp-night", N_("Visión _nocturna"), "F12", N_("Rojo sobre negro (V o F12)"), G_CALLBACK(act_night), FALSE },
};

static const GtkRadioActionEntry VIEW_ACTIONS[] = {
    { "ViewFocus", "tp-focus", N_("En _foco"), NULL, N_("La estrella en foco y su perfil (1)"), V_FOCUS },
    { "ViewStarTest", "tp-startest", N_("_Star test"), NULL, N_("Intrafocal, en foco y extrafocal, junto al telescopio perfecto (2)"), V_STARTEST },
    { "ViewWave", "tp-wave", N_("Frente de _onda"), NULL, N_("El error del frente de onda, en colores o como interferograma (3)"), V_WAVE },
    { "ViewMtf", "tp-mtf", N_("_MTF"), NULL, N_("El contraste según el tamaño del detalle (4)"), V_MTF },
    { "ViewEe", "tp-ee", N_("_Energía encerrada"), NULL, N_("Cuánta luz cae dentro de cada radio (5)"), V_EE },
    { "ViewFit", "tp-fit", N_("_Ajuste del star test"), NULL, N_("Las imágenes del star test, el modelo ajustado y la diferencia (6)"), V_FIT },
    { "ViewRonchi", "tp-ronchi", N_("_Ronchi y Foucault"), NULL, N_("La red de Ronchi a los dos lados del foco y la cuchilla de Foucault en el foco (7)"), V_RONCHI },
};

static const char *UI =
    "<ui><menubar name='Menu'>"
    "<menu action='FileMenu'><menu action='NewMenu'><menuitem action='NewSim'/><menuitem action='NewStarTest'/>"
    "<menuitem action='NewSeeing'/><menuitem action='NewSystem'/></menu><separator/><menuitem action='Pdf'/><menuitem action='Export'/><separator/>"
    "<menuitem action='Quit'/></menu>"
    "<menu action='StudyMenu'><menuitem action='Rename'/><menuitem action='Duplicate'/><separator/>"
    "<menuitem action='FitSim'/><separator/>"
    "<menuitem action='StudyDelete'/></menu>"
    "<menu action='ScopeMenu'><menuitem action='New'/><menuitem action='Edit'/><menuitem action='Sheet'/><menuitem action='Glasses'/><separator/><menuitem action='Delete'/></menu>"
    "<menu action='SimMenu'><menuitem action='Perfect'/></menu>"
    "<menu action='ViewMenu'><menuitem action='ViewFocus'/><menuitem action='ViewStarTest'/><menuitem action='ViewWave'/>"
    "<menuitem action='ViewMtf'/><menuitem action='ViewEe'/><menuitem action='ViewRonchi'/><menuitem action='ViewFit'/><separator/><menuitem action='Night'/><menuitem action='Full'/></menu>"
    "<menu action='EditMenu'><menuitem action='Prefs'/></menu>"
    "<menu action='HelpMenu'><menuitem action='Guide'/><menuitem action='Keys'/><menuitem action='About'/></menu>"
    "</menubar>"
    "<toolbar name='Tools'><toolitem action='NewSim'/><toolitem action='Pdf'/><separator/>"
    "<toolitem action='ViewFocus'/><toolitem action='ViewStarTest'/><toolitem action='ViewWave'/><toolitem action='ViewMtf'/>"
    "<toolitem action='ViewEe'/><toolitem action='ViewRonchi'/><toolitem action='ViewFit'/><separator/><toolitem action='Perfect'/><toolitem action='Export'/><separator/>"
    "<toolitem action='Night'/></toolbar></ui>";

/* ---------- teclado ---------- */

static void bump(GtkWidget *spin, double f)
{
    spin_set(spin, spin_get(spin) * f);
}

static gboolean on_key(GtkWidget *w, GdkEventKey *e, App *a)
{
    (void)w;
    GtkWidget *f = gtk_window_get_focus(GTK_WINDOW(a->win));
    if (f && (GTK_IS_ENTRY(f) || GTK_IS_TEXT_VIEW(f))) {   /* los spin buttons también son entradas */
        if (e->keyval == GDK_Escape) { gtk_widget_grab_focus(a->area); return TRUE; }
        return FALSE;
    }
    if (e->state & (GDK_CONTROL_MASK | GDK_MOD1_MASK)) return FALSE;
    switch (e->keyval) {
    case GDK_1: case GDK_2: case GDK_3: case GDK_4: case GDK_5: case GDK_6: case GDK_7: set_view(a, (int)(e->keyval - GDK_1)); return TRUE;
    case GDK_t: case GDK_T:
        if (a->st.cond.seeing > 0 && a->st.cond.exposure == TS_EXP_SHORT) gtk_button_clicked(GTK_BUTTON(a->sx_frame));
        return TRUE;
    case GDK_plus: case GDK_KP_Add: case GDK_equal: bump(a->zoom_spin, 1 / 1.25); return TRUE;
    case GDK_minus: case GDK_KP_Subtract: bump(a->zoom_spin, 1.25); return TRUE;
    case GDK_bracketleft: spin_set(a->defocus_spin, spin_get(a->defocus_spin) - 0.5); return TRUE;
    case GDK_bracketright: spin_set(a->defocus_spin, spin_get(a->defocus_spin) + 0.5); return TRUE;
    case GDK_i: case GDK_I:
        gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(a->interf_check), !toggle_get(a->interf_check));
        set_view(a, V_WAVE);
        return TRUE;
    case GDK_s: case GDK_S:
        gtk_combo_box_set_active(GTK_COMBO_BOX(a->stretch_combo), (a->st.draw.stretch + 1) % ST_N);
        return TRUE;
    case GDK_z: case GDK_Z: perfect(a); return TRUE;
    case GDK_n: case GDK_N: scope_new(a); return TRUE;
    case GDK_Delete:
        if (gtk_window_get_focus(GTK_WINDOW(a->win)) == a->study_view) { studies_delete(a); return TRUE; }
        return FALSE;
    case GDK_e: case GDK_E: scope_edit(a); return TRUE;
    case GDK_c: case GDK_C: scope_sheet(a); return TRUE;
    case GDK_p: case GDK_P: case GDK_F11: set_full(a, !a->full); return TRUE;
    case GDK_v: case GDK_V: {
        GtkAction *ac = gtk_action_group_get_action(a->actions, "Night");
        gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(ac), !gtk_toggle_action_get_active(GTK_TOGGLE_ACTION(ac)));
        return TRUE;
    }
    case GDK_Escape: if (a->full) set_full(a, 0); return TRUE;
    default: break;
    }
    return FALSE;
}

/* ---------- construcción ---------- */

static GtkWidget *frame_box(const char *title, GtkWidget *child)
{
    GtkWidget *f = gtk_frame_new(title);
    gtk_container_set_border_width(GTK_CONTAINER(child), 6);
    gtk_container_add(GTK_CONTAINER(f), child);
    return f;
}

static GtkWidget *spin(double lo, double hi, double step, int digits)
{
    GtkWidget *s = gtk_spin_button_new_with_range(lo, hi, step);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), digits);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(s), TRUE);
    gtk_entry_set_width_chars(GTK_ENTRY(s), 6);
    return s;
}

static GtkWidget *label_left(const char *t)
{
    GtkWidget *l = gtk_label_new(t);
    gtk_misc_set_alignment(GTK_MISC(l), 0, 0.5);
    return l;
}

static GtkWidget *small_note(const char *markup)
{
    GtkWidget *l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), markup);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_widget_set_size_request(l, 250, -1);
    gtk_misc_set_alignment(GTK_MISC(l), 0, 0.5);
    return l;
}

static void build_right(App *a)
{
    GtkWidget *box = gtk_vbox_new(FALSE, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 4);

    /* Aberraciones */
    GtkWidget *t = gtk_table_new(TS_AB_N + 3, 4, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(t), 4);
    gtk_table_set_row_spacings(GTK_TABLE(t), 2);
    a->units_combo = gtk_combo_box_new_text();
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->units_combo), _("ondas RMS"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->units_combo), _("ondas P-V"));
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->units_combo), a->st.units_pv);
    gtk_widget_set_tooltip_text(a->units_combo, _("RMS: el coeficiente de Zernike normalizado. P-V: el pico a valle de "
                                                  "cada término (λ/4 P-V de esférica son 0,075 RMS)."));
    CONNECT(a->units_combo, "changed", on_units);
    gtk_table_attach(GTK_TABLE(t), label_left(_("En:")), 0, 1, 0, 1, GTK_FILL, GTK_FILL, 0, 0);
    gtk_table_attach(GTK_TABLE(t), a->units_combo, 1, 4, 0, 1, GTK_FILL, GTK_FILL, 0, 0);
    static const char *ANGLE_TIP = N_("Orientación, en grados");
    for (int k = 0; k < TS_AB_N; k++) {
        gtk_table_attach(GTK_TABLE(t), label_left(_(TS_AB_NAMES[k])), 0, 1, k + 1, k + 2, GTK_FILL, GTK_FILL, 0, 0);
        a->ab_spin[k] = spin(-5, 5, 0.005, 3);
        CONNECT(a->ab_spin[k], "value-changed", on_ab);
        gtk_table_attach(GTK_TABLE(t), a->ab_spin[k], 1, 2, k + 1, k + 2, GTK_FILL, GTK_FILL, 0, 0);
        if (TS_AB_HAS_ANGLE[k]) {
            a->ab_angle[k] = spin(-180, 180, 5, 0);
            gtk_entry_set_width_chars(GTK_ENTRY(a->ab_angle[k]), 4);
            gtk_widget_set_tooltip_text(a->ab_angle[k], _(ANGLE_TIP));
            CONNECT(a->ab_angle[k], "value-changed", on_ab);
            gtk_table_attach(GTK_TABLE(t), a->ab_angle[k], 2, 3, k + 1, k + 2, GTK_FILL, GTK_FILL, 0, 0);
        }
        a->ab_pv_label[k] = gtk_label_new("");
        gtk_misc_set_alignment(GTK_MISC(a->ab_pv_label[k]), 0, 0.5);
        gtk_widget_set_size_request(a->ab_pv_label[k], 70, -1);
        gtk_table_attach(GTK_TABLE(t), a->ab_pv_label[k], 3, 4, k + 1, k + 2, GTK_FILL, GTK_FILL, 0, 0);
    }
    gtk_table_attach(GTK_TABLE(t), label_left(_("Borde caído desde")), 0, 1, TS_AB_N + 1, TS_AB_N + 2, GTK_FILL, GTK_FILL, 0, 0);
    a->tde_start = spin(0.5, 0.98, 0.01, 2);
    gtk_widget_set_tooltip_text(a->tde_start, _("Dónde empieza a caer el borde, en fracción del radio"));
    CONNECT(a->tde_start, "value-changed", on_ab);
    gtk_table_attach(GTK_TABLE(t), a->tde_start, 1, 2, TS_AB_N + 1, TS_AB_N + 2, GTK_FILL, GTK_FILL, 0, 0);
    gtk_table_attach(GTK_TABLE(t), label_left(_("del radio")), 2, 4, TS_AB_N + 1, TS_AB_N + 2, GTK_FILL, GTK_FILL, 0, 0);
    GtkWidget *pb = gtk_button_new_with_mnemonic(_("_Perfecto (todo a cero)"));
    gtk_widget_set_can_focus(pb, FALSE);
    CONNECT(pb, "clicked", on_perfect);
    gtk_table_attach(GTK_TABLE(t), pb, 0, 4, TS_AB_N + 2, TS_AB_N + 3, GTK_FILL, GTK_FILL, 0, 4);
    gtk_box_pack_start(GTK_BOX(box), frame_box(_("Aberraciones (Zernike)"), t), FALSE, FALSE, 0);

    /* Star test y luz */
    GtkWidget *v = gtk_table_new(4, 2, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(v), 4);
    gtk_table_set_row_spacings(GTK_TABLE(v), 2);
    gtk_table_attach(GTK_TABLE(v), label_left(_("Desenfoque ±")), 0, 1, 0, 1, GTK_FILL, GTK_FILL, 0, 0);
    a->defocus_spin = spin(0.5, SIM_DEFOCUS_MAX, 0.5, 1);
    gtk_widget_set_tooltip_text(a->defocus_spin, _("Ondas P-V de desenfoque de las figuras intra y extrafocal ([ y ])"));
    CONNECT(a->defocus_spin, "value-changed", on_sim_param);
    GtkWidget *hb = gtk_hbox_new(FALSE, 4);
    gtk_box_pack_start(GTK_BOX(hb), a->defocus_spin, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), label_left(_("ondas")), FALSE, FALSE, 0);
    gtk_table_attach(GTK_TABLE(v), hb, 1, 2, 0, 1, GTK_FILL, GTK_FILL, 0, 0);
    a->defocus_mm = label_left("");
    gtk_table_attach(GTK_TABLE(v), a->defocus_mm, 0, 2, 1, 2, GTK_FILL, GTK_FILL, 0, 0);
    gtk_table_attach(GTK_TABLE(v), label_left(_("Longitud de onda")), 0, 1, 2, 3, GTK_FILL, GTK_FILL, 0, 0);
    a->lambda_spin = spin(350, 1100, 10, 0);
    gtk_widget_set_tooltip_text(a->lambda_spin, _("Las aberraciones están en ondas de esta longitud; cambia las escalas "
                                                  "(λ/D, milímetros del enfocador)"));
    CONNECT(a->lambda_spin, "value-changed", on_sim_param);
    hb = gtk_hbox_new(FALSE, 4);
    gtk_box_pack_start(GTK_BOX(hb), a->lambda_spin, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), label_left("nm"), FALSE, FALSE, 0);
    gtk_table_attach(GTK_TABLE(v), hb, 1, 2, 2, 3, GTK_FILL, GTK_FILL, 0, 0);
    gtk_box_pack_start(GTK_BOX(box), frame_box(_("Star test y longitud de onda"), v), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), simextra_frames(a), FALSE, FALSE, 0);

    /* Dibujo */
    GtkWidget *d = gtk_table_new(5, 2, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(d), 4);
    gtk_table_set_row_spacings(GTK_TABLE(d), 2);
    gtk_table_attach(GTK_TABLE(d), label_left(_("Brillo")), 0, 1, 0, 1, GTK_FILL, GTK_FILL, 0, 0);
    a->stretch_combo = gtk_combo_box_new_text();
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->stretch_combo), _("lineal"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->stretch_combo), _("gamma"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->stretch_combo), _("logarítmico"));
    gtk_widget_set_tooltip_text(a->stretch_combo, _("Cómo se pasa la intensidad a brillo en pantalla (S)"));
    CONNECT(a->stretch_combo, "changed", on_draw_param);
    a->gamma_spin = spin(0.1, 1.5, 0.05, 2);
    gtk_entry_set_width_chars(GTK_ENTRY(a->gamma_spin), 4);
    CONNECT(a->gamma_spin, "value-changed", on_draw_param);
    hb = gtk_hbox_new(FALSE, 4);
    gtk_box_pack_start(GTK_BOX(hb), a->stretch_combo, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), a->gamma_spin, FALSE, FALSE, 0);
    gtk_table_attach(GTK_TABLE(d), hb, 1, 2, 0, 1, GTK_FILL, GTK_FILL, 0, 0);
    gtk_table_attach(GTK_TABLE(d), label_left(_("En foco, ±")), 0, 1, 1, 2, GTK_FILL, GTK_FILL, 0, 0);
    a->zoom_spin = spin(1, 40, 0.5, 1);
    gtk_widget_set_tooltip_text(a->zoom_spin, _("Medio campo de la imagen en foco (+ y −, o la rueda del ratón)"));
    CONNECT(a->zoom_spin, "value-changed", on_draw_param);
    hb = gtk_hbox_new(FALSE, 4);
    gtk_box_pack_start(GTK_BOX(hb), a->zoom_spin, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), label_left("λ/D"), FALSE, FALSE, 0);
    gtk_table_attach(GTK_TABLE(d), hb, 1, 2, 1, 2, GTK_FILL, GTK_FILL, 0, 0);
    a->interf_check = gtk_check_button_new_with_mnemonic(_("_Interferograma, con"));
    gtk_widget_set_tooltip_text(a->interf_check, _("El frente de onda como franjas (I)"));
    CONNECT(a->interf_check, "toggled", on_draw_param);
    a->fringes_spin = spin(0, 30, 1, 0);
    gtk_entry_set_width_chars(GTK_ENTRY(a->fringes_spin), 3);
    CONNECT(a->fringes_spin, "value-changed", on_draw_param);
    hb = gtk_hbox_new(FALSE, 4);
    gtk_box_pack_start(GTK_BOX(hb), a->interf_check, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), a->fringes_spin, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), label_left(_("franjas")), FALSE, FALSE, 0);
    gtk_table_attach(GTK_TABLE(d), hb, 0, 2, 2, 3, GTK_FILL, GTK_FILL, 0, 0);
    a->xy_check = gtk_check_button_new_with_mnemonic(_("MTF también en _x y en y"));
    CONNECT(a->xy_check, "toggled", on_draw_param);
    gtk_table_attach(GTK_TABLE(d), a->xy_check, 0, 2, 3, 4, GTK_FILL, GTK_FILL, 0, 0);
    gtk_table_attach(GTK_TABLE(d), simextra_ronchi_row(a), 0, 2, 4, 5, GTK_FILL, GTK_FILL, 0, 0);
    gtk_box_pack_start(GTK_BOX(box), frame_box(_("Dibujo"), d), FALSE, FALSE, 0);

    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_add_with_viewport(GTK_SCROLLED_WINDOW(sc), box);
    gtk_viewport_set_shadow_type(GTK_VIEWPORT(gtk_bin_get_child(GTK_BIN(sc))), GTK_SHADOW_NONE);
    a->right_box = sc;
}

static void build(App *a)
{
    a->win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(a->win), "Sculptor Telescopium");
    gtk_window_set_default_size(GTK_WINDOW(a->win), 1360, 860);
    g_signal_connect(a->win, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    g_signal_connect(a->win, "key-press-event", G_CALLBACK(on_key), a);

    tp_icons_init();
    a->actions = gtk_action_group_new("main");
    gtk_action_group_set_translation_domain(a->actions, GETTEXT_PACKAGE);
    gtk_action_group_add_actions(a->actions, ACTIONS, G_N_ELEMENTS(ACTIONS), a);
    gtk_action_group_add_toggle_actions(a->actions, TOGGLE_ACTIONS, G_N_ELEMENTS(TOGGLE_ACTIONS), a);
    gtk_action_group_add_radio_actions(a->actions, VIEW_ACTIONS, G_N_ELEMENTS(VIEW_ACTIONS), a->st.draw.view,
                                       G_CALLBACK(act_view), a);
    a->ui = gtk_ui_manager_new();
    gtk_ui_manager_insert_action_group(a->ui, a->actions, 0);
    gtk_ui_manager_add_ui_from_string(a->ui, UI, -1, NULL);
    gtk_window_add_accel_group(GTK_WINDOW(a->win), gtk_ui_manager_get_accel_group(a->ui));
    static const char *SHORT[][2] = { { "NewSim", N_("Nueva") }, { "Pdf", N_("PDF") }, { "ViewFocus", N_("Foco") }, { "ViewStarTest", N_("Star test") },
                                      { "ViewWave", N_("Onda") }, { "ViewMtf", N_("MTF") }, { "ViewEe", N_("Energía") }, { "ViewFit", N_("Ajuste") }, { "ViewRonchi", N_("Ronchi") },
                                      { "Perfect", N_("Perfecto") }, { "Export", N_("PNG") }, { "Night", N_("Noche") } };
    for (size_t i = 0; i < G_N_ELEMENTS(SHORT); i++)
        gtk_action_set_short_label(gtk_action_group_get_action(a->actions, SHORT[i][0]), _(SHORT[i][1]));

    GtkWidget *vbox = gtk_vbox_new(FALSE, 0);
    gtk_container_add(GTK_CONTAINER(a->win), vbox);
    a->menubar = gtk_ui_manager_get_widget(a->ui, "/Menu");
    a->toolbar = gtk_ui_manager_get_widget(a->ui, "/Tools");
    sculptor_toolbar_apply(a->toolbar, a->st.draw.night);   /* 20 px, solo íconos: criterio de la familia */
    gtk_box_pack_start(GTK_BOX(vbox), a->menubar, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(vbox), a->toolbar, FALSE, FALSE, 0);

    GtkWidget *pl = gtk_hpaned_new(), *pr = gtk_hpaned_new();
    gtk_box_pack_start(GTK_BOX(vbox), pl, TRUE, TRUE, 0);

    /* Izquierda: los estudios y los instrumentos. */
    a->left_nb = gtk_notebook_new();
    gtk_widget_set_size_request(a->left_nb, 270, -1);
    gtk_notebook_append_page(GTK_NOTEBOOK(a->left_nb), studies_panel_new(a), gtk_label_new(_("Estudios")));
    GtkWidget *lb = gtk_vbox_new(FALSE, 2);
    a->scope_store = gtk_list_store_new(SC_N, GDK_TYPE_PIXBUF, G_TYPE_STRING, G_TYPE_INT);
    a->scope_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(a->scope_store));
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(a->scope_view), FALSE);
    GtkTreeViewColumn *col = gtk_tree_view_column_new();
    GtkCellRenderer *rp = gtk_cell_renderer_pixbuf_new(), *rt = gtk_cell_renderer_text_new();
    g_object_set(rp, "xpad", 3, "ypad", 3, NULL);
    g_object_set(rt, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
    gtk_tree_view_column_pack_start(col, rp, FALSE);
    gtk_tree_view_column_pack_start(col, rt, TRUE);
    gtk_tree_view_column_add_attribute(col, rp, "pixbuf", SC_PIX);
    gtk_tree_view_column_add_attribute(col, rt, "markup", SC_TEXT);
    gtk_tree_view_append_column(GTK_TREE_VIEW(a->scope_view), col);
    CONNECT(gtk_tree_view_get_selection(GTK_TREE_VIEW(a->scope_view)), "changed", on_scope_pick);
    CONNECT(a->scope_view, "row-activated", on_scope_activate);
    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(sc), a->scope_view);
    gtk_box_pack_start(GTK_BOX(lb), sc, TRUE, TRUE, 0);
    GtkWidget *bb = gtk_hbox_new(TRUE, 2);
    struct { const char *label; void (*cb)(GtkWidget *, App *); } B[] = {
        { N_("_Nuevo…"), on_scope_new }, { N_("_Editar…"), on_scope_edit }, { N_("_Sacar…"), on_scope_delete } };
    for (int i = 0; i < 3; i++) {
        GtkWidget *b = gtk_button_new_with_mnemonic(_(B[i].label));
        gtk_widget_set_can_focus(b, FALSE);
        g_signal_connect(b, "clicked", G_CALLBACK(B[i].cb), a);
        gtk_box_pack_start(GTK_BOX(bb), b, TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(lb), bb, FALSE, FALSE, 2);
    GtkWidget *cb = gtk_button_new_with_mnemonic(_("_Características…"));
    gtk_widget_set_can_focus(cb, FALSE);
    gtk_widget_set_tooltip_text(cb, _("Resolución, luz, magnitudes límite, aumentos, detalle en la Luna y los planetas, "
                                      "difracción y MTF ideales (C)"));
    g_signal_connect(cb, "clicked", G_CALLBACK(on_scope_sheet), a);
    gtk_box_pack_start(GTK_BOX(lb), cb, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(lb), small_note(_("<small>Los telescopios salen del perfil compartido de Sculptor Astro "
                                                 "Soft; lo que se agrega acá también va al perfil.</small>")),
                       FALSE, FALSE, 2);
    gtk_notebook_append_page(GTK_NOTEBOOK(a->left_nb), lb, gtk_label_new(_("Instrumentos")));
    gtk_paned_pack1(GTK_PANED(pl), a->left_nb, FALSE, FALSE);
    gtk_paned_pack2(GTK_PANED(pl), pr, TRUE, FALSE);

    /* Centro: la vista. */
    a->area = gtk_drawing_area_new();
    gtk_widget_set_can_focus(a->area, TRUE);
    gtk_widget_add_events(a->area, GDK_BUTTON_PRESS_MASK | GDK_SCROLL_MASK | GDK_KEY_PRESS_MASK);
    CONNECT(a->area, "expose-event", on_expose);
    CONNECT(a->area, "scroll-event", on_scroll);
    CONNECT(a->area, "button-press-event", on_press);
    gtk_paned_pack1(GTK_PANED(pr), a->area, TRUE, FALSE);

    /* Derecha: los controles. */
    build_right(a);
    a->right_nb = gtk_notebook_new();
    gtk_notebook_set_show_tabs(GTK_NOTEBOOK(a->right_nb), FALSE);
    gtk_notebook_set_show_border(GTK_NOTEBOOK(a->right_nb), FALSE);
    gtk_notebook_append_page(GTK_NOTEBOOK(a->right_nb), a->right_box, NULL);
    gtk_notebook_append_page(GTK_NOTEBOOK(a->right_nb), startest_panel_new(a), NULL);
    gtk_notebook_append_page(GTK_NOTEBOOK(a->right_nb), seeing_panel_new(a), NULL);
    gtk_notebook_append_page(GTK_NOTEBOOK(a->right_nb), system_panel_new(a), NULL);
    gtk_paned_pack2(GTK_PANED(pr), a->right_nb, FALSE, FALSE);

    /* Abajo: los números y el estado. */
    GtkWidget *bot = gtk_hbox_new(FALSE, 6);
    a->info_label = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(a->info_label), 0, 0.5);
    gtk_label_set_ellipsize(GTK_LABEL(a->info_label), PANGO_ELLIPSIZE_END);
    gtk_label_set_selectable(GTK_LABEL(a->info_label), TRUE);
    gtk_widget_set_can_focus(a->info_label, FALSE);
    gtk_box_pack_start(GTK_BOX(bot), a->info_label, TRUE, TRUE, 6);
    gtk_box_pack_start(GTK_BOX(vbox), frame_box(NULL, bot), FALSE, FALSE, 0);
    a->statusbar = gtk_statusbar_new();
    gtk_box_pack_start(GTK_BOX(vbox), a->statusbar, FALSE, FALSE, 0);
    gtk_paned_set_position(GTK_PANED(pl), 280);
}

/* ---------- main ---------- */

int main(int argc, char **argv)
{
    sas_crash_handler("telescopium"); /* Windows: si se cae, dice dónde */
    sas_args_utf8(&argc, &argv);      /* Windows: los nombres de archivo con tildes, en UTF-8 */
    i18n_init(LOCALEDIR);
    if (ts_cli_wants(argc, argv)) { sas_attach_console(); return ts_cli_run(argc, argv); }

    App *a = g_new0(App, 1);
    a->cur = -1;
    settings_load(&a->st);
    sim_init(&a->sim);
    gtk_init(&argc, &argv);
    app_icon_init();                 /* antes de la primera ventana, la presentación incluida */
    {
        char **def = gtk_rc_get_default_files();
        for (int i = 0; def && def[i] && i < 8; i++) snprintf(a->rc_default[a->n_rc_default++], 512, "%s", def[i]);
    }
    app_apply_theme(a);
    const SplashText st = { "Telescopium", "Telescope optics simulation, star test, diffraction and atmospheric seeing",
                            TS_VERSION };
    if (a->st.splash) splash_show(splash_png, sizeof splash_png, &st);
    splash_step(0.25, _("Leyendo los instrumentos…"));
    ts_scopes_load_all(&a->scopes);
    splash_step(0.5, _("Armando la ventana…"));
    a->filling++;
    build(a);
    {
        GtkAction *ac = gtk_action_group_get_action(a->actions, "Night");
        gtk_toggle_action_set_active(GTK_TOGGLE_ACTION(ac), a->st.draw.night);
    }
    a->filling--;
    for (int i = 0; i < a->scopes.n && a->cur < 0; i++)
        if (!a->scopes.hidden[i] && (!strcmp(a->scopes.s[i].id, a->st.instrument) ||
                                     (!a->scopes.s[i].id[0] && !strcmp(a->scopes.s[i].name, a->st.instrument))))
            a->cur = i;
    for (int i = 0; i < a->scopes.n && a->cur < 0; i++) if (!a->scopes.hidden[i]) a->cur = i;
    a->sim.scope = a->scopes.s[a->cur];
    splash_step(0.65, _("Leyendo los estudios…"));
    ts_studies_load(&a->studies);
    a->cur_study = a->st.study[0] ? ts_studies_find(&a->studies, a->st.study) : -1;
    if (a->cur_study < 0 && a->studies.n) a->cur_study = 0;
    if (a->cur_study < 0) {
        /* la primera vez: una simulación con lo último que se usó */
        TsStudy s;
        ts_study_new(&s, TS_STUDY_SIM, &a->sim.scope);
        snprintf(s.name, sizeof s.name, "%s — %s", TS_STUDY_NAMES[TS_STUDY_SIM], a->sim.scope.name);
        s.ab = a->st.ab;
        s.cond = a->st.cond;
        s.lambda_nm = a->st.lambda_nm;
        s.defocus = a->st.defocus;
        ts_study_save(&s);
        a->cur_study = ts_studies_add(&a->studies, &s);
    }
    studies_fill(a);
    splash_step(0.8, _("Calculando la primera simulación…"));
    studies_open(a, a->cur_study);
    if (a->pending) { g_source_remove(a->pending); a->pending = 0; }
    run_sim(a);
    splash_close();
    gtk_widget_show_all(a->win);
    /* el panel de la derecha del estudio abierto (antes de mostrar la ventana las páginas no se pueden elegir) */
    if (app_study(a)) gtk_notebook_set_current_page(GTK_NOTEBOOK(a->right_nb), app_study(a)->kind);
    gtk_widget_grab_focus(a->area);
    app_status(a, _("Telescopium %s — F1 muestra las teclas"), TS_VERSION);
    for (int i = 1; i + 1 < argc; i++)
        if (!strcmp(argv[i], "--view"))
            for (int v = 0; v < V_N; v++) if (!strcmp(argv[i + 1], V_KEYS[v])) set_view(a, v);
    gtk_main();
    startest_finish(a);
    seeing_finish(a);
    if (a->save_pending && app_study(a)) ts_study_save(app_study(a));
    settings_save(&a->st);
    return 0;
}
