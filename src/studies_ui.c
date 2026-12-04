/* Telescopium — la lista de estudios del panel izquierdo: agrupados por tipo (simulaciones ópticas, star tests,
 * seeing), con su miniatura; abrir, crear, renombrar, duplicar, borrar y exportar el informe.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "app.h"
#include "draw.h"
#include "report.h"
#include "sttext.h"
#include "i18n.h"
#include "../core/jsonw.h"

#include <gdk/gdkkeysyms.h>

#include <math.h>
#include <unistd.h>
#include <stdio.h>
#include <string.h>

enum { SL_PIX, SL_TEXT, SL_INDEX, SL_N };   /* SL_INDEX: índice del estudio, o −1−tipo en las filas de grupo */

TsStudy *app_study(App *a)
{
    return a->cur_study >= 0 && a->cur_study < a->studies.n ? &a->studies.s[a->cur_study] : NULL;
}

static GdkPixbuf *thumb_for(const TsStudy *s)
{
    char path[1100];
    ts_study_paths(s, NULL, path, NULL, sizeof path);
    GdkPixbuf *pb = gdk_pixbuf_new_from_file_at_size(path, 40, 40, NULL);
    if (pb) return pb;
    pb = gdk_pixbuf_new(GDK_COLORSPACE_RGB, FALSE, 8, 40, 40);
    gdk_pixbuf_fill(pb, 0x0b1220ff);
    return pb;
}

static char *row_text(const TsStudy *s)
{
    char dn[200];
    study_name(s, dn, sizeof dn);
    char *name = g_markup_escape_text(dn, -1);
    char *scope = g_markup_escape_text(s->scope.name[0] ? s->scope.name : _("sin instrumento"), -1);
    char val[80] = "";
    if (s->kind == TS_STUDY_SEEING && isfinite(s->seeing)) snprintf(val, sizeof val, _(" · seeing %.2f″"), s->seeing);
    else if (isfinite(s->strehl)) snprintf(val, sizeof val, _(" · Strehl %.3f"), s->strehl);
    char *t = g_strdup_printf("<b>%s</b>\n<small>%s\n%s%s</small>", name, s->created, scope, val);
    g_free(name);
    g_free(scope);
    return t;
}

void studies_fill(App *a)
{
    a->filling++;
    gtk_tree_store_clear(a->study_store);
    GtkTreeIter sel, grp[TS_STUDY_N];
    int have = 0;
    for (int k = 0; k < TS_STUDY_N; k++) {
        int count = 0;
        for (int i = 0; i < a->studies.n; i++) count += a->studies.s[i].kind == k;
        char *t = g_strdup_printf("<b>%s</b>  <small>(%d)</small>", _(TS_STUDY_GROUPS[k]), count);
        gtk_tree_store_append(a->study_store, &grp[k], NULL);
        gtk_tree_store_set(a->study_store, &grp[k], SL_PIX, NULL, SL_TEXT, t, SL_INDEX, -1 - k, -1);
        g_free(t);
    }
    for (int i = 0; i < a->studies.n; i++) {
        const TsStudy *s = &a->studies.s[i];
        GtkTreeIter it;
        gtk_tree_store_append(a->study_store, &it, &grp[s->kind]);
        GdkPixbuf *pb = thumb_for(s);
        char *t = row_text(s);
        gtk_tree_store_set(a->study_store, &it, SL_PIX, pb, SL_TEXT, t, SL_INDEX, i, -1);
        g_object_unref(pb);
        g_free(t);
        if (i == a->cur_study) { sel = it; have = 1; }
    }
    gtk_tree_view_expand_all(GTK_TREE_VIEW(a->study_view));
    if (have) {
        gtk_tree_selection_select_iter(gtk_tree_view_get_selection(GTK_TREE_VIEW(a->study_view)), &sel);
        GtkTreePath *p = gtk_tree_model_get_path(GTK_TREE_MODEL(a->study_store), &sel);
        gtk_tree_view_scroll_to_cell(GTK_TREE_VIEW(a->study_view), p, NULL, FALSE, 0, 0);
        gtk_tree_path_free(p);
    }
    a->filling--;
}

/* Actualiza solo la fila del estudio abierto (miniatura y texto), sin rearmar la lista. */
static gboolean update_row(GtkTreeModel *m, GtkTreePath *p, GtkTreeIter *it, gpointer d)
{
    (void)p;
    App *a = d;
    int i;
    gtk_tree_model_get(m, it, SL_INDEX, &i, -1);
    if (i != a->cur_study) return FALSE;
    GdkPixbuf *pb = thumb_for(&a->studies.s[i]);
    char *t = row_text(&a->studies.s[i]);
    gtk_tree_store_set(a->study_store, it, SL_PIX, pb, SL_TEXT, t, -1);
    g_object_unref(pb);
    g_free(t);
    return TRUE;
}

void studies_open(App *a, int i)
{
    if (i < 0 || i >= a->studies.n) return;
    a->cur_study = i;
    TsStudy *s = &a->studies.s[i];
    snprintf(a->st.study, sizeof a->st.study, "%s", s->id);
    if (s->kind == TS_STUDY_SIM) {
        a->st.ab = s->ab;
        a->st.cond = s->cond;
        a->st.defocus = s->defocus;
        a->st.lambda_nm = s->lambda_nm;
    }
    a->sim.scope = s->scope;
    gtk_notebook_set_current_page(GTK_NOTEBOOK(a->right_nb), s->kind);
    startest_open(a);
    seeing_open(a);
    system_open(a);
    app_study_kind_changed(a);
    app_sim_to_ui(a);
    app_title(a);
}

static void save_now(App *a)
{
    TsStudy *s = app_study(a);
    if (s && !ts_study_save(s)) {
        char p[1100];
        ts_study_paths(s, p, NULL, NULL, sizeof p);
        app_status(a, _("No se pudo guardar %s"), p);
    }
}

static gboolean save_later(gpointer d)
{
    App *a = d;
    a->save_pending = 0;
    save_now(a);
    return FALSE;
}

void studies_save_soon(App *a)
{
    if (a->save_pending) g_source_remove(a->save_pending);
    a->save_pending = g_timeout_add(600, save_later, a);
    gtk_tree_model_foreach(GTK_TREE_MODEL(a->study_store), update_row, a);
}

void studies_save_thumb(App *a)
{
    TsStudy *s = app_study(a);
    if (!s) return;
    char thumb[1100];
    ts_study_paths(s, NULL, thumb, NULL, sizeof thumb);
    ts_mkdirs_for(thumb);
    cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 48, 48);
    cairo_t *cr = cairo_create(sf);
    if (s->kind == TS_STUDY_STARTEST) draw_fit_thumb(cr, 48, &a->fit);
    else if (s->kind == TS_STUDY_SEEING) draw_seeing_thumb(cr, 48, &a->see_plot);
    else if (s->kind == TS_STUDY_SYSTEM) draw_rt_thumb(cr, 48, a->rt, 0);
    else draw_sim_thumb(cr, 48, &a->sim, 0);
    cairo_destroy(cr);
    cairo_surface_write_to_png(sf, thumb);
    cairo_surface_destroy(sf);
    gtk_tree_model_foreach(GTK_TREE_MODEL(a->study_store), update_row, a);
}

void studies_after_sim(App *a)
{
    TsStudy *s = app_study(a);
    if (!s || s->kind != TS_STUDY_SIM || !a->sim.ok) return;
    s->scope = a->sim.scope;
    s->ab = a->sim.ab;
    s->cond = a->sim.cond;
    s->lambda_nm = a->sim.lambda_nm;
    s->defocus = a->sim.defocus;
    s->strehl = a->sim.strehl;
    s->rms = a->sim.pup.rms;
    /* la miniatura, en colores de día (la lista se ve también de noche, pero el archivo queda para siempre) */
    studies_save_thumb(a);
    studies_save_soon(a);   /* al mover un control se guarda una vez, al final */
}

void studies_scope_changed(App *a)
{
    TsStudy *s = app_study(a);
    if (s && s->kind == TS_STUDY_SIM) s->scope = a->sim.scope;
    if (s && s->kind == TS_STUDY_STARTEST && strcmp(s->scope.name, a->sim.scope.name)) {
        s->scope = a->sim.scope;
        if (a->sim.scope.pixel_um > 0) s->st.pixel_um = a->sim.scope.pixel_um;
        startest_open(a);
        studies_save_soon(a);
        if (s->st.done) app_status(a, _("Otro instrumento para «%s»: volvé a analizar para que el resultado sea con él."), s->name);
    }
    if (s && s->kind == TS_STUDY_SEEING && strcmp(s->scope.name, a->sim.scope.name)) {
        s->scope = a->sim.scope;
        if (a->sim.scope.pixel_um > 0) s->see.pixel_um = a->sim.scope.pixel_um;
        seeing_open(a);
        studies_save_soon(a);
        if (s->see.done) app_status(a, _("Otro instrumento para «%s»: volvé a analizar para que el resultado sea con él."), s->name);
    }
    app_title(a);
}

void studies_new(App *a, int kind)
{
    if (a->save_pending) { g_source_remove(a->save_pending); a->save_pending = 0; save_now(a); }
    TsStudy s;
    ts_study_new(&s, kind, &a->sim.scope);
    /* en español: se muestra traducido (study_name) */
    snprintf(s.name, sizeof s.name, "%s — %s", TS_STUDY_NAMES[kind], a->sim.scope.name[0] ? a->sim.scope.name : "sin instrumento");
    s.lambda_nm = kind == TS_STUDY_STARTEST ? 540 : a->st.lambda_nm;
    s.defocus = a->st.defocus;
    s.ab.tde_start = a->st.ab.tde_start;
    if (kind == TS_STUDY_SEEING) seeing_new_defaults(a, &s);
    if (kind == TS_STUDY_SYSTEM) {
        /* el instrumento elegido da la abertura, la focal y la plantilla */
        static const int TT[TS_NTYPES] = { RT_T_DOUBLET, RT_T_ED, RT_T_NEWTON, RT_T_CASS, RT_T_RC, RT_T_SCT, RT_T_MAK, RT_T_DOUBLET };
        s.sys_template = TT[s.scope.type >= 0 && s.scope.type < TS_NTYPES ? s.scope.type : 0];
        s.sys_D = s.scope.aperture;
        s.sys_F = s.scope.focal;
        s.sys.n = 0;
    }
    ts_study_save(&s);
    if (kind != TS_STUDY_SIM) {
        /* la miniatura, vacía hasta que se analice */
        char thumb[1100];
        ts_study_paths(&s, NULL, thumb, NULL, sizeof thumb);
        unlink(thumb);
    }
    /* el más nuevo va primero */
    TsStudies *l = &a->studies;
    if (ts_studies_add(l, &s) < 0) return;
    memmove(l->s + 1, l->s, sizeof *l->s * (size_t)(l->n - 1));
    l->s[0] = s;
    a->cur_study = 0;
    studies_fill(a);
    studies_open(a, 0);
    char dn[200];
    study_name(&s, dn, sizeof dn);
    if (kind == TS_STUDY_SEEING)
        app_status(a, _("Medición de seeing nueva con %s: elegí el video a la derecha y apretá Analizar."),
                    s.scope.name[0] ? s.scope.name : _("sin instrumento"));
    else if (kind == TS_STUDY_STARTEST)
        app_status(a, _("Star test nuevo con %s: elegí las dos imágenes a la derecha y apretá Analizar."),
                    s.scope.name[0] ? s.scope.name : _("sin instrumento"));
    else app_status(a, _("Estudio nuevo: %s. Se guarda solo; F2 para cambiarle el nombre."), dn);
}

void studies_rename(App *a)
{
    TsStudy *s = app_study(a);
    if (!s) return;
    TsStudy c = *s;
    char dn[sizeof s->name];
    study_name(s, dn, sizeof dn);
    snprintf(c.name, sizeof c.name, "%s", dn);      /* se edita el nombre como se lo ve */
    if (!ts_study_dialog(a, &c)) return;
    if (strcmp(c.name, dn)) snprintf(s->name, sizeof s->name, "%s", c.name);
    snprintf(s->notes, sizeof s->notes, "%s", c.notes);
    save_now(a);
    gtk_tree_model_foreach(GTK_TREE_MODEL(a->study_store), update_row, a);
    app_title(a);
}

void studies_duplicate(App *a)
{
    TsStudy *s = app_study(a);
    if (!s) return;
    TsStudy c = *s;
    char id[40], created[24];
    TsStudy fresh;
    ts_study_new(&fresh, s->kind, &s->scope);
    snprintf(id, sizeof id, "%s", fresh.id);
    snprintf(created, sizeof created, "%s", fresh.created);
    snprintf(c.id, sizeof c.id, "%s", id);
    snprintf(c.created, sizeof c.created, "%s", created);
    char name[128];
    char dn[200];
    study_name(s, dn, sizeof dn);
    snprintf(name, sizeof name, _("%s (copia)"), dn);
    snprintf(c.name, sizeof c.name, "%s", name);
    ts_study_save(&c);
    /* la miniatura, copiada */
    char src[1100], dst[1100];
    ts_study_paths(s, NULL, src, NULL, sizeof src);
    ts_study_paths(&c, NULL, dst, NULL, sizeof dst);
    gchar *buf;
    gsize len;
    if (g_file_get_contents(src, &buf, &len, NULL)) { g_file_set_contents(dst, buf, (gssize)len, NULL); g_free(buf); }
    /* y lo que haya en su carpeta (las imágenes del ajuste del star test) */
    char sd[1100], dd[1100];
    ts_study_paths(s, NULL, NULL, sd, sizeof sd);
    ts_study_paths(&c, NULL, NULL, dd, sizeof dd);
    GDir *dir = g_dir_open(sd, 0, NULL);
    if (dir) {
        g_mkdir_with_parents(dd, 0755);
        const char *f;
        while ((f = g_dir_read_name(dir))) {
            char *a1 = g_build_filename(sd, f, NULL), *a2 = g_build_filename(dd, f, NULL);
            if (g_file_get_contents(a1, &buf, &len, NULL)) { g_file_set_contents(a2, buf, (gssize)len, NULL); g_free(buf); }
            g_free(a1);
            g_free(a2);
        }
        g_dir_close(dir);
    }
    TsStudies *l = &a->studies;
    if (ts_studies_add(l, &c) < 0) return;
    memmove(l->s + 1, l->s, sizeof *l->s * (size_t)(l->n - 1));
    l->s[0] = c;
    a->cur_study = 0;
    studies_fill(a);
    studies_open(a, 0);
}

void studies_delete(App *a)
{
    TsStudy *s = app_study(a);
    if (!s) return;
    GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(a->win), GTK_DIALOG_MODAL, GTK_MESSAGE_QUESTION, GTK_BUTTONS_NONE,
                                          _("¿Borrar el estudio «%s»?"), s->name);
    gtk_message_dialog_format_secondary_text(GTK_MESSAGE_DIALOG(d), _("Se borran sus datos y sus resultados guardados. "
                                             "Los archivos originales (imágenes, videos) no se tocan."));
    gtk_dialog_add_buttons(GTK_DIALOG(d), GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_DELETE, GTK_RESPONSE_OK, NULL);
    int r = gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    if (r != GTK_RESPONSE_OK) return;
    if (a->save_pending) { g_source_remove(a->save_pending); a->save_pending = 0; }
    startest_cancel_for(a, s->id);
    seeing_cancel_for(a, s->id);
    ts_study_delete(s);
    ts_studies_remove(&a->studies, a->cur_study);
    if (!a->studies.n) {
        a->cur_study = -1;
        studies_new(a, TS_STUDY_SIM);   /* siempre hay al menos uno abierto */
        return;
    }
    if (a->cur_study >= a->studies.n) a->cur_study = a->studies.n - 1;
    studies_fill(a);
    studies_open(a, a->cur_study);
}

void studies_export_pdf(App *a)
{
    TsStudy *s = app_study(a);
    if (!s) return;
    if (s->kind == TS_STUDY_SIM && !a->sim.ok) return;
    if (s->kind == TS_STUDY_STARTEST && (!s->st.done || !a->fit.dex)) {
        app_status(a, _("Primero hay que analizar el star test."));
        return;
    }
    if (s->kind == TS_STUDY_SEEING && (!s->see.done || !a->see_plot.nv)) {
        app_status(a, _("Primero hay que analizar el video."));
        return;
    }
    app_sim_now(a);
    GtkWidget *d = gtk_file_chooser_dialog_new(_("Exportar el informe en PDF"), GTK_WINDOW(a->win),
                                               GTK_FILE_CHOOSER_ACTION_SAVE, GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                               GTK_STOCK_SAVE, GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(d), TRUE);
    /* el nombre del archivo: el del estudio, sin caracteres que molesten */
    char name[160];
    size_t k = 0;
    char dn[200];
    study_name(s, dn, sizeof dn);
    for (const char *p = dn; *p && k < sizeof name - 5; p++) {
        unsigned char c = (unsigned char)*p;
        name[k++] = (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' || c == '>' ||
                     c == '|' || c == '#' || c == '&') ? '-' : (char)c;
    }
    name[k] = 0;
    char *file = g_strdup_printf("%s.pdf", k ? name : "telescopium");
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(d), file);
    g_free(file);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
        int ok = 0;
        if (s->kind == TS_STUDY_SIM) ok = ts_report_simulation(f, s, &a->sim, &a->st.draw);
        else if (s->kind == TS_STUDY_STARTEST) ok = ts_report_startest(f, s, &a->fit, &a->sim, &a->st.draw);
        else if (s->kind == TS_STUDY_SYSTEM) ok = a->rt && a->rt->ok && ts_report_system(f, a->rt, s->notes);
        else ok = ts_report_seeing(f, s, &a->see_plot, &a->st.draw);
        if (ok) app_status(a, _("Informe guardado en %s"), f);
        else app_status(a, _("No se pudo escribir %s"), f);
        g_free(f);
    }
    gtk_widget_destroy(d);
}

/* ---------- el panel ---------- */

static void on_pick(GtkTreeSelection *sel, App *a)
{
    if (a->filling) return;
    GtkTreeModel *m;
    GtkTreeIter it;
    if (!gtk_tree_selection_get_selected(sel, &m, &it)) return;
    int i;
    gtk_tree_model_get(m, &it, SL_INDEX, &i, -1);
    if (i < 0 || i == a->cur_study) return;
    if (a->save_pending) { g_source_remove(a->save_pending); a->save_pending = 0; save_now(a); }
    studies_open(a, i);
}

static void on_activate(GtkTreeView *tv, GtkTreePath *p, GtkTreeViewColumn *c, App *a)
{
    (void)tv; (void)c;
    GtkTreeIter it;
    int i = -1;
    if (gtk_tree_model_get_iter(GTK_TREE_MODEL(a->study_store), &it, p))
        gtk_tree_model_get(GTK_TREE_MODEL(a->study_store), &it, SL_INDEX, &i, -1);
    if (i >= 0) studies_rename(a);
    else studies_new(a, -1 - i);    /* doble clic en un grupo: uno nuevo de ese tipo */
}

static gboolean on_list_key(GtkWidget *w, GdkEventKey *e, App *a)
{
    (void)w;
    if (e->keyval == GDK_Delete) { studies_delete(a); return TRUE; }
    if (e->keyval == GDK_F2) { studies_rename(a); return TRUE; }
    return FALSE;
}

/* El botón «Nuevo»: un menú con los tipos de estudio. */
static void on_new_item(GtkMenuItem *mi, App *a)
{
    studies_new(a, GPOINTER_TO_INT(g_object_get_data(G_OBJECT(mi), "kind")));
}

static void on_new_button(GtkWidget *b, App *a)
{
    GtkWidget *menu = gtk_menu_new();
    for (int k = 0; k < TS_STUDY_N; k++) {
        GtkWidget *mi = gtk_menu_item_new_with_label(_(TS_STUDY_NAMES[k]));
        g_object_set_data(G_OBJECT(mi), "kind", GINT_TO_POINTER(k));
        g_signal_connect(mi, "activate", G_CALLBACK(on_new_item), a);
        gtk_menu_shell_append(GTK_MENU_SHELL(menu), mi);
    }
    gtk_widget_show_all(menu);
    gtk_menu_attach_to_widget(GTK_MENU(menu), b, NULL);
    gtk_menu_popup(GTK_MENU(menu), NULL, NULL, NULL, NULL, 1, gtk_get_current_event_time());
}

static void on_rename(GtkWidget *w, App *a) { (void)w; studies_rename(a); }
static void on_delete(GtkWidget *w, App *a) { (void)w; studies_delete(a); }

GtkWidget *studies_panel_new(App *a)
{
    GtkWidget *box = gtk_vbox_new(FALSE, 2);
    a->study_store = gtk_tree_store_new(SL_N, GDK_TYPE_PIXBUF, G_TYPE_STRING, G_TYPE_INT);
    a->study_view = gtk_tree_view_new_with_model(GTK_TREE_MODEL(a->study_store));
    gtk_tree_view_set_headers_visible(GTK_TREE_VIEW(a->study_view), FALSE);
    gtk_tree_view_set_enable_search(GTK_TREE_VIEW(a->study_view), FALSE);
    GtkTreeViewColumn *col = gtk_tree_view_column_new();
    GtkCellRenderer *rp = gtk_cell_renderer_pixbuf_new(), *rt = gtk_cell_renderer_text_new();
    g_object_set(rp, "xpad", 2, "ypad", 2, NULL);
    g_object_set(rt, "ellipsize", PANGO_ELLIPSIZE_END, NULL);
    gtk_tree_view_column_pack_start(col, rp, FALSE);
    gtk_tree_view_column_pack_start(col, rt, TRUE);
    gtk_tree_view_column_add_attribute(col, rp, "pixbuf", SL_PIX);
    gtk_tree_view_column_add_attribute(col, rt, "markup", SL_TEXT);
    gtk_tree_view_append_column(GTK_TREE_VIEW(a->study_view), col);
    g_signal_connect(gtk_tree_view_get_selection(GTK_TREE_VIEW(a->study_view)), "changed", G_CALLBACK(on_pick), a);
    g_signal_connect(a->study_view, "row-activated", G_CALLBACK(on_activate), a);
    g_signal_connect(a->study_view, "key-press-event", G_CALLBACK(on_list_key), a);
    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_container_add(GTK_CONTAINER(sc), a->study_view);
    gtk_box_pack_start(GTK_BOX(box), sc, TRUE, TRUE, 0);
    GtkWidget *bb = gtk_hbox_new(TRUE, 2);
    struct { const char *label; void (*cb)(GtkWidget *, App *); } B[] = {
        { N_("_Nuevo ▾"), on_new_button }, { N_("_Renombrar…"), on_rename }, { N_("_Borrar…"), on_delete } };
    for (int i = 0; i < 3; i++) {
        GtkWidget *b = gtk_button_new_with_mnemonic(_(B[i].label));
        gtk_widget_set_can_focus(b, FALSE);
        g_signal_connect(b, "clicked", G_CALLBACK(B[i].cb), a);
        gtk_box_pack_start(GTK_BOX(bb), b, TRUE, TRUE, 0);
    }
    gtk_box_pack_start(GTK_BOX(box), bb, FALSE, FALSE, 2);
    return box;
}
