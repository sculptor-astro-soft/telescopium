/* Telescopium — diálogos: el instrumento, preferencias, teclas, acerca de.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "about.h"
#include "app.h"
#include "draw.h"
#include "version.h"
#include "i18n.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static GtkWidget *row(GtkWidget *t, int r, const char *label, GtkWidget *w)
{
    GtkWidget *l = gtk_label_new_with_mnemonic(label);
    gtk_misc_set_alignment(GTK_MISC(l), 0, 0.5);
    gtk_label_set_mnemonic_widget(GTK_LABEL(l), w);
    gtk_table_attach(GTK_TABLE(t), l, 0, 1, r, r + 1, GTK_FILL, GTK_FILL, 4, 3);
    gtk_table_attach(GTK_TABLE(t), w, 1, 2, r, r + 1, GTK_EXPAND | GTK_FILL, GTK_FILL, 4, 3);
    return w;
}

static GtkWidget *spin(double lo, double hi, double step, int digits, double v)
{
    GtkWidget *s = gtk_spin_button_new_with_range(lo, hi, step);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), digits);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(s), TRUE);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), v);
    return s;
}

/* ---------- el instrumento ---------- */

typedef struct {
    App *a;
    TsScope s;
    GtkWidget *name, *type, *aperture, *focal, *fr, *obs, *obs_mm, *vanes, *vane_mm, *vane_angle, *camera, *pixel, *scale;
    GtkWidget *mirrors, *reflect, *glass, *transmit, *light, *mcoat, *lcoat;
    GtkWidget *preview;
    int filling;
} ScopeDlg;

static void dlg_read(ScopeDlg *d)
{
    snprintf(d->s.name, sizeof d->s.name, "%s", gtk_entry_get_text(GTK_ENTRY(d->name)));
    d->s.type = gtk_combo_box_get_active(GTK_COMBO_BOX(d->type));
    d->s.aperture = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->aperture));
    d->s.focal = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->focal));
    d->s.obstruction = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->obs)) / 100;
    static const int V[] = { 0, 1, 2, 3, 4 };
    int vi = gtk_combo_box_get_active(GTK_COMBO_BOX(d->vanes));
    d->s.vanes = vi >= 0 && vi < 5 ? V[vi] : 0;
    d->s.vane_mm = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->vane_mm));
    d->s.vane_angle = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->vane_angle));
    snprintf(d->s.camera, sizeof d->s.camera, "%s", gtk_entry_get_text(GTK_ENTRY(d->camera)));
    d->s.pixel_um = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->pixel));
    d->s.mirrors = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(d->mirrors));
    d->s.reflect = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->reflect)) / 100;
    d->s.glass = gtk_spin_button_get_value_as_int(GTK_SPIN_BUTTON(d->glass));
    d->s.transmit = gtk_spin_button_get_value(GTK_SPIN_BUTTON(d->transmit)) / 100;
}

static void dlg_labels(ScopeDlg *d)
{
    char s[256];
    double N = d->s.aperture > 0 ? d->s.focal / d->s.aperture : 0;
    snprintf(s, sizeof s, _("f/%.2f   ·   λ/D = %.2f″ a 550 nm"), N, ts_lambda_d_arcsec(550, d->s.aperture));
    gtk_label_set_text(GTK_LABEL(d->fr), s);
    snprintf(s, sizeof s, _("%% del diámetro  (%.0f mm)"), d->s.obstruction * d->s.aperture);
    gtk_label_set_text(GTK_LABEL(d->obs_mm), s);
    if (d->s.pixel_um > 0) {
        double ps = ts_plate_scale(d->s.pixel_um, d->s.focal);
        snprintf(s, sizeof s, _("%.3f″/px; muestrea a Nyquist en 550 nm a f/%.1f o más"), ps,
                 ts_nyquist_fratio(d->s.pixel_um, 550));
    } else snprintf(s, sizeof s, _("sin cámara"));
    gtk_label_set_text(GTK_LABEL(d->scale), s);
    double T = pow(d->s.reflect, d->s.mirrors) * pow(d->s.transmit, d->s.glass);
    double cl = 1 - d->s.obstruction * d->s.obstruction;
    snprintf(s, sizeof s, _("llega el %.0f %% de la luz (%.0f %% con la obstrucción)"), 100 * T, 100 * T * cl);
    gtk_label_set_text(GTK_LABEL(d->light), s);
    gtk_widget_set_sensitive(d->reflect, d->s.mirrors > 0);
    gtk_widget_set_sensitive(d->mcoat, d->s.mirrors > 0);
    gtk_widget_set_sensitive(d->transmit, d->s.glass > 0);
    gtk_widget_set_sensitive(d->lcoat, d->s.glass > 0);
    gtk_widget_set_sensitive(d->vane_mm, d->s.vanes > 0);
    gtk_widget_set_sensitive(d->vane_angle, d->s.vanes > 0);
    gtk_widget_queue_draw(d->preview);
}

/* el tratamiento elegido en la lista sigue al valor (o queda «a mano») */
static void dlg_coats(ScopeDlg *d)
{
    d->filling++;
    int i = ts_coat_find(TS_MIRROR_COATS, TS_NMIRRCOAT, d->s.reflect);
    gtk_combo_box_set_active(GTK_COMBO_BOX(d->mcoat), i < 0 ? TS_NMIRRCOAT : i);
    i = ts_coat_find(TS_LENS_COATS, TS_NLENSCOAT, d->s.transmit);
    gtk_combo_box_set_active(GTK_COMBO_BOX(d->lcoat), i < 0 ? TS_NLENSCOAT : i);
    d->filling--;
}

static void on_dlg_changed(GtkWidget *w, ScopeDlg *d)
{
    (void)w;
    if (d->filling) return;
    dlg_read(d);
    dlg_coats(d);
    dlg_labels(d);
}

static void on_coat(GtkComboBox *c, ScopeDlg *d)
{
    if (d->filling) return;
    int i = gtk_combo_box_get_active(c);
    d->filling++;
    if (c == GTK_COMBO_BOX(d->mcoat) && i >= 0 && i < TS_NMIRRCOAT)
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->reflect), 100 * TS_MIRROR_COATS[i].value);
    if (c == GTK_COMBO_BOX(d->lcoat) && i >= 0 && i < TS_NLENSCOAT)
        gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->transmit), 100 * TS_LENS_COATS[i].value);
    d->filling--;
    dlg_read(d);
    dlg_labels(d);
}

static void dlg_fill_optics(ScopeDlg *d)
{
    d->filling++;
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->obs), 100 * d->s.obstruction);
    int vi = d->s.vanes < 0 ? 0 : d->s.vanes > 4 ? 4 : d->s.vanes;
    gtk_combo_box_set_active(GTK_COMBO_BOX(d->vanes), vi);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->vane_mm), d->s.vane_mm);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->vane_angle), d->s.vane_angle);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->mirrors), d->s.mirrors);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->reflect), 100 * d->s.reflect);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->glass), d->s.glass);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(d->transmit), 100 * d->s.transmit);
    d->filling--;
    dlg_coats(d);
}

static void on_dlg_type(GtkComboBox *c, ScopeDlg *d)
{
    if (d->filling) return;
    dlg_read(d);
    ts_scope_type_defaults(&d->s, gtk_combo_box_get_active(c));   /* el tipo propone la obstrucción, la araña, los espejos y los vidrios */
    dlg_fill_optics(d);
    dlg_labels(d);
}

static gboolean on_preview(GtkWidget *w, GdkEventExpose *e, ScopeDlg *d)
{
    (void)e;
    GtkAllocation al;
    gtk_widget_get_allocation(w, &al);
    cairo_t *cr = gdk_cairo_create(gtk_widget_get_window(w));
    double r = fmin(al.width, al.height) / 2 - 6;
    draw_pupil(cr, al.width / 2.0, al.height / 2.0, r, &d->s, d->a->st.draw.night);
    cairo_destroy(cr);
    return TRUE;
}

int ts_scope_dialog(App *a, TsScope *s, const char *title)
{
    ScopeDlg D = { .a = a, .s = *s }, *d = &D;
    GtkWidget *dlg = gtk_dialog_new_with_buttons(title, GTK_WINDOW(a->win), GTK_DIALOG_MODAL, GTK_STOCK_CANCEL,
                                                 GTK_RESPONSE_CANCEL, GTK_STOCK_SAVE, GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget *hb = gtk_hbox_new(FALSE, 8);
    gtk_container_set_border_width(GTK_CONTAINER(hb), 8);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), hb, TRUE, TRUE, 0);
    GtkWidget *t = gtk_table_new(16, 2, FALSE);
    gtk_box_pack_start(GTK_BOX(hb), t, TRUE, TRUE, 0);
    int r = 0;
    d->name = row(t, r++, _("_Nombre:"), gtk_entry_new());
    gtk_entry_set_text(GTK_ENTRY(d->name), s->name);
    gtk_entry_set_activates_default(GTK_ENTRY(d->name), TRUE);
    d->type = gtk_combo_box_new_text();
    for (int i = 0; i < TS_NTYPES; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(d->type), _(TS_TYPE_NAMES[i]));
    gtk_combo_box_set_active(GTK_COMBO_BOX(d->type), s->type);
    row(t, r++, _("_Tipo:"), d->type);
    d->aperture = row(t, r++, _("_Abertura (mm):"), spin(10, 2000, 1, 1, s->aperture));
    d->focal = row(t, r++, _("_Focal (mm):"), spin(50, 40000, 10, 0, s->focal));
    d->fr = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(d->fr), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), d->fr, 1, 2, r, r + 1, GTK_FILL, GTK_FILL, 4, 0);
    r++;
    GtkWidget *ob = gtk_hbox_new(FALSE, 4);
    d->obs = spin(0, 90, 1, 1, 100 * s->obstruction);
    d->obs_mm = gtk_label_new("");
    gtk_box_pack_start(GTK_BOX(ob), d->obs, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(ob), d->obs_mm, FALSE, FALSE, 0);
    row(t, r++, _("Obstrucción central:"), ob);
    d->vanes = gtk_combo_box_new_text();
    static const char *VN[] = { N_("sin araña"), N_("1 brazo"), N_("2 brazos (una barra)"), N_("3 brazos"), N_("4 brazos") };
    for (int i = 0; i < 5; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(d->vanes), _(VN[i]));
    row(t, r++, _("A_raña:"), d->vanes);
    d->vane_mm = row(t, r++, _("_Grosor de los brazos (mm):"), spin(0, 20, 0.1, 1, s->vane_mm));
    d->vane_angle = row(t, r++, _("Á_ngulo (grados):"), spin(-180, 180, 5, 0, s->vane_angle));
    GtkWidget *mb = gtk_hbox_new(FALSE, 4);
    d->mirrors = spin(0, 6, 1, 0, s->mirrors);
    d->reflect = spin(50, 100, 0.1, 1, 100 * s->reflect);
    d->mcoat = gtk_combo_box_new_text();
    for (int i = 0; i < TS_NMIRRCOAT; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(d->mcoat), _(TS_MIRROR_COATS[i].name));
    gtk_combo_box_append_text(GTK_COMBO_BOX(d->mcoat), _("a mano"));
    gtk_box_pack_start(GTK_BOX(mb), d->mirrors, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(mb), d->mcoat, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(mb), d->reflect, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(mb), gtk_label_new("%"), FALSE, FALSE, 0);
    row(t, r++, _("_Espejos:"), mb);
    GtkWidget *gb = gtk_hbox_new(FALSE, 4);
    d->glass = spin(0, 16, 1, 0, s->glass);
    d->transmit = spin(80, 100, 0.1, 1, 100 * s->transmit);
    d->lcoat = gtk_combo_box_new_text();
    for (int i = 0; i < TS_NLENSCOAT; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(d->lcoat), _(TS_LENS_COATS[i].name));
    gtk_combo_box_append_text(GTK_COMBO_BOX(d->lcoat), _("a mano"));
    gtk_box_pack_start(GTK_BOX(gb), d->glass, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(gb), d->lcoat, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(gb), d->transmit, FALSE, FALSE, 0);
    /* xgettext:no-c-format */
    gtk_box_pack_start(GTK_BOX(gb), gtk_label_new(_("% c/u")), FALSE, FALSE, 0);
    row(t, r++, _("Superficies de _vidrio:"), gb);
    d->light = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(d->light), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), d->light, 1, 2, r, r + 1, GTK_FILL, GTK_FILL, 4, 0);
    r++;
    d->camera = row(t, r++, _("_Cámara:"), gtk_entry_new());
    gtk_entry_set_text(GTK_ENTRY(d->camera), s->camera);
    d->pixel = row(t, r++, _("_Píxel (µm, 0 sin cámara):"), spin(0, 30, 0.01, 2, s->pixel_um));
    d->scale = gtk_label_new("");
    gtk_misc_set_alignment(GTK_MISC(d->scale), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), d->scale, 1, 2, r, r + 1, GTK_FILL, GTK_FILL, 4, 0);
    r++;
    GtkWidget *note = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(note), _("<small>El nombre, la abertura y la focal se guardan también en el perfil "
                                            "compartido de Sculptor Astro Soft; lo demás, solo en Telescopium.</small>"));
    gtk_label_set_line_wrap(GTK_LABEL(note), TRUE);
    gtk_widget_set_size_request(note, 380, -1);
    gtk_table_attach(GTK_TABLE(t), note, 0, 2, r, r + 1, GTK_FILL, GTK_FILL, 4, 8);
    d->preview = gtk_drawing_area_new();
    gtk_widget_set_size_request(d->preview, 170, 170);
    g_signal_connect(d->preview, "expose-event", G_CALLBACK(on_preview), d);
    GtkWidget *pv = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(pv), d->preview, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), pv, FALSE, FALSE, 0);
    dlg_fill_optics(d);
    g_signal_connect(d->type, "changed", G_CALLBACK(on_dlg_type), d);
    GtkWidget *W[] = { d->aperture, d->focal, d->obs, d->vane_mm, d->vane_angle, d->pixel, d->mirrors, d->reflect, d->glass, d->transmit };
    for (size_t i = 0; i < G_N_ELEMENTS(W); i++) g_signal_connect(W[i], "value-changed", G_CALLBACK(on_dlg_changed), d);
    g_signal_connect(d->vanes, "changed", G_CALLBACK(on_dlg_changed), d);
    g_signal_connect(d->mcoat, "changed", G_CALLBACK(on_coat), d);
    g_signal_connect(d->lcoat, "changed", G_CALLBACK(on_coat), d);
    g_signal_connect(d->name, "changed", G_CALLBACK(on_dlg_changed), d);
    g_signal_connect(d->camera, "changed", G_CALLBACK(on_dlg_changed), d);
    dlg_read(d);
    dlg_labels(d);
    gtk_widget_show_all(dlg);
    int ok = 0;
    while (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        dlg_read(d);
        if (!d->s.name[0]) { gtk_widget_grab_focus(d->name); continue; }
        if (d->s.focal <= d->s.aperture) { gtk_widget_grab_focus(d->focal); continue; }
        *s = d->s;
        ok = 1;
        break;
    }
    gtk_widget_destroy(dlg);
    return ok;
}

/* ---------- el nombre y las notas de un estudio ---------- */

int ts_study_dialog(App *a, TsStudy *s)
{
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Estudio"), GTK_WINDOW(a->win), GTK_DIALOG_MODAL, GTK_STOCK_CANCEL,
                                                 GTK_RESPONSE_CANCEL, GTK_STOCK_OK, GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    gtk_window_set_default_size(GTK_WINDOW(dlg), 480, 320);
    GtkWidget *t = gtk_table_new(4, 2, FALSE);
    gtk_container_set_border_width(GTK_CONTAINER(t), 8);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), t, TRUE, TRUE, 0);
    GtkWidget *name = row(t, 0, _("_Nombre:"), gtk_entry_new());
    gtk_entry_set_text(GTK_ENTRY(name), s->name);
    gtk_entry_set_activates_default(GTK_ENTRY(name), TRUE);
    char info[300];
    snprintf(info, sizeof info, _("%s, creado el %s"), _(TS_STUDY_NAMES[s->kind]), s->created);
    GtkWidget *il = gtk_label_new(info);
    gtk_misc_set_alignment(GTK_MISC(il), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), il, 1, 2, 1, 2, GTK_FILL, GTK_FILL, 4, 2);
    GtkWidget *nl = gtk_label_new_with_mnemonic(_("No_tas:"));
    gtk_misc_set_alignment(GTK_MISC(nl), 0, 0);
    gtk_table_attach(GTK_TABLE(t), nl, 0, 1, 2, 3, GTK_FILL, GTK_FILL, 4, 3);
    GtkWidget *tv = gtk_text_view_new();
    gtk_text_view_set_wrap_mode(GTK_TEXT_VIEW(tv), GTK_WRAP_WORD);
    gtk_text_buffer_set_text(gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv)), s->notes, -1);
    gtk_label_set_mnemonic_widget(GTK_LABEL(nl), tv);
    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_set_shadow_type(GTK_SCROLLED_WINDOW(sc), GTK_SHADOW_IN);
    gtk_container_add(GTK_CONTAINER(sc), tv);
    gtk_table_attach(GTK_TABLE(t), sc, 1, 2, 2, 3, GTK_EXPAND | GTK_FILL, GTK_EXPAND | GTK_FILL, 4, 3);
    GtkWidget *hint = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(hint), _("<small>Las notas salen al final del informe en PDF.</small>"));
    gtk_misc_set_alignment(GTK_MISC(hint), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), hint, 1, 2, 3, 4, GTK_FILL, GTK_FILL, 4, 2);
    gtk_widget_show_all(dlg);
    int ok = gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK;
    if (ok) {
        snprintf(s->name, sizeof s->name, "%s", gtk_entry_get_text(GTK_ENTRY(name)));
        GtkTextBuffer *b = gtk_text_view_get_buffer(GTK_TEXT_VIEW(tv));
        GtkTextIter i0, i1;
        gtk_text_buffer_get_bounds(b, &i0, &i1);
        char *txt = gtk_text_buffer_get_text(b, &i0, &i1, FALSE);
        snprintf(s->notes, sizeof s->notes, "%s", txt);
        g_free(txt);
    }
    gtk_widget_destroy(dlg);
    return ok;
}

/* ---------- preferencias, teclas, acerca de ---------- */

void ts_prefs_dialog(App *a)
{
    Settings *s = &a->st;
    GtkWidget *dlg = gtk_dialog_new_with_buttons(_("Preferencias"), GTK_WINDOW(a->win), GTK_DIALOG_MODAL,
                                                 GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_OK, GTK_RESPONSE_OK, NULL);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_OK);
    GtkWidget *t = gtk_table_new(4, 2, FALSE);
    gtk_container_set_border_width(GTK_CONTAINER(t), 10);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), t, TRUE, TRUE, 0);
    int r = 0;
    GtkWidget *spl = row(t, r++, "", gtk_check_button_new_with_mnemonic(_("Mostrar la _presentación al iniciar")));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(spl), s->splash);
    GtkWidget *thm = row(t, r++, "", gtk_check_button_new_with_mnemonic(_("Tema «Clásico _Unix» (Motif / NeXT)")));
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(thm), s->classic_theme);
    GtkWidget *lang = row(t, r++, _("_Idioma:"), i18n_combo_new());
    GtkWidget *hint = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(hint), _("<small>El idioma es el mismo para todas las apps de Sculptor Astro Soft.</small>"));
    gtk_misc_set_alignment(GTK_MISC(hint), 0, 0.5);
    gtk_table_attach(GTK_TABLE(t), hint, 0, 2, r, r + 1, GTK_FILL, GTK_FILL, 4, 6);
    gtk_widget_show_all(dlg);
    if (gtk_dialog_run(GTK_DIALOG(dlg)) == GTK_RESPONSE_OK) {
        s->splash = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(spl));
        int theme = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(thm));
        int changed = theme != s->classic_theme;
        s->classic_theme = theme;
        settings_save(s);
        if (changed) app_apply_theme(a);
        if (i18n_combo_apply(lang)) i18n_restart_notice(GTK_WINDOW(dlg));
    }
    gtk_widget_destroy(dlg);
}

void ts_keys_dialog(App *a)
{
    static const char *K[][2] = {
        { "1 … 5", N_("en foco, star test, frente de onda, MTF, energía encerrada") },
        { "6  7", N_("el ajuste del star test; Ronchi y Foucault") },
        { "T", N_("otro cuadro de turbulencia (con seeing, un cuadro instantáneo)") },
        { "[  ]", N_("menos o más desenfoque en el star test") },
        { "+  −", N_("acercar o alejar la imagen en foco (también la rueda del ratón)") },
        { "S", N_("brillo: lineal, gamma o logarítmico") },
        { "I", N_("el frente de onda como interferograma") },
        { "Z", N_("perfecto: todas las aberraciones a cero") },
        { "Ctrl+N", N_("simulación nueva") },
        { "F2", N_("nombre y notas del estudio") },
        { "Ctrl+P", N_("exportar el informe en PDF") },
        { "N  E  C", N_("instrumento nuevo, editar el instrumento, sus características") },
        { N_("V / F12"), N_("visión nocturna") },
        { N_("P / F11"), N_("pantalla completa") },
        { N_("Esc"), N_("salir de la pantalla completa o de un campo") },
        { "Ctrl+S", N_("guardar la vista en PNG") },
        { "F1", N_("esta lista") }, { "Ctrl+Q", N_("salir") },
    };
    GString *s = g_string_new("");
    for (size_t i = 0; i < sizeof K / sizeof *K; i++)
        g_string_append_printf(s, "<tt><b>%-10s</b></tt> %s\n", _(K[i][0]), _(K[i][1]));
    g_string_append(s, _("\nLas teclas de una letra no actúan mientras se escribe en un campo."));
    GtkWidget *d = gtk_message_dialog_new(GTK_WINDOW(a->win), GTK_DIALOG_MODAL, GTK_MESSAGE_INFO, GTK_BUTTONS_CLOSE, NULL);
    gtk_window_set_title(GTK_WINDOW(d), _("Teclas"));
    gtk_message_dialog_set_markup(GTK_MESSAGE_DIALOG(d), s->str);
    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
    g_string_free(s, TRUE);
}

/* La guía de uso: docs/ayuda/<idioma>.txt, metida en el programa por tools/make_help.sh. */
#include "help_text.h"
void ts_help_dialog(App *a) { help_show(GTK_WINDOW(a->win), HELP_DOCS); }

void ts_about_dialog(App *a)
{
    const AboutText t = { "telescopium", "Telescopium", TS_VERSION,
        "Telescope optics simulation, star test, diffraction and atmospheric seeing",
        _("Óptica del telescopio y seeing: análisis del star test, simulación óptica y medición del seeing, "
                 "para cualquier telescopio. La hermana de escritorio de Star Test Analyzer y Seeing Analyzer.\n"
                 "\n"
                 "La imagen de la estrella se calcula por difracción de Fraunhofer (FFT de la pupila), con los "
                 "polinomios de Zernike normalizados de Noll.") };
    about_show(GTK_WINDOW(a->win), &t, NULL, NULL, NULL);
}
