/* Telescopium — los controles del simulador además de las aberraciones de Zernike: los errores de la superficie
 * (zona, rugosidad, corrientes del tubo), la luz y el objetivo trazado, la atmósfera, la estrella doble y la red de
 * Ronchi. Como en Aberrator de Cor Berrevoets.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "app.h"
#include "i18n.h"
#include "../core/chroma.h"
#include "../core/glass.h"
#include "../core/turb.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

#define CONNECT(w, sig, cb) g_signal_connect(w, sig, G_CALLBACK(cb), a)

static void spin_set(GtkWidget *w, double v) { gtk_spin_button_set_value(GTK_SPIN_BUTTON(w), v); }
static double spin_get(GtkWidget *w) { return gtk_spin_button_get_value(GTK_SPIN_BUTTON(w)); }

static GtkWidget *spin(double lo, double hi, double step, int digits)
{
    GtkWidget *s = gtk_spin_button_new_with_range(lo, hi, step);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), digits);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(s), TRUE);
    gtk_entry_set_width_chars(GTK_ENTRY(s), 5);
    return s;
}

static GtkWidget *lab(const char *t)
{
    GtkWidget *l = gtk_label_new(t);
    gtk_misc_set_alignment(GTK_MISC(l), 0, 0.5);
    return l;
}

static GtkWidget *note(void)
{
    GtkWidget *l = gtk_label_new(NULL);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_widget_set_size_request(l, 300, -1);
    gtk_misc_set_alignment(GTK_MISC(l), 0, 0.5);
    return l;
}

static GtkWidget *frame(const char *title, GtkWidget *child)
{
    GtkWidget *f = gtk_frame_new(title);
    gtk_container_set_border_width(GTK_CONTAINER(child), 6);
    gtk_container_add(GTK_CONTAINER(f), child);
    return f;
}

static GtkWidget *row(GtkWidget *w1, ...)
{
    GtkWidget *hb = gtk_hbox_new(FALSE, 4);
    va_list ap;
    va_start(ap, w1);
    for (GtkWidget *w = w1; w; w = va_arg(ap, GtkWidget *)) gtk_box_pack_start(GTK_BOX(hb), w, FALSE, FALSE, 0);
    va_end(ap);
    return hb;
}

#define ATT(t, w, c0, c1, r) gtk_table_attach(GTK_TABLE(t), w, c0, c1, r, r + 1, GTK_FILL, GTK_FILL, 0, 1)

static int refractor(const App *a) { return a->sim.scope.type == TS_ACHRO || a->sim.scope.type == TS_APO; }

static void sensitivity(App *a)
{
    const TsCond *c = &a->st.cond;
    gtk_widget_set_sensitive(a->sx_glass1, c->design && refractor(a));
    gtk_widget_set_sensitive(a->sx_glass2, c->design && refractor(a));
    int atm = c->seeing > 0;
    gtk_widget_set_sensitive(a->sx_exp, atm);
    gtk_widget_set_sensitive(a->sx_frame, atm && c->exposure == TS_EXP_SHORT);
    int dbl = c->object == TS_OBJ_DOUBLE;
    gtk_widget_set_sensitive(a->sx_sep, dbl);
    gtk_widget_set_sensitive(a->sx_dmag, dbl);
    gtk_widget_set_sensitive(a->sx_pa, dbl);
    const TsAberr *b = &a->st.ab;
    gtk_widget_set_sensitive(a->sx_zone_r, b->zone_h != 0);
    gtk_widget_set_sensitive(a->sx_zone_w, b->zone_h != 0);
    gtk_widget_set_sensitive(a->sx_rough_scale, b->rough_rms > 0);
    gtk_widget_set_sensitive(a->sx_rough_seed, b->rough_rms > 0);
    gtk_widget_set_sensitive(a->sx_tube_angle, b->tube_pv != 0);
}

void simextra_to_ui(App *a)
{
    a->filling++;
    const TsAberr *b = &a->st.ab;
    spin_set(a->sx_zone_h, b->zone_h);
    spin_set(a->sx_zone_r, b->zone_r);
    spin_set(a->sx_zone_w, b->zone_w);
    spin_set(a->sx_rough, b->rough_rms);
    spin_set(a->sx_rough_scale, b->rough_scale);
    spin_set(a->sx_rough_seed, b->rough_seed);
    spin_set(a->sx_tube, b->tube_pv);
    spin_set(a->sx_tube_angle, b->tube_angle);
    const TsCond *c = &a->st.cond;
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->sx_light), c->spectrum);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(a->sx_design), c->design);
    gtk_entry_set_text(GTK_ENTRY(a->sx_glass1), c->glass1);
    gtk_entry_set_text(GTK_ENTRY(a->sx_glass2), c->glass2);
    spin_set(a->sx_seeing, c->seeing);
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->sx_exp), c->exposure);
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->sx_obj), c->object);
    spin_set(a->sx_sep, c->sep);
    spin_set(a->sx_dmag, c->dmag);
    spin_set(a->sx_pa, c->pa);
    spin_set(a->sx_ronchi_lp, a->st.draw.ronchi_lpmm);
    spin_set(a->sx_ronchi_bands, a->st.draw.ronchi_bands);
    a->filling--;
    sensitivity(a);
}

static void on_surface(GtkWidget *w, App *a)
{
    (void)w;
    if (a->filling) return;
    TsAberr *b = &a->st.ab;
    b->zone_h = spin_get(a->sx_zone_h);
    b->zone_r = spin_get(a->sx_zone_r);
    b->zone_w = spin_get(a->sx_zone_w);
    b->rough_rms = spin_get(a->sx_rough);
    b->rough_scale = spin_get(a->sx_rough_scale);
    b->rough_seed = (int)spin_get(a->sx_rough_seed);
    b->tube_pv = spin_get(a->sx_tube);
    b->tube_angle = spin_get(a->sx_tube_angle);
    sensitivity(a);
    app_schedule_sim(a);
}

static void on_cond(GtkWidget *w, App *a)
{
    (void)w;
    if (a->filling) return;
    TsCond *c = &a->st.cond;
    c->spectrum = gtk_combo_box_get_active(GTK_COMBO_BOX(a->sx_light));
    if (c->spectrum < 0) c->spectrum = 0;
    c->design = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(a->sx_design));
    snprintf(c->glass1, sizeof c->glass1, "%s", gtk_entry_get_text(GTK_ENTRY(a->sx_glass1)));
    snprintf(c->glass2, sizeof c->glass2, "%s", gtk_entry_get_text(GTK_ENTRY(a->sx_glass2)));
    c->seeing = spin_get(a->sx_seeing);
    c->exposure = gtk_combo_box_get_active(GTK_COMBO_BOX(a->sx_exp));
    if (c->exposure < 0) c->exposure = 0;
    c->object = gtk_combo_box_get_active(GTK_COMBO_BOX(a->sx_obj));
    if (c->object < 0) c->object = 0;
    c->sep = spin_get(a->sx_sep);
    c->dmag = spin_get(a->sx_dmag);
    c->pa = spin_get(a->sx_pa);
    sensitivity(a);
    app_schedule_sim(a);
}

/* los vidrios: se aplican al salir del campo o con Intro, no a cada letra */
static gboolean on_glass_out(GtkWidget *w, GdkEvent *e, App *a)
{
    (void)e;
    on_cond(w, a);
    return FALSE;
}

static void on_frame(GtkWidget *w, App *a)
{
    (void)w;
    a->st.cond.seed = a->st.cond.seed % 100000 + 1;
    app_schedule_sim(a);
    app_status(a, _("Otro cuadro instantáneo de la turbulencia (n.º %d)."), a->st.cond.seed);
}

static void on_ronchi(GtkWidget *w, App *a)
{
    (void)w;
    if (a->filling) return;
    a->st.draw.ronchi_lpmm = spin_get(a->sx_ronchi_lp);
    a->st.draw.ronchi_bands = spin_get(a->sx_ronchi_bands);
    app_redraw(a);
}

static GtkWidget *glass_entry(void)
{
    GtkWidget *e = gtk_entry_new();
    gtk_entry_set_width_chars(GTK_ENTRY(e), 9);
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

void simextra_after_sim(App *a)
{
    const Sim *s = &a->sim;
    char b[400];
    /* el objetivo */
    if (!s->cond.design) {
        snprintf(b, sizeof b, "<small>%s</small>",
                 _("El objetivo ideal: solo las aberraciones de arriba. Trazado, suma el color y la esférica de diseño del "
                   "tipo de telescopio en cada longitud de onda."));
    } else if (s->design.ok) {
        if (refractor(a)) snprintf(b, sizeof b, _("<small>%s: espectro secundario %.2f mm (F/%.0f).</small>"), s->design.name,
                                   s->design.sec_spectrum, s->design.sec_spectrum > 0 ? s->scope.focal / s->design.sec_spectrum : 0);
        else snprintf(b, sizeof b, _("<small>%s, armado para %.0f mm f/%.1f.</small>"), s->design.name, s->scope.aperture,
                      sim_fratio(s));
    } else snprintf(b, sizeof b, _("<small>No se pudo armar el objetivo: %s.</small>"), s->design_err[0] ? s->design_err : "?");
    gtk_label_set_markup(GTK_LABEL(a->sx_design_note), b);
    /* la atmósfera */
    if (s->r0_mm > 0)
        snprintf(b, sizeof b, _("<small>r0 %.0f mm a 500 nm · D/r0 %.1f · seeing %.2f″ a %.0f nm (%.1f λ/D)</small>"), s->r0_mm,
                 s->scope.aperture / s->r0_mm, ts_seeing_at(s->cond.seeing, s->lambda_nm), s->lambda_nm,
                 ts_seeing_at(s->cond.seeing, s->lambda_nm) / (sim_lambda_d(s) > 0 ? sim_lambda_d(s) : 1));
    else snprintf(b, sizeof b, "<small>%s</small>", _("Sin atmósfera: el telescopio solo."));
    gtk_label_set_markup(GTK_LABEL(a->sx_atm_note), b);
    /* la doble */
    double ld = sim_lambda_d(s);
    if (s->cond.object == TS_OBJ_DOUBLE) {
        double dip = sim_double_dip(s);
        char d[96];
        if (dip > 0.005) snprintf(d, sizeof d, _("caída entre las dos %.0f %%"), dip * 100);
        else snprintf(d, sizeof d, "%s", _("no se separan"));
        snprintf(b, sizeof b, _("<small>%s · Rayleigh %.2f″, Dawes %.2f″, Sparrow %.2f″</small>"), d, 1.22 * ld,
                 s->scope.aperture > 0 ? 116 / s->scope.aperture : 0, 0.947 * ld);
    } else snprintf(b, sizeof b, _("<small>Rayleigh %.2f″, Dawes %.2f″, Sparrow %.2f″</small>"), 1.22 * ld,
                    s->scope.aperture > 0 ? 116 / s->scope.aperture : 0, 0.947 * ld);
    gtk_label_set_markup(GTK_LABEL(a->sx_obj_note), b);
    sensitivity(a);
}

GtkWidget *simextra_frames(App *a)
{
    GtkWidget *box = gtk_vbox_new(FALSE, 6);

    /* Superficie y tubo */
    GtkWidget *t = gtk_table_new(4, 2, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(t), 4);
    a->sx_zone_h = spin(-2, 2, 0.01, 3);
    a->sx_zone_r = spin(0.1, 0.98, 0.01, 2);
    a->sx_zone_w = spin(0.01, 0.4, 0.01, 2);
    gtk_widget_set_tooltip_text(a->sx_zone_h, _("Un anillo levantado (+) o hundido (−), en ondas P-V del frente de onda (en un "
                                                "espejo, el doble del error de la superficie)"));
    gtk_widget_set_tooltip_text(a->sx_zone_r, _("Dónde está el anillo, en fracción del radio"));
    gtk_widget_set_tooltip_text(a->sx_zone_w, _("Su medio ancho, en fracción del radio"));
    ATT(t, lab(_("Zona")), 0, 1, 0);
    ATT(t, row(a->sx_zone_h, lab(_("en")), a->sx_zone_r, lab(_("ancho")), a->sx_zone_w, NULL), 1, 2, 0);
    a->sx_rough = spin(0, 0.5, 0.005, 3);
    a->sx_rough_scale = spin(0.02, 0.5, 0.01, 2);
    a->sx_rough_seed = spin(1, 999, 1, 0);
    gtk_widget_set_tooltip_text(a->sx_rough, _("Un relieve al azar, en ondas RMS del frente de onda (pulido irregular, "
                                               "«piel de naranja», aire turbulento dentro del tubo)"));
    gtk_widget_set_tooltip_text(a->sx_rough_scale, _("El tamaño de las ondulaciones, en fracción del diámetro"));
    gtk_widget_set_tooltip_text(a->sx_rough_seed, _("Otro relieve con la misma rugosidad"));
    ATT(t, lab(_("Rugosidad")), 0, 1, 1);
    ATT(t, row(a->sx_rough, lab(_("tamaño")), a->sx_rough_scale, lab(_("n.º")), a->sx_rough_seed, NULL), 1, 2, 1);
    a->sx_tube = spin(-2, 2, 0.01, 3);
    a->sx_tube_angle = spin(-180, 180, 15, 0);
    gtk_widget_set_tooltip_text(a->sx_tube, _("Aire tibio contra una pared del tubo (un telescopio que no se aclimató): ondas "
                                              "P-V del frente de onda"));
    gtk_widget_set_tooltip_text(a->sx_tube_angle, _("De qué lado, en grados (90: arriba)"));
    ATT(t, lab(_("Corrientes del tubo")), 0, 1, 2);
    ATT(t, row(a->sx_tube, lab(_("del lado de")), a->sx_tube_angle, lab("°"), NULL), 1, 2, 2);
    GtkWidget *n = lab(NULL);
    gtk_label_set_markup(GTK_LABEL(n), _("<small>En ondas del frente de onda: zona y tubo P-V, rugosidad RMS.</small>"));
    ATT(t, n, 0, 2, 3);
    CONNECT(a->sx_zone_h, "value-changed", on_surface);
    CONNECT(a->sx_zone_r, "value-changed", on_surface);
    CONNECT(a->sx_zone_w, "value-changed", on_surface);
    CONNECT(a->sx_rough, "value-changed", on_surface);
    CONNECT(a->sx_rough_scale, "value-changed", on_surface);
    CONNECT(a->sx_rough_seed, "value-changed", on_surface);
    CONNECT(a->sx_tube, "value-changed", on_surface);
    CONNECT(a->sx_tube_angle, "value-changed", on_surface);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Superficie y tubo"), t), FALSE, FALSE, 0);

    /* Luz y objetivo */
    t = gtk_table_new(4, 2, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(t), 4);
    a->sx_light = gtk_combo_box_new_text();
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sx_light), _("Una sola longitud de onda"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sx_light), _("Blanca, como la ve el ojo"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sx_light), _("Blanca, con una cámara color"));
    gtk_widget_set_tooltip_text(a->sx_light, _("Blanca: nueve longitudes de onda de 420 a 660 nm, sumadas con la sensibilidad "
                                               "del ojo (CIE 1931) o de un sensor color con filtro IR; la imagen sale en "
                                               "color y el Strehl es el policromático"));
    ATT(t, lab(_("Luz")), 0, 1, 0);
    ATT(t, a->sx_light, 1, 2, 0);
    a->sx_design = gtk_check_button_new_with_mnemonic(_("Objetivo _trazado con rayos (su color y su esférica)"));
    gtk_widget_set_tooltip_text(a->sx_design, _("El objetivo del tipo de telescopio, armado y corregido para esta abertura y "
                                                "esta focal con el trazado de rayos (el mismo de los sistemas ópticos): un "
                                                "acromático trae su espectro secundario; un Schmidt-Cassegrain o un "
                                                "Maksutov, el color de su corrector"));
    ATT(t, a->sx_design, 0, 2, 1);
    a->sx_glass1 = glass_entry();
    a->sx_glass2 = glass_entry();
    gtk_widget_set_tooltip_text(a->sx_glass1, _("Vacío: N-BK7 (S-FPL53 en el apocromático)"));
    gtk_widget_set_tooltip_text(a->sx_glass2, _("Vacío: F2 (S-BSM2 en el apocromático)"));
    ATT(t, lab(_("Vidrios")), 0, 1, 2);
    ATT(t, row(a->sx_glass1, a->sx_glass2, NULL), 1, 2, 2);
    a->sx_design_note = note();
    ATT(t, a->sx_design_note, 0, 2, 3);
    CONNECT(a->sx_light, "changed", on_cond);
    CONNECT(a->sx_design, "toggled", on_cond);
    CONNECT(a->sx_glass1, "activate", on_cond);
    CONNECT(a->sx_glass2, "activate", on_cond);
    g_signal_connect(a->sx_glass1, "focus-out-event", G_CALLBACK(on_glass_out), a);
    g_signal_connect(a->sx_glass2, "focus-out-event", G_CALLBACK(on_glass_out), a);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Luz y objetivo"), t), FALSE, FALSE, 0);

    /* Atmósfera */
    t = gtk_table_new(3, 2, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(t), 4);
    a->sx_seeing = spin(0, 8, 0.1, 1);
    gtk_widget_set_tooltip_text(a->sx_seeing, _("La FWHM de una exposición larga a 500 nm, en segundos de arco; 0: sin "
                                                "atmósfera"));
    ATT(t, lab(_("Seeing")), 0, 1, 0);
    ATT(t, row(a->sx_seeing, lab(_("″ a 500 nm (0: sin atmósfera)")), NULL), 1, 2, 0);
    a->sx_exp = gtk_combo_box_new_text();
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sx_exp), _("Un cuadro instantáneo"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sx_exp), _("Exposición larga"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sx_exp), _("Larga recentrada (apilado)"));
    gtk_widget_set_tooltip_text(a->sx_exp, _("Instantáneo: una pantalla de Kolmogorov congelada (lo que se ve en un cuadro "
                                             "corto, sin el temblor). Larga: el promedio, con el temblor. Recentrada: cada "
                                             "cuadro centrado antes de sumar, como un apilado planetario"));
    ATT(t, lab(_("Exposición")), 0, 1, 1);
    a->sx_frame = gtk_button_new_with_mnemonic(_("Otro _cuadro"));
    gtk_widget_set_tooltip_text(a->sx_frame, _("Otra pantalla de turbulencia con el mismo seeing (T)"));
    ATT(t, row(a->sx_exp, a->sx_frame, NULL), 1, 2, 1);
    a->sx_atm_note = note();
    ATT(t, a->sx_atm_note, 0, 2, 2);
    CONNECT(a->sx_seeing, "value-changed", on_cond);
    CONNECT(a->sx_exp, "changed", on_cond);
    CONNECT(a->sx_frame, "clicked", on_frame);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Atmósfera"), t), FALSE, FALSE, 0);

    /* Objeto */
    t = gtk_table_new(3, 2, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(t), 4);
    a->sx_obj = gtk_combo_box_new_text();
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sx_obj), _("Una estrella"));
    gtk_combo_box_append_text(GTK_COMBO_BOX(a->sx_obj), _("Una estrella doble"));
    ATT(t, lab(_("Objeto")), 0, 1, 0);
    ATT(t, a->sx_obj, 1, 2, 0);
    a->sx_sep = spin(0.05, 60, 0.05, 2);
    a->sx_dmag = spin(0, 8, 0.1, 1);
    a->sx_pa = spin(0, 360, 5, 0);
    gtk_widget_set_tooltip_text(a->sx_sep, _("Separación, en segundos de arco"));
    gtk_widget_set_tooltip_text(a->sx_dmag, _("Diferencia de magnitud: cuánto más débil es la compañera"));
    gtk_widget_set_tooltip_text(a->sx_pa, _("Ángulo de posición: del norte hacia el este (norte arriba, este a la izquierda)"));
    ATT(t, lab(_("Separación")), 0, 1, 1);
    ATT(t, row(a->sx_sep, lab("″  Δm"), a->sx_dmag, lab(_("AP")), a->sx_pa, lab("°"), NULL), 1, 2, 1);
    a->sx_obj_note = note();
    ATT(t, a->sx_obj_note, 0, 2, 2);
    CONNECT(a->sx_obj, "changed", on_cond);
    CONNECT(a->sx_sep, "value-changed", on_cond);
    CONNECT(a->sx_dmag, "value-changed", on_cond);
    CONNECT(a->sx_pa, "value-changed", on_cond);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Objeto"), t), FALSE, FALSE, 0);
    return box;
}

GtkWidget *simextra_ronchi_row(App *a)
{
    a->sx_ronchi_lp = spin(0.5, 40, 0.5, 1);
    a->sx_ronchi_bands = spin(1, 30, 1, 0);
    gtk_widget_set_tooltip_text(a->sx_ronchi_lp, _("Líneas por milímetro de la red (100 líneas por pulgada son 3,9)"));
    gtk_widget_set_tooltip_text(a->sx_ronchi_bands, _("Cuántas líneas se ven sobre la pupila: decide a qué distancia del foco "
                                                      "se pone la red"));
    CONNECT(a->sx_ronchi_lp, "value-changed", on_ronchi);
    CONNECT(a->sx_ronchi_bands, "value-changed", on_ronchi);
    return row(lab(_("Ronchi")), a->sx_ronchi_lp, lab(_("líneas/mm,")), a->sx_ronchi_bands, lab(_("en la pupila")), NULL);
}
