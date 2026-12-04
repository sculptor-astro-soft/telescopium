/* sheet_ui.c — la ventana «Características del instrumento»: lo que se puede calcular de un telescopio
 * (resolución, luz, magnitudes límite, aumentos, muestreo de la cámara, detalle en la Luna y los planetas,
 * la figura de difracción y la MTF ideales). Se ve la misma ficha que sale en el PDF. */
#include "app.h"
#include "i18n.h"
#include "report.h"

#include <math.h>
#include <string.h>

#define PREVIEW_SCALE 1.0

typedef struct {
    App *a;
    TsScope sc;
    TsSheetIn in;
    TsSheet h;
    Sim sim;
    int sim_ok;
    GtkWidget *area, *nelm, *pupil, *diag, *sqm, *seeing, *cam, *qe, *rn, *pixel, *exp[SH_NEXP];
    int filling;
} SheetWin;

static void sheet_recompute(SheetWin *w)
{
    ts_sheet_compute(&w->sc, &w->in, &w->h);
    gtk_widget_queue_draw(w->area);
}

static void read_controls(SheetWin *w)
{
    w->in.nelm = gtk_spin_button_get_value(GTK_SPIN_BUTTON(w->nelm));
    w->in.eye_pupil = gtk_spin_button_get_value(GTK_SPIN_BUTTON(w->pupil));
    int di = gtk_combo_box_get_active(GTK_COMBO_BOX(w->diag));
    w->in.diagonal = di >= 0 ? di : 1;
    w->in.sqm = gtk_spin_button_get_value(GTK_SPIN_BUTTON(w->sqm));
    w->in.seeing = gtk_spin_button_get_value(GTK_SPIN_BUTTON(w->seeing));
    w->in.qe = gtk_spin_button_get_value(GTK_SPIN_BUTTON(w->qe)) / 100;
    w->in.read_noise = gtk_spin_button_get_value(GTK_SPIN_BUTTON(w->rn));
    w->in.pixel_um = gtk_spin_button_get_value(GTK_SPIN_BUTTON(w->pixel));
    for (int k = 0; k < SH_NEXP; k++) w->in.exp_s[k] = gtk_spin_button_get_value(GTK_SPIN_BUTTON(w->exp[k]));
}

static void on_changed(GtkWidget *x, SheetWin *w)
{
    (void)x;
    if (w->filling) return;
    read_controls(w);
    w->filling++;
    int k = ts_cam_kind_find(w->in.qe, w->in.read_noise);
    gtk_combo_box_set_active(GTK_COMBO_BOX(w->cam), k < 0 ? TS_NCAMKIND : k);
    w->filling--;
    sheet_recompute(w);
}

static void on_cam(GtkComboBox *c, SheetWin *w)
{
    if (w->filling) return;
    int k = gtk_combo_box_get_active(c);
    if (k < 0 || k >= TS_NCAMKIND) return;
    w->filling++;
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(w->qe), 100 * TS_CAM_KINDS[k].qe);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(w->rn), TS_CAM_KINDS[k].read_noise);
    w->filling--;
    read_controls(w);
    sheet_recompute(w);
}

/* Cómo se calcula cada cosa: lo que en la ficha no entra. */
static void show_help(SheetWin *w, GtkWidget *parent)
{
    char t[3000];
    snprintf(t, sizeof t,
             _("<b>Resolución.</b> Rayleigh 1,22 λ/D y Sparrow 0,947 λ/D a %.0f nm; Dawes 116/D (mm), empírico, para "
               "dos estrellas blancas iguales de 6.ª magnitud. La figura de Airy, la energía en el disco y el primer "
               "anillo se calculan con la obstrucción.\n\n"
               "<b>Luz.</b> El área libre (sin la obstrucción ni la araña) por lo que deja cada espejo y cada superficie "
               "de vidrio según su tratamiento, y en visual el diagonal; respecto de un ojo con pupila de %.0f mm.\n\n"
               "<b>Magnitud límite visual.</b> La del cielo a simple vista (%.1f) más 5 log(D/pupila) y la luz que se "
               "pierde; un observador entrenado, con visión lateral y el aumento justo, gana alrededor de una magnitud.\n\n"
               "<b>Con la cámara.</b> Una estrella de V = 0 da 1000 fotones por s, cm² y Å; banda efectiva de %.0f Å, "
               "eficiencia cuántica %.0f %% y ruido de lectura %.1f e⁻; la estrella se mide en un radio de 0,68 FWHM "
               "del perfil con seeing de %.1f″, con el cielo de %.1f mag/″², y se pide una señal/ruido de %.0f.\n\n"
               "<b>Aumentos.</b> Mínimo: pupila de salida igual a la del ojo. Resolutivo: 1 a 1,4 por mm, donde el ojo "
               "empieza a ver el límite de Dawes. Máximo habitual: 2 por mm (pupila de 0,5 mm). Los observadores de "
               "estrellas dobles cerradas usan 3 por mm (0,33 mm) y, con seeing excelente y una óptica muy buena, "
               "hasta 4 por mm (0,25 mm); los oculares que pasan de eso salen en gris.\n\n"
               "<b>Color de un acromático.</b> El índice CA es la relación focal sobre la abertura en pulgadas. Cumple "
               "Conrady con 4,65 o más, Rutten y van Venrooij con 3,15, Sidgwick con 3,0 y el criterio de la PSF "
               "policromática con 2,72.\n\n"
               "<b>Detalle en la Luna y los planetas.</b> El límite de Dawes llevado a la distancia (la Luna a 384 400 "
               "km; los planetas con un diámetro aparente típico de una buena oposición, Venus en elongación). Con "
               "seeing de %.1f″, en la Luna se llega a unos %.1f km.\n\n"
               "<b>Newtonianos.</b> El campo sin coma visible es N³/90 mm (una regla práctica)."),
             w->in.lambda_nm, w->in.eye_pupil, w->in.nelm, w->in.band_A, 100 * w->in.qe, w->in.read_noise, w->in.seeing,
             w->in.sqm, w->in.snr, w->in.seeing, w->h.moon_km_seeing);
    GtkWidget *d = gtk_dialog_new_with_buttons(_("Cómo se calculan las características"), GTK_WINDOW(parent),
                                               GTK_DIALOG_MODAL, GTK_STOCK_CLOSE, GTK_RESPONSE_CLOSE, NULL);
    GtkWidget *l = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(l), t);
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_widget_set_size_request(l, 520, -1);
    GtkWidget *bx = gtk_vbox_new(FALSE, 0);
    gtk_container_set_border_width(GTK_CONTAINER(bx), 12);
    gtk_box_pack_start(GTK_BOX(bx), l, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(d))), bx, TRUE, TRUE, 0);
    gtk_widget_show_all(d);
    gtk_dialog_run(GTK_DIALOG(d));
    gtk_widget_destroy(d);
}

static gboolean on_expose(GtkWidget *x, GdkEventExpose *e, SheetWin *w)
{
    (void)e;
    GtkAllocation al;
    gtk_widget_get_allocation(x, &al);
    cairo_t *cr = gdk_cairo_create(gtk_widget_get_window(x));
    cairo_set_source_rgb(cr, 0.55, 0.55, 0.57);
    cairo_paint(cr);
    double s = PREVIEW_SCALE, pw = 595 * s, ph = 842 * s, x0 = fmax(10, (al.width - pw) / 2);
    (void)ph;
    cairo_save(cr);
    cairo_translate(cr, x0, 10);
    cairo_scale(cr, s, s);
    cairo_rectangle(cr, 0, 0, 595, 842);
    cairo_clip(cr);
    if (w->sim_ok) ts_sheet_page(cr, &w->sc, &w->in, &w->h, &w->sim, &w->a->st.draw);
    cairo_restore(cr);
    cairo_destroy(cr);
    return TRUE;
}

static GtkWidget *spin(double lo, double hi, double step, int digits, double v)
{
    GtkWidget *s = gtk_spin_button_new_with_range(lo, hi, step);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), digits);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(s), v);
    return s;
}

static GtkWidget *row(GtkWidget *t, int r, const char *label, GtkWidget *w, const char *unit)
{
    GtkWidget *l = gtk_label_new_with_mnemonic(label);
    gtk_misc_set_alignment(GTK_MISC(l), 0, 0.5);
    gtk_label_set_mnemonic_widget(GTK_LABEL(l), w);
    gtk_table_attach(GTK_TABLE(t), l, 0, 1, r, r + 1, GTK_FILL, GTK_FILL, 4, 2);
    gtk_table_attach(GTK_TABLE(t), w, 1, 2, r, r + 1, GTK_FILL, GTK_FILL, 4, 2);
    if (unit) {
        GtkWidget *u = gtk_label_new(unit);
        gtk_misc_set_alignment(GTK_MISC(u), 0, 0.5);
        gtk_table_attach(GTK_TABLE(t), u, 2, 3, r, r + 1, GTK_FILL, GTK_FILL, 2, 2);
    }
    return w;
}

static GtkWidget *heading(GtkWidget *t, int r, const char *text)
{
    GtkWidget *l = gtk_label_new(NULL);
    char *m = g_markup_printf_escaped("<b>%s</b>", text);
    gtk_label_set_markup(GTK_LABEL(l), m);
    g_free(m);
    gtk_misc_set_alignment(GTK_MISC(l), 0, 1);
    gtk_table_attach(GTK_TABLE(t), l, 0, 3, r, r + 1, GTK_FILL, GTK_FILL, 2, r ? 8 : 2);
    return l;
}

static void export_pdf(SheetWin *w, GtkWidget *parent)
{
    GtkWidget *d = gtk_file_chooser_dialog_new(_("Exportar las características en PDF"), GTK_WINDOW(parent),
                                               GTK_FILE_CHOOSER_ACTION_SAVE, GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL,
                                               GTK_STOCK_SAVE, GTK_RESPONSE_ACCEPT, NULL);
    gtk_file_chooser_set_do_overwrite_confirmation(GTK_FILE_CHOOSER(d), TRUE);
    char name[160];
    size_t k = 0;
    for (const char *p = w->sc.name; *p && k < sizeof name - 1; p++) {
        unsigned char c = (unsigned char)*p;
        name[k++] = strchr("/\\:*?\"<>|#&", c) ? '-' : (char)c;
    }
    name[k] = 0;
    char *file = g_strdup_printf("%s - %s.pdf", k ? name : "telescopium", _("características"));
    gtk_file_chooser_set_current_name(GTK_FILE_CHOOSER(d), file);
    g_free(file);
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
        if (ts_report_sheet(f, &w->sc, &w->in, &w->h, &w->sim, &w->a->st.draw)) app_status(w->a, _("Informe guardado en %s"), f);
        else app_status(w->a, _("No se pudo escribir %s"), f);
        g_free(f);
    }
    gtk_widget_destroy(d);
}

enum { RESP_PDF = 1, RESP_HELP = 2 };

void ts_sheet_dialog(App *a, const TsScope *sc)
{
    SheetWin W, *w = &W;
    memset(w, 0, sizeof W);
    w->a = a;
    w->sc = *sc;
    w->in = a->st.sheet;
    sim_init(&w->sim);
    w->sim.scope = w->sc;
    w->sim.lambda_nm = w->in.lambda_nm;
    ts_aberr_zero(&w->sim.ab);
    w->sim_ok = sim_run(&w->sim) == 0;

    GtkWidget *dlg = gtk_dialog_new_with_buttons(sc->name[0] ? sc->name : _("sin nombre"), GTK_WINDOW(a->win),
                                                 GTK_DIALOG_MODAL, NULL, NULL);
    gtk_dialog_add_button(GTK_DIALOG(dlg), GTK_STOCK_HELP, RESP_HELP);
    gtk_dialog_add_button(GTK_DIALOG(dlg), _("_Exportar en PDF…"), RESP_PDF);
    gtk_dialog_add_button(GTK_DIALOG(dlg), GTK_STOCK_CLOSE, GTK_RESPONSE_CLOSE);
    gtk_dialog_set_default_response(GTK_DIALOG(dlg), GTK_RESPONSE_CLOSE);
    GdkScreen *scr = gtk_window_get_screen(GTK_WINDOW(a->win));
    int sh = gdk_screen_get_height(scr), sw = gdk_screen_get_width(scr), dw = (int)(595 * PREVIEW_SCALE) + 540;
    gtk_window_set_default_size(GTK_WINDOW(dlg), dw < sw - 40 ? dw : sw - 40, sh > 900 ? sh - 140 : sh - 80);

    GtkWidget *hb = gtk_hbox_new(FALSE, 8);
    gtk_container_set_border_width(GTK_CONTAINER(hb), 6);
    gtk_box_pack_start(GTK_BOX(gtk_dialog_get_content_area(GTK_DIALOG(dlg))), hb, TRUE, TRUE, 0);

    GtkWidget *t = gtk_table_new(20, 3, FALSE);
    GtkWidget *lv = gtk_vbox_new(FALSE, 4);
    gtk_box_pack_start(GTK_BOX(lv), t, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), lv, FALSE, FALSE, 0);
    int r = 0;
    heading(t, r++, _("Visual"));
    w->nelm = row(t, r++, _("_Magnitud a simple vista:"), spin(3, 8, 0.1, 1, w->in.nelm), NULL);
    w->pupil = row(t, r++, _("_Pupila del ojo:"), spin(2, 9, 0.5, 1, w->in.eye_pupil), "mm");
    w->diag = gtk_combo_box_new_text();
    for (int i = 0; i < TS_NDIAG; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(w->diag), _(TS_DIAGONALS[i].name));
    gtk_combo_box_set_active(GTK_COMBO_BOX(w->diag), w->in.diagonal);
    row(t, r++, _("_Diagonal:"), w->diag, NULL);
    gtk_widget_set_sensitive(w->diag, sc->type != TS_NEWTON);
    heading(t, r++, _("El cielo"));
    w->sqm = row(t, r++, _("_Brillo del cielo:"), spin(16, 22.5, 0.1, 1, w->in.sqm), _("mag/″²"));
    w->seeing = row(t, r++, _("_Seeing:"), spin(0.3, 8, 0.1, 1, w->in.seeing), "″");
    heading(t, r++, _("La cámara"));
    w->pixel = row(t, r++, _("_Píxel si no hay cámara:"), spin(1, 30, 0.01, 2, w->in.pixel_um), "µm");
    gtk_widget_set_sensitive(w->pixel, sc->pixel_um <= 0);
    w->cam = gtk_combo_box_new_text();
    for (int i = 0; i < TS_NCAMKIND; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(w->cam), _(TS_CAM_KINDS[i].name));
    gtk_combo_box_append_text(GTK_COMBO_BOX(w->cam), _("a mano"));
    int ck = ts_cam_kind_find(w->in.qe, w->in.read_noise);
    gtk_combo_box_set_active(GTK_COMBO_BOX(w->cam), ck < 0 ? TS_NCAMKIND : ck);
    gtk_widget_set_size_request(w->cam, 150, -1);
    row(t, r++, _("_Tipo de cámara:"), w->cam, NULL);
    w->qe = row(t, r++, _("_Eficiencia cuántica:"), spin(5, 100, 1, 0, 100 * w->in.qe), "%");
    w->rn = row(t, r++, _("_Ruido de lectura:"), spin(0.3, 30, 0.1, 1, w->in.read_noise), "e⁻");
    for (int k = 0; k < SH_NEXP; k++) {
        char l[64];
        snprintf(l, sizeof l, _("Exposición %d:"), k + 1);
        w->exp[k] = row(t, r++, l, spin(0.01, 36000, 1, 2, w->in.exp_s[k]), "s");
    }
    GtkWidget *note = gtk_label_new(NULL);
    gtk_label_set_markup(GTK_LABEL(note),
                         _("<small>Los espejos, las superficies de vidrio y sus tratamientos se cambian en el "
                           "instrumento (Editar…). Cómo se calcula cada cosa está en Ayuda.</small>"));
    gtk_label_set_line_wrap(GTK_LABEL(note), TRUE);
    gtk_widget_set_size_request(note, 280, -1);
    gtk_misc_set_alignment(GTK_MISC(note), 0, 0);
    gtk_box_pack_start(GTK_BOX(lv), note, FALSE, FALSE, 8);

    w->area = gtk_drawing_area_new();
    gtk_widget_set_size_request(w->area, (int)(595 * PREVIEW_SCALE) + 20,
                                (int)(842 * PREVIEW_SCALE + 20));
    g_signal_connect(w->area, "expose-event", G_CALLBACK(on_expose), w);
    GtkWidget *scw = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(scw), GTK_POLICY_AUTOMATIC, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_add_with_viewport(GTK_SCROLLED_WINDOW(scw), w->area);
    gtk_box_pack_start(GTK_BOX(hb), scw, TRUE, TRUE, 0);

    GtkWidget *S[] = { w->nelm, w->pupil, w->sqm, w->seeing, w->qe, w->rn, w->pixel, w->exp[0], w->exp[1], w->exp[2] };
    for (size_t i = 0; i < G_N_ELEMENTS(S); i++) g_signal_connect(S[i], "value-changed", G_CALLBACK(on_changed), w);
    g_signal_connect(w->diag, "changed", G_CALLBACK(on_changed), w);
    g_signal_connect(w->cam, "changed", G_CALLBACK(on_cam), w);
    read_controls(w);
    sheet_recompute(w);
    gtk_widget_show_all(dlg);
    int resp;
    while ((resp = gtk_dialog_run(GTK_DIALOG(dlg))) == RESP_PDF || resp == RESP_HELP) {
        if (resp == RESP_PDF) export_pdf(w, dlg);
        else show_help(w, dlg);
    }
    read_controls(w);
    a->st.sheet = w->in;
    settings_save(&a->st);
    gtk_widget_destroy(dlg);
    sim_free(&w->sim);
}
