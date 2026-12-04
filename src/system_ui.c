/* Telescopium — los sistemas ópticos (panel derecho): la plantilla, las opciones, la tabla de superficies, el catálogo
 * de vidrios, lo que se ve en el centro y el paso al simulador de difracción.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "app.h"
#include "i18n.h"
#include "sttext.h"
#include "../core/glass.h"
#include "../core/rtio.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <strings.h>

#define CONNECT(w, sig, cb) g_signal_connect(w, sig, G_CALLBACK(cb), a)

/* las longitudes de onda: la principal primero; los pesos, la sensibilidad del ojo de día */
static const struct { const char *name; int n; double wl[RT_MAXW], wt[RT_MAXW]; } WSETS[] = {
    { N_("Visual: e, F, C y g"), 4, { TS_LINE_e, TS_LINE_F, TS_LINE_C, TS_LINE_g }, { 1, 0.14, 0.06, 0.02 } },
    { N_("Visual: e, F y C"), 3, { TS_LINE_e, TS_LINE_F, TS_LINE_C }, { 1, 0.14, 0.06 } },
    { N_("Fotográfico (cámara color): e, F, C, g"), 4, { TS_LINE_e, TS_LINE_F, TS_LINE_C, TS_LINE_g }, { 1, 0.8, 0.8, 0.5 } },
    { N_("Una sola: e (546 nm)"), 1, { TS_LINE_e }, { 1 } },
    { N_("Una sola: d (588 nm)"), 1, { TS_LINE_d }, { 1 } },
};
#define NWSETS ((int)(sizeof WSETS / sizeof *WSETS))

static TsStudy *cur(App *a)
{
    TsStudy *s = app_study(a);
    return s && s->kind == TS_STUDY_SYSTEM ? s : NULL;
}

static int lens_template(int t) { return t == RT_T_SINGLET || t == RT_T_DOUBLET || t == RT_T_DOUBLET_AIR || t == RT_T_ED; }

/* ---------- el cálculo ---------- */

static void show_result(App *a)
{
    TsStudy *s = cur(a);
    if (!s || !a->rt) return;
    const RtPlot *P = a->rt;
    if (!P->ok) {
        char *e = g_markup_escape_text(P->err[0] ? P->err : _("Sin sistema todavía."), -1);
        char *t = g_strdup_printf("<small>%s</small>", e);
        gtk_label_set_markup(GTK_LABEL(a->sy_result), t);
        g_free(t);
        g_free(e);
        gtk_widget_set_sensitive(a->sy_sim, FALSE);
        return;
    }
    const RtSummary *u = &P->sum;
    GString *g = g_string_new("");
    g_string_append_printf(g, _("<b>Focal %.1f mm · f/%.2f</b>\nStrehl policromático <b>%.3f</b>\n"), u->par.efl,
                           u->par.f_number, u->strehl_poly);
    for (int k = 0; k < P->sys.nw; k++)
        g_string_append_printf(g, _("<small>%.1f nm: Strehl %.3f · RMS λ/%.0f · puntos %.1f µm</small>\n"), P->sys.wl[k] * 1000,
                               u->strehl[k], u->rms_w[k] > 1e-6 ? 1 / u->rms_w[k] : 0, u->spot_rms[k] * 1000);
    if (u->sec_spectrum > 1e-6)
        g_string_append_printf(g, _("<small>Espectro secundario %.3f mm (F/%.0f)</small>\n"), u->sec_spectrum,
                               u->par.efl / u->sec_spectrum);
    if (P->sys.field_deg > 0)
        g_string_append_printf(g, _("<small>A %.2f°: Strehl %.3f</small>"), P->sys.field_deg, P->wave[RP_NF - 1].strehl);
    gtk_label_set_markup(GTK_LABEL(a->sy_result), g->str);
    g_string_free(g, TRUE);
    gtk_widget_set_sensitive(a->sy_sim, TRUE);
}

void system_recompute(App *a)
{
    TsStudy *s = cur(a);
    if (!s) return;
    if (!a->rt) a->rt = g_malloc0(sizeof *a->rt);
    rt_plot_compute(a->rt, &s->sys);
    if (a->rt->ok) {
        s->strehl = a->rt->sum.strehl_poly;
        s->rms = a->rt->sum.rms_w[0];
    } else s->strehl = s->rms = NAN;
    show_result(a);
    gtk_widget_queue_draw(a->area);
    studies_save_soon(a);
    studies_save_thumb(a);
}

static gboolean recompute_later(gpointer d)
{
    App *a = d;
    a->sy_pending = 0;
    system_recompute(a);
    return FALSE;
}

static void recompute_soon(App *a)
{
    if (a->sy_pending) g_source_remove(a->sy_pending);
    a->sy_pending = g_timeout_add(250, recompute_later, a);
}

/* ---------- los controles ---------- */

static int wset_of(const RtSystem *s)
{
    for (int k = 0; k < NWSETS; k++) {
        if (WSETS[k].n != s->nw) continue;
        int same = 1;
        for (int i = 0; i < s->nw; i++)
            if (fabs(WSETS[k].wl[i] - s->wl[i]) > 1e-6 || fabs(WSETS[k].wt[i] - s->wt[i]) > 1e-6) same = 0;
        if (same) return k;
    }
    return -1;
}

static void sensitivity(App *a)
{
    TsStudy *s = cur(a);
    if (!s) return;
    int t = gtk_combo_box_get_active(GTK_COMBO_BOX(a->sy_tmpl));
    gtk_widget_set_sensitive(a->sy_g1, lens_template(t));
    gtk_widget_set_sensitive(a->sy_g2, lens_template(t) && t != RT_T_SINGLET);
    gtk_widget_set_sensitive(a->sy_shift, s->sys.focus != RT_FOCUS_FIXED || 1);
}

void system_open(App *a)
{
    TsStudy *s = cur(a);
    if (!s) return;
    a->filling++;
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->sy_tmpl), s->sys_template >= 0 ? s->sys_template : RT_T_DOUBLET);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->sy_D), s->sys_D > 0 ? s->sys_D : s->scope.aperture);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->sy_F), s->sys_F > 0 ? s->sys_F : s->scope.focal);
    gtk_entry_set_text(GTK_ENTRY(a->sy_g1), s->sys_g1);
    gtk_entry_set_text(GTK_ENTRY(a->sy_g2), s->sys_g2);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->sy_obs), 100 * s->sys.obstruction);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->sy_field), s->sys.field_deg);
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->sy_focus), s->sys.focus);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->sy_shift), s->sys.focus_shift);
    int w = wset_of(&s->sys);
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->sy_wl), w >= 0 ? w : NWSETS);
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->sy_view), s->sys_view >= 0 && s->sys_view < RV_N ? s->sys_view : 0);
    a->filling--;
    sensitivity(a);
    if (!s->sys.n) {
        /* un estudio nuevo: se arma con la plantilla y el instrumento */
        char err[200];
        if (rt_template(&s->sys, s->sys_template >= 0 ? s->sys_template : RT_T_DOUBLET, s->sys_D, s->sys_F, s->sys_g1,
                        s->sys_g2, err, sizeof err))
            ;
        else app_status(a, "%s", err);
    }
    system_recompute(a);
}

static void on_param(GtkWidget *w, App *a)
{
    (void)w;
    TsStudy *s = cur(a);
    if (!s || a->filling) return;
    s->sys.obstruction = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->sy_obs)) / 100;
    s->sys.field_deg = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->sy_field));
    s->sys.focus = gtk_combo_box_get_active(GTK_COMBO_BOX(a->sy_focus));
    s->sys.focus_shift = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->sy_shift));
    int k = gtk_combo_box_get_active(GTK_COMBO_BOX(a->sy_wl));
    if (k >= 0 && k < NWSETS) {
        s->sys.nw = WSETS[k].n;
        for (int i = 0; i < s->sys.nw; i++) { s->sys.wl[i] = WSETS[k].wl[i]; s->sys.wt[i] = WSETS[k].wt[i]; }
    }
    sensitivity(a);
    recompute_soon(a);
}

static void on_tmpl_param(GtkWidget *w, App *a)
{
    (void)w;
    TsStudy *s = cur(a);
    if (!s || a->filling) return;
    s->sys_D = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->sy_D));
    s->sys_F = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->sy_F));
    snprintf(s->sys_g1, sizeof s->sys_g1, "%s", gtk_entry_get_text(GTK_ENTRY(a->sy_g1)));
    snprintf(s->sys_g2, sizeof s->sys_g2, "%s", gtk_entry_get_text(GTK_ENTRY(a->sy_g2)));
    sensitivity(a);
    studies_save_soon(a);
}

static void on_view(GtkWidget *w, App *a)
{
    (void)w;
    TsStudy *s = cur(a);
    if (!s || a->filling) return;
    s->sys_view = gtk_combo_box_get_active(GTK_COMBO_BOX(a->sy_view));
    gtk_widget_queue_draw(a->area);
    studies_save_soon(a);
}

static void on_build(GtkWidget *w, App *a)
{
    (void)w;
    TsStudy *s = cur(a);
    if (!s) return;
    on_tmpl_param(NULL, a);
    int t = gtk_combo_box_get_active(GTK_COMBO_BOX(a->sy_tmpl));
    RtSystem n;
    char err[300];
    GdkCursor *c = gdk_cursor_new(GDK_WATCH);
    gdk_window_set_cursor(gtk_widget_get_window(a->win), c);
    while (gtk_events_pending()) gtk_main_iteration();
    int ok = rt_template(&n, t, s->sys_D, s->sys_F, s->sys_g1, s->sys_g2, err, sizeof err);
    gdk_window_set_cursor(gtk_widget_get_window(a->win), NULL);
    gdk_cursor_unref(c);
    if (!ok) { app_status(a, "%s", err); return; }
    /* se conservan las longitudes de onda elegidas */
    n.nw = s->sys.nw ? s->sys.nw : n.nw;
    if (s->sys.nw) for (int i = 0; i < n.nw; i++) { n.wl[i] = s->sys.wl[i]; n.wt[i] = s->sys.wt[i]; }
    s->sys = n;
    s->sys_template = t;
    system_open(a);
    app_status(a, _("Armado: %s. La tabla de superficies se puede editar con «Superficies…»."), n.name);
}

/* ---------- la tabla de superficies ---------- */

enum { SC_NOTE, SC_R, SC_K, SC_A4, SC_A6, SC_A8, SC_T, SC_GLASS, SC_SD, SC_N };

static void fill_row(GtkListStore *st, GtkTreeIter *it, const RtSurf *f)
{
    char v[SC_N][48];
    snprintf(v[SC_R], 48, f->r == 0 ? "0" : "%.6g", f->r);
    snprintf(v[SC_K], 48, "%.6g", f->k);
    snprintf(v[SC_A4], 48, "%.6g", f->a[0]);
    snprintf(v[SC_A6], 48, "%.6g", f->a[1]);
    snprintf(v[SC_A8], 48, "%.6g", f->a[2]);
    snprintf(v[SC_T], 48, "%.6g", f->t);
    snprintf(v[SC_SD], 48, "%.6g", f->sd);
    gtk_list_store_set(st, it, SC_NOTE, f->note, SC_R, v[SC_R], SC_K, v[SC_K], SC_A4, v[SC_A4], SC_A6, v[SC_A6], SC_A8,
                       v[SC_A8], SC_T, v[SC_T], SC_GLASS, f->glass, SC_SD, v[SC_SD], -1);
}

static void read_row(GtkTreeModel *m, GtkTreeIter *it, RtSurf *f)
{
    gchar *v[SC_N];
    gtk_tree_model_get(m, it, SC_NOTE, &v[SC_NOTE], SC_R, &v[SC_R], SC_K, &v[SC_K], SC_A4, &v[SC_A4], SC_A6, &v[SC_A6],
                       SC_A8, &v[SC_A8], SC_T, &v[SC_T], SC_GLASS, &v[SC_GLASS], SC_SD, &v[SC_SD], -1);
    memset(f, 0, sizeof *f);
    snprintf(f->note, sizeof f->note, "%s", v[SC_NOTE] ? v[SC_NOTE] : "");
    f->r = g_ascii_strtod(v[SC_R], NULL);
    f->k = g_ascii_strtod(v[SC_K], NULL);
    f->a[0] = g_ascii_strtod(v[SC_A4], NULL);
    f->a[1] = g_ascii_strtod(v[SC_A6], NULL);
    f->a[2] = g_ascii_strtod(v[SC_A8], NULL);
    f->t = g_ascii_strtod(v[SC_T], NULL);
    snprintf(f->glass, sizeof f->glass, "%s", v[SC_GLASS] ? v[SC_GLASS] : "");
    f->sd = g_ascii_strtod(v[SC_SD], NULL);
    for (int k = 0; k < SC_N; k++) g_free(v[k]);
}

static void on_cell(GtkCellRendererText *r, gchar *path, gchar *text, GtkListStore *st)
{
    int col = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(r), "col"));
    GtkTreeIter it;
    if (!gtk_tree_model_get_iter_from_string(GTK_TREE_MODEL(st), &it, path)) return;
    char buf[64];
    if (col != SC_NOTE && col != SC_GLASS) {
        /* números: la coma decimal también vale; «plana» o vacío es 0 */
        snprintf(buf, sizeof buf, "%s", text);
        for (char *p = buf; *p; p++) if (*p == ',') *p = '.';
        char *end;
        double v = g_ascii_strtod(buf, &end);
        if (end == buf) v = 0;
        snprintf(buf, sizeof buf, "%.10g", v);
        text = buf;
    } else if (col == SC_GLASS) {
        const TsGlass *g = ts_glass_find(text);
        if (g) text = (gchar *)g->name;
        else if (!strcasecmp(text, "mirror") || !strcasecmp(text, "espejo")) text = "MIRROR";
        else if (!strcasecmp(text, "aire") || !strcasecmp(text, "air")) text = "";
    }
    gtk_list_store_set(st, &it, col, text, -1);
}

static GtkWidget *glass_list_dialog(GtkWindow *parent, char *out, size_t n);

static void on_glass_pick(GtkWidget *b, GtkTreeView *tv)
{
    GtkTreeSelection *sel = gtk_tree_view_get_selection(tv);
    GtkTreeModel *m;
    GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(sel, &m, &it)) return;
    char name[64] = "";
    GtkWidget *d = glass_list_dialog(GTK_WINDOW(gtk_widget_get_toplevel(b)), name, sizeof name);
    (void)d;
    if (name[0]) gtk_list_store_set(GTK_LIST_STORE(m), &it, SC_GLASS, name, -1);
}

static void on_row_add(GtkWidget *b, GtkTreeView *tv)
{
    (void)b;
    GtkListStore *st = GTK_LIST_STORE(gtk_tree_view_get_model(tv));
    GtkTreeSelection *sel = gtk_tree_view_get_selection(tv);
    GtkTreeModel *m;
    GtkTreeIter it, nw;
    RtSurf f;
    memset(&f, 0, sizeof f);
    f.t = 10;
    if (gtk_tree_selection_get_selected(sel, &m, &it)) gtk_list_store_insert_after(st, &nw, &it);
    else gtk_list_store_append(st, &nw);
    fill_row(st, &nw, &f);
    gtk_tree_selection_select_iter(sel, &nw);
}

static void on_row_del(GtkWidget *b, GtkTreeView *tv)
{
    (void)b;
    GtkTreeSelection *sel = gtk_tree_view_get_selection(tv);
    GtkTreeModel *m;
    GtkTreeIter it;
    if (gtk_tree_selection_get_selected(sel, &m, &it)) gtk_list_store_remove(GTK_LIST_STORE(m), &it);
}

static void on_row_move(GtkWidget *b, GtkTreeView *tv)
{
    int up = GPOINTER_TO_INT(g_object_get_data(G_OBJECT(b), "up"));
    GtkTreeSelection *sel = gtk_tree_view_get_selection(tv);
    GtkTreeModel *m;
    GtkTreeIter it, o;
    if (!gtk_tree_selection_get_selected(sel, &m, &it)) return;
    o = it;
    if (up) {
        GtkTreePath *p = gtk_tree_model_get_path(m, &it);
        if (gtk_tree_path_prev(p) && gtk_tree_model_get_iter(m, &o, p)) gtk_list_store_swap(GTK_LIST_STORE(m), &it, &o);
        gtk_tree_path_free(p);
    } else if (gtk_tree_model_iter_next(m, &o)) gtk_list_store_swap(GTK_LIST_STORE(m), &it, &o);
}

void system_edit_surfaces(App *a)
{
    TsStudy *s = cur(a);
    if (!s) return;
    GtkWidget *d = gtk_dialog_new_with_buttons(_("Superficies del sistema óptico"), GTK_WINDOW(a->win), GTK_DIALOG_MODAL,
                                               GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_APPLY, GTK_RESPONSE_APPLY,
                                               GTK_STOCK_OK, GTK_RESPONSE_OK, NULL);
    gtk_window_set_default_size(GTK_WINDOW(d), 980, 420);
    GtkListStore *st = gtk_list_store_new(SC_N, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING,
                                          G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_STRING);
    for (int i = 0; i < s->sys.n; i++) {
        GtkTreeIter it;
        gtk_list_store_append(st, &it);
        fill_row(st, &it, &s->sys.s[i]);
    }
    GtkWidget *tv = gtk_tree_view_new_with_model(GTK_TREE_MODEL(st));
    gtk_tree_view_set_grid_lines(GTK_TREE_VIEW(tv), GTK_TREE_VIEW_GRID_LINES_BOTH);
    const char *heads[SC_N] = { _("Nota"), _("Radio (mm)"), _("Cónica"), "a4 (r⁴)", "a6 (r⁶)", "a8 (r⁸)", _("Espesor (mm)"),
                                _("Vidrio"), _("Semidiámetro") };
    for (int c = 0; c < SC_N; c++) {
        GtkCellRenderer *r = gtk_cell_renderer_text_new();
        g_object_set(r, "editable", TRUE, NULL);
        if (c != SC_NOTE && c != SC_GLASS) g_object_set(r, "xalign", 1.0, NULL);
        g_object_set_data(G_OBJECT(r), "col", GINT_TO_POINTER(c));
        g_signal_connect(r, "edited", G_CALLBACK(on_cell), st);
        GtkTreeViewColumn *col = gtk_tree_view_column_new_with_attributes(heads[c], r, "text", c, NULL);
        gtk_tree_view_column_set_resizable(col, TRUE);
        gtk_tree_view_column_set_min_width(col, c == SC_NOTE ? 110 : 90);
        gtk_tree_view_append_column(GTK_TREE_VIEW(tv), col);
    }
    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(sw), tv);
    GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(d));
    GtkWidget *help = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(help),
                         _("<small>Desde el cielo. Radio positivo: el centro hacia donde va la luz al entrar (un espejo cóncavo "
                           "que recibe la luz es negativo); 0 es plana. Espesor: hasta la superficie siguiente, negativo "
                           "después de un espejo; el de la última llega al plano imagen. Vidrio: el medio que sigue (vacío = "
                           "aire, MIRROR = espejo, o un nombre del catálogo). Cónica: 0 esfera, −1 paraboloide.</small>"));
    gtk_label_set_line_wrap(GTK_LABEL(help), TRUE);
    gtk_widget_set_size_request(help, 940, -1);
    gtk_misc_set_alignment(GTK_MISC(help), 0, 0);
    gtk_box_pack_start(GTK_BOX(box), help, FALSE, FALSE, 4);
    gtk_box_pack_start(GTK_BOX(box), sw, TRUE, TRUE, 4);
    GtkWidget *bb = gtk_hbox_new(FALSE, 4);
    struct { const char *l; GCallback cb; int up; } B[] = { { N_("_Agregar"), G_CALLBACK(on_row_add), 0 },
                                                            { N_("_Quitar"), G_CALLBACK(on_row_del), 0 },
                                                            { N_("_Subir"), G_CALLBACK(on_row_move), 1 },
                                                            { N_("_Bajar"), G_CALLBACK(on_row_move), 0 },
                                                            { N_("_Vidrio del catálogo…"), G_CALLBACK(on_glass_pick), 0 } };
    for (size_t k = 0; k < G_N_ELEMENTS(B); k++) {
        GtkWidget *b = gtk_button_new_with_mnemonic(_(B[k].l));
        g_object_set_data(G_OBJECT(b), "up", GINT_TO_POINTER(B[k].up));
        g_signal_connect(b, "clicked", B[k].cb, tv);
        gtk_box_pack_start(GTK_BOX(bb), b, FALSE, FALSE, 0);
    }
    gtk_box_pack_start(GTK_BOX(box), bb, FALSE, FALSE, 4);
    gtk_widget_show_all(d);
    int r;
    while ((r = gtk_dialog_run(GTK_DIALOG(d))) == GTK_RESPONSE_APPLY || r == GTK_RESPONSE_OK) {
        RtSystem n = s->sys;
        n.n = 0;
        GtkTreeIter it;
        for (gboolean ok = gtk_tree_model_get_iter_first(GTK_TREE_MODEL(st), &it); ok && n.n < RT_MAXS;
             ok = gtk_tree_model_iter_next(GTK_TREE_MODEL(st), &it))
            read_row(GTK_TREE_MODEL(st), &it, &n.s[n.n++]);
        char err[300];
        if (!rt_system_valid(&n, err, sizeof err)) {
            GtkWidget *m = gtk_message_dialog_new(GTK_WINDOW(d), GTK_DIALOG_MODAL, GTK_MESSAGE_WARNING, GTK_BUTTONS_OK, "%s", err);
            gtk_dialog_run(GTK_DIALOG(m));
            gtk_widget_destroy(m);
            continue;
        }
        s->sys = n;
        s->sys_template = -1;
        system_recompute(a);
        if (r == GTK_RESPONSE_OK) break;
    }
    gtk_widget_destroy(d);
    g_object_unref(st);
}

static void on_surfaces(GtkWidget *w, App *a) { (void)w; system_edit_surfaces(a); }

/* ---------- el catálogo de vidrios ---------- */

enum { GC_NAME, GC_CAT, GC_ND, GC_VD, GC_PGF, GC_N };

static gboolean glass_visible(GtkTreeModel *m, GtkTreeIter *it, gpointer d)
{
    const char *q = gtk_entry_get_text(GTK_ENTRY(d));
    if (!q[0]) return TRUE;
    gchar *n;
    gtk_tree_model_get(m, it, GC_NAME, &n, -1);
    gboolean v = n && strcasestr(n, q) != NULL;
    g_free(n);
    return v;
}

static void on_glass_filter(GtkEntry *e, GtkTreeModelFilter *f) { (void)e; gtk_tree_model_filter_refilter(f); }

static GtkWidget *glass_list_dialog(GtkWindow *parent, char *out, size_t n)
{
    GtkWidget *d = gtk_dialog_new_with_buttons(_("Catálogo de vidrios"), parent, GTK_DIALOG_MODAL, GTK_STOCK_CLOSE,
                                               GTK_RESPONSE_CLOSE, out ? GTK_STOCK_OK : NULL, GTK_RESPONSE_OK, NULL);
    gtk_window_set_default_size(GTK_WINDOW(d), 560, 520);
    GtkListStore *st = gtk_list_store_new(GC_N, G_TYPE_STRING, G_TYPE_STRING, G_TYPE_DOUBLE, G_TYPE_DOUBLE, G_TYPE_DOUBLE);
    for (int i = 0; i < ts_glass_count(); i++) {
        const TsGlass *g = ts_glass_at(i);
        GtkTreeIter it;
        double ng = ts_glass_n(g, TS_LINE_g), nF = ts_glass_n(g, TS_LINE_F), nC = ts_glass_n(g, TS_LINE_C);
        gtk_list_store_append(st, &it);
        gtk_list_store_set(st, &it, GC_NAME, g->name, GC_CAT, _(TS_GLASS_CATS[g->cat]), GC_ND, g->nd, GC_VD, g->vd,
                           GC_PGF, (ng - nF) / (nF - nC), -1);
    }
    GtkWidget *q = gtk_entry_new();
    GtkTreeModel *f = gtk_tree_model_filter_new(GTK_TREE_MODEL(st), NULL);
    gtk_tree_model_filter_set_visible_func(GTK_TREE_MODEL_FILTER(f), glass_visible, q, NULL);
    g_signal_connect(q, "changed", G_CALLBACK(on_glass_filter), f);
    GtkWidget *tv = gtk_tree_view_new_with_model(f);
    const char *heads[GC_N] = { _("Vidrio"), _("Catálogo"), "nd", "Vd", "Pg,F" };
    for (int c = 0; c < GC_N; c++) {
        GtkCellRenderer *r = gtk_cell_renderer_text_new();
        GtkTreeViewColumn *col = gtk_tree_view_column_new_with_attributes(heads[c], r, "text", c, NULL);
        gtk_tree_view_column_set_sort_column_id(col, c);
        gtk_tree_view_append_column(GTK_TREE_VIEW(tv), col);
    }
    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(sw), tv);
    GtkWidget *box = gtk_dialog_get_content_area(GTK_DIALOG(d));
    GtkWidget *hb = gtk_hbox_new(FALSE, 6);
    gtk_box_pack_start(GTK_BOX(hb), gtk_label_new(_("Buscar:")), FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), q, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(box), hb, FALSE, FALSE, 4);
    gtk_box_pack_start(GTK_BOX(box), sw, TRUE, TRUE, 4);
    char *note = g_strdup_printf(_("<small>Schott y Ohara (refractiveindex.info, CC0), la fluorita y clásicos por nd y Vd. "
                                   "Los propios van en %s, una línea por vidrio: «NOMBRE nd Vd» o «NOMBRE sellmeier B1 C1 B2 C2 "
                                   "B3 C3».</small>"), ts_glass_user_path());
    GtkWidget *l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), note);
    g_free(note);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_box_pack_start(GTK_BOX(box), l, FALSE, FALSE, 4);
    gtk_widget_show_all(d);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_OK && out) {
        GtkTreeModel *m;
        GtkTreeIter it;
        if (gtk_tree_selection_get_selected(gtk_tree_view_get_selection(GTK_TREE_VIEW(tv)), &m, &it)) {
            gchar *nm;
            gtk_tree_model_get(m, &it, GC_NAME, &nm, -1);
            snprintf(out, n, "%s", nm);
            g_free(nm);
        }
    }
    gtk_widget_destroy(d);
    g_object_unref(st);
    g_object_unref(f);
    return NULL;
}

void system_glass_catalog(App *a)
{
    ts_glass_reload();
    glass_list_dialog(GTK_WINDOW(a->win), NULL, 0);
}

static void on_glasses(GtkWidget *w, App *a) { (void)w; system_glass_catalog(a); }

/* ---------- importar, exportar y simular ---------- */

static void on_import(GtkWidget *w, App *a)
{
    (void)w;
    TsStudy *s = cur(a);
    if (!s) return;
    GtkWidget *d = gtk_file_chooser_dialog_new(_("Abrir un sistema óptico"), GTK_WINDOW(a->win), GTK_FILE_CHOOSER_ACTION_OPEN,
                                               GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT, NULL);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d)), err[300];
        RtSystem n;
        if (rt_system_load_file(f, &n, err, sizeof err)) {
            s->sys = n;
            s->sys_template = -1;
            system_open(a);
        } else app_status(a, "%s", err);
        g_free(f);
    }
    gtk_widget_destroy(d);
}

static void on_export(GtkWidget *w, App *a)
{
    (void)w;
    TsStudy *s = cur(a);
    if (!s) return;
    GtkWidget *d = gtk_file_chooser_dialog_new(_("Guardar el sistema óptico"), GTK_WINDOW(a->win), GTK_FILE_CHOOSER_ACTION_SAVE,
                                               GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_SAVE, GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(d), TRUE);
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(d), "sistema.json");
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
        if (rt_system_save_file(f, &s->sys)) app_status(a, _("Sistema guardado en %s"), f);
        else app_status(a, _("No se pudo escribir %s"), f);
        g_free(f);
    }
    gtk_widget_destroy(d);
}

/* El frente de onda del trazado pasa al simulador: las aberraciones de la λ principal, en el eje o en el borde. */
void system_to_sim(App *a, int field_edge)
{
    TsStudy *s = cur(a);
    if (!s || !a->rt || !a->rt->ok) return;
    const RtWave *w = field_edge ? &a->rt->wave[RP_NF - 1] : &a->rt->wave_l[0];
    TsScope sc = s->scope;
    snprintf(sc.name, sizeof sc.name, "%s", s->sys.name);
    sc.id[0] = 0;
    sc.aperture = s->sys.aperture;
    sc.focal = a->rt->sum.par.efl;
    sc.obstruction = s->sys.obstruction;
    int t = s->sys_template;
    int type = t == RT_T_NEWTON || t == RT_T_SPHERE ? TS_NEWTON : t == RT_T_CASS || t == RT_T_DK ? TS_CASS : t == RT_T_RC ? TS_RC :
               t == RT_T_SCT ? TS_SCT : t == RT_T_MAK ? TS_MAK : t == RT_T_ED ? TS_APO : lens_template(t) ? TS_ACHRO : TS_OTHER;
    double obs = sc.obstruction;
    ts_scope_type_defaults(&sc, type);
    sc.obstruction = obs;
    /* studies_new reubica la lista y cambia el estudio abierto: copiar todo antes */
    RtWave wv = *w;
    w = &wv;
    char sname[128];
    snprintf(sname, sizeof sname, "%s", s->sys.name);
    double lam = s->sys.wl[0] * 1000;
    s = NULL;
    studies_new(a, TS_STUDY_SIM);
    TsStudy *n = app_study(a);
    if (!n) return;
    n->scope = sc;
    n->lambda_nm = lam;
    ts_aberr_zero(&n->ab);
    n->ab.c[TS_AB_SPHERICAL] = w->z[11];
    n->ab.c[TS_AB_SPHERICAL2] = w->z[22];
    n->ab.c[TS_AB_SPHERICAL3] = w->z[37];
    n->ab.c[TS_AB_ASTIG] = hypot(w->z[5], w->z[6]);
    n->ab.angle[TS_AB_ASTIG] = atan2(w->z[5], w->z[6]) * 90 / M_PI;
    n->ab.c[TS_AB_COMA] = hypot(w->z[7], w->z[8]);
    n->ab.angle[TS_AB_COMA] = atan2(w->z[7], w->z[8]) * 180 / M_PI;
    n->ab.c[TS_AB_TREFOIL] = hypot(w->z[9], w->z[10]);
    n->ab.angle[TS_AB_TREFOIL] = atan2(w->z[9], w->z[10]) * 60 / M_PI;
    snprintf(n->name, sizeof n->name, field_edge ? _("%.100s, borde del campo") : "%.120s", sname);
    studies_open(a, a->cur_study);
    studies_save_soon(a);
    app_status(a, _("Simulación de difracción con el frente de onda del sistema (%.0f nm%s): esférica %+.3f, coma %.3f, "
                    "astigmatismo %.3f λ RMS."),
               lam, field_edge ? _(", borde del campo") : "", w->z[11], hypot(w->z[7], w->z[8]),
               hypot(w->z[5], w->z[6]));
}

static void on_sim(GtkWidget *w, App *a)
{
    (void)w;
    system_to_sim(a, gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(a->sy_edge)));
}

/* ---------- el panel ---------- */

static GtkWidget *frame(const char *title, GtkWidget *child)
{
    GtkWidget *f = gtk_frame_new(title);
    gtk_container_set_border_width(GTK_CONTAINER(child), 6);
    gtk_container_add(GTK_CONTAINER(f), child);
    return f;
}

static GtkWidget *lab(const char *t)
{
    GtkWidget *l = gtk_label_new(t);
    gtk_misc_set_alignment(GTK_MISC(l), 0, 0.5);
    return l;
}

static GtkWidget *spin(double lo, double hi, double step, int digits)
{
    GtkWidget *s = gtk_spin_button_new_with_range(lo, hi, step);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), digits);
    return s;
}

#define ATT(t, w, c0, c1, r) gtk_table_attach(GTK_TABLE(t), w, c0, c1, r, r + 1, GTK_FILL, GTK_FILL, 3, 2)

static GtkWidget *glass_entry(void)
{
    GtkWidget *e = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(e), 10);
    GtkListStore *st = gtk_list_store_new(1, G_TYPE_STRING);
    for (int i = 0; i < ts_glass_count(); i++) {
        GtkTreeIter it;
        gtk_list_store_append(st, &it);
        gtk_list_store_set(st, &it, 0, ts_glass_at(i)->name, -1);
    }
    GtkEntryCompletion *c = gtk_entry_completion_new();
    gtk_entry_completion_set_model(c, GTK_TREE_MODEL(st));
    gtk_entry_completion_set_text_column(c, 0);
    gtk_entry_set_completion(GTK_ENTRY(e), c);
    g_object_unref(st);
    g_object_unref(c);
    return e;
}

GtkWidget *system_panel_new(App *a)
{
    GtkWidget *box = gtk_vbox_new(FALSE, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 6);

    GtkWidget *t = gtk_table_new(6, 2, FALSE);
    a->sy_tmpl = gtk_combo_box_new_text();
    for (int k = 0; k < RT_T_N; k++) gtk_combo_box_append_text(GTK_COMBO_BOX(a->sy_tmpl), _(RT_TEMPLATE_NAMES[k]));
    CONNECT(a->sy_tmpl, "changed", on_tmpl_param);
    gtk_table_attach(GTK_TABLE(t), a->sy_tmpl, 0, 2, 0, 1, GTK_FILL | GTK_EXPAND, GTK_FILL, 3, 2);
    ATT(t, lab(_("Abertura (mm)")), 0, 1, 1);
    a->sy_D = spin(10, 2000, 1, 0);
    CONNECT(a->sy_D, "value-changed", on_tmpl_param);
    ATT(t, a->sy_D, 1, 2, 1);
    ATT(t, lab(_("Focal (mm)")), 0, 1, 2);
    a->sy_F = spin(20, 30000, 10, 0);
    CONNECT(a->sy_F, "value-changed", on_tmpl_param);
    ATT(t, a->sy_F, 1, 2, 2);
    ATT(t, lab(_("Vidrio 1 (crown)")), 0, 1, 3);
    a->sy_g1 = glass_entry();
    gtk_widget_set_tooltip_text(a->sy_g1, _("Vacío: N-BK7 (S-FPL53 en el doblete ED)"));
    CONNECT(a->sy_g1, "changed", on_tmpl_param);
    ATT(t, a->sy_g1, 1, 2, 3);
    ATT(t, lab(_("Vidrio 2 (flint)")), 0, 1, 4);
    a->sy_g2 = glass_entry();
    gtk_widget_set_tooltip_text(a->sy_g2, _("Vacío: F2 (S-BSM2 en el doblete ED)"));
    CONNECT(a->sy_g2, "changed", on_tmpl_param);
    ATT(t, a->sy_g2, 1, 2, 4);
    GtkWidget *hb = gtk_hbox_new(FALSE, 4);
    a->sy_build = gtk_button_new_with_mnemonic(_("_Armar"));
    gtk_widget_set_tooltip_text(a->sy_build, _("Arma el sistema con la plantilla y lo resuelve: la focal, la esférica, el color "
                                                "y, donde se puede, la coma. Reemplaza la tabla de superficies."));
    CONNECT(a->sy_build, "clicked", on_build);
    gtk_box_pack_start(GTK_BOX(hb), a->sy_build, TRUE, TRUE, 0);
    gtk_table_attach(GTK_TABLE(t), hb, 0, 2, 5, 6, GTK_FILL, GTK_FILL, 3, 4);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Plantilla"), t), FALSE, FALSE, 0);

    t = gtk_table_new(7, 2, FALSE);
    ATT(t, lab(_("Obstrucción (%)")), 0, 1, 0);
    a->sy_obs = spin(0, 80, 1, 0);
    CONNECT(a->sy_obs, "value-changed", on_param);
    ATT(t, a->sy_obs, 1, 2, 0);
    ATT(t, lab(_("Campo (°, semiángulo)")), 0, 1, 1);
    a->sy_field = spin(0, 10, 0.05, 2);
    CONNECT(a->sy_field, "value-changed", on_param);
    ATT(t, a->sy_field, 1, 2, 1);
    ATT(t, lab(_("Plano imagen")), 0, 1, 2);
    a->sy_focus = gtk_combo_box_new_text();
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sy_focus), _("mejor foco"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sy_focus), _("foco paraxial"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sy_focus), _("el de la tabla"));
    CONNECT(a->sy_focus, "changed", on_param);
    ATT(t, a->sy_focus, 1, 2, 2);
    ATT(t, lab(_("Corrimiento (mm)")), 0, 1, 3);
    a->sy_shift = spin(-100, 100, 0.01, 3);
    CONNECT(a->sy_shift, "value-changed", on_param);
    ATT(t, a->sy_shift, 1, 2, 3);
    ATT(t, lab(_("Colores")), 0, 1, 4);
    a->sy_wl = gtk_combo_box_new_text();
    for (int k = 0; k < NWSETS; k++) gtk_combo_box_append_text(GTK_COMBO_BOX(a->sy_wl), _(WSETS[k].name));
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sy_wl), _("los del archivo"));
    CONNECT(a->sy_wl, "changed", on_param);
    ATT(t, a->sy_wl, 1, 2, 4);
    GtkWidget *b2 = gtk_hbox_new(TRUE, 4);
    GtkWidget *bs = gtk_button_new_with_mnemonic(_("_Superficies…"));
    CONNECT(bs, "clicked", on_surfaces);
    GtkWidget *bg = gtk_button_new_with_mnemonic(_("_Vidrios…"));
    CONNECT(bg, "clicked", on_glasses);
    gtk_box_pack_start(GTK_BOX(b2), bs, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(b2), bg, TRUE, TRUE, 0);
    gtk_table_attach(GTK_TABLE(t), b2, 0, 2, 5, 6, GTK_FILL, GTK_FILL, 3, 4);
    GtkWidget *b3 = gtk_hbox_new(TRUE, 4);
    GtkWidget *bi = gtk_button_new_with_mnemonic(_("_Abrir…"));
    CONNECT(bi, "clicked", on_import);
    GtkWidget *be = gtk_button_new_with_mnemonic(_("_Guardar…"));
    CONNECT(be, "clicked", on_export);
    gtk_box_pack_start(GTK_BOX(b3), bi, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(b3), be, TRUE, TRUE, 0);
    gtk_table_attach(GTK_TABLE(t), b3, 0, 2, 6, 7, GTK_FILL, GTK_FILL, 3, 2);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Sistema"), t), FALSE, FALSE, 0);

    GtkWidget *vb = gtk_vbox_new(FALSE, 4);
    a->sy_view = gtk_combo_box_new_text();
    for (int k = 0; k < RV_N; k++) gtk_combo_box_append_text(GTK_COMBO_BOX(a->sy_view), _(RV_NAMES[k]));
    CONNECT(a->sy_view, "changed", on_view);
    gtk_box_pack_start(GTK_BOX(vb), a->sy_view, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Ver"), vb), FALSE, FALSE, 0);

    vb = gtk_vbox_new(FALSE, 4);
    a->sy_result = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(a->sy_result), 0, 0);
    gtk_label_set_line_wrap(GTK_LABEL(a->sy_result), TRUE);
    gtk_widget_set_size_request(a->sy_result, 250, -1);
    gtk_box_pack_start(GTK_BOX(vb), a->sy_result, FALSE, FALSE, 0);
    a->sy_edge = gtk_check_button_new_with_mnemonic(_("En el _borde del campo"));
    gtk_box_pack_start(GTK_BOX(vb), a->sy_edge, FALSE, FALSE, 0);
    a->sy_sim = gtk_button_new_with_mnemonic(_("Simular _difracción"));
    gtk_widget_set_tooltip_text(a->sy_sim, _("Una simulación nueva con el frente de onda de este sistema (la λ principal): "
                                             "la estrella, el star test, la MTF…"));
    CONNECT(a->sy_sim, "clicked", on_sim);
    gtk_box_pack_start(GTK_BOX(vb), a->sy_sim, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Resultado"), vb), FALSE, FALSE, 0);

    GtkWidget *sw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sw), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_add_with_viewport(GTK_SCROLLED_WINDOW(sw), box);
    gtk_viewport_set_shadow_type(GTK_VIEWPORT(gtk_bin_get_child(GTK_BIN(sw))), GTK_SHADOW_NONE);
    return sw;
}
