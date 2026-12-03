/* Telescopium — la medición de seeing (panel derecho): el video, la cámara, la estrella, las opciones, el análisis en
 * otro hilo (con progreso y cancelar) y el resultado.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "app.h"
#include "imgload.h"
#include "sttext.h"
#include "i18n.h"
#include "../core/profile.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define CONNECT(w, sig, cb) g_signal_connect(w, sig, G_CALLBACK(cb), a)

/* ---------- el análisis, en otro hilo ---------- */

struct SeJob {
    char study_id[40];
    char path[512];
    TsSeeOpts o;
    volatile double prog;
    volatile int cancel, done;
    TsSeeResult res;
    char err[300];
    GThread *th;
};

static void job_prog(double f, void *ud) { ((struct SeJob *)ud)->prog = f; }

static gpointer worker(gpointer d)
{
    struct SeJob *j = d;
    TsFrames fr;
    char err[300];
    if (ts_frames_open(&fr, j->path, err, sizeof err)) {
        snprintf(j->err, sizeof j->err, "%s", err);
        j->done = -1;
        return NULL;
    }
    if (ts_see_run(&fr, &j->o, &j->res, job_prog, j, &j->cancel)) snprintf(j->err, sizeof j->err, "%s", j->res.err);
    else j->done = 1;
    ts_frames_close(&fr);
    if (!j->done) j->done = -1;
    return NULL;
}

void seeing_cancel_for(App *a, const char *id)
{
    if (a->se_job && (!id || !strcmp(a->se_job->study_id, id))) a->se_job->cancel = 1;
}

void seeing_finish(App *a)
{
    if (!a->se_job) return;
    a->se_job->cancel = 1;
    g_thread_join(a->se_job->th);
    ts_see_result_free(&a->se_job->res);
    g_free(a->se_job);
    a->se_job = NULL;
}

/* ---------- el panel ---------- */

static TsStudy *cur(App *a)
{
    TsStudy *s = app_study(a);
    return s && s->kind == TS_STUDY_SEEING ? s : NULL;
}

static void scale_note(App *a)
{
    TsStudy *s = cur(a);
    if (!s) return;
    double sc = ts_seeing_scale(s), D = s->scope.aperture / 1000, lam = (s->lambda_nm > 0 ? s->lambda_nm : 550) * 1e-9;
    char b[300];
    if (sc > 0 && D > 0)
        snprintf(b, sizeof b, _("<small>%.3f″/px (%s) · λ/D = %.2f px · %s %.0f mm f/%.1f</small>"), sc,
                 s->see.scale_as > 0 ? _("dada") : _("de la cámara y la focal"), lam / D * 206264.806 / sc,
                 s->scope.name[0] ? s->scope.name : _("sin nombre"), s->scope.aperture, s->scope.focal / s->scope.aperture);
    else snprintf(b, sizeof b, "%s", _("<small>Falta la escala: el píxel de la cámara o la escala en ″/px.</small>"));
    gtk_label_set_markup(GTK_LABEL(a->se_scale_note), b);
}

static void site_label(App *a)
{
    TsStudy *s = cur(a);
    if (!s) return;
    char b[200];
    if (!isnan(s->see.lat) && !isnan(s->see.lon))
        snprintf(b, sizeof b, _("<small>Lugar: %s (%.2f°, %.2f°). Con la estrella y la hora del video se calcula la altura.</small>"),
                 s->see.site[0] ? s->see.site : _("sin nombre"), s->see.lat, s->see.lon);
    else snprintf(b, sizeof b, "%s", _("<small>Sin lugar en el perfil compartido: la altura hay que darla a mano.</small>"));
    gtk_label_set_markup(GTK_LABEL(a->se_site), b);
}

static void video_label(App *a)
{
    TsStudy *s = cur(a);
    if (!s) return;
    if (!s->see.video[0]) { gtk_label_set_markup(GTK_LABEL(a->se_video), _("<small>Sin video todavía.</small>")); return; }
    char *b = g_path_get_basename(s->see.video), *e = g_markup_escape_text(b, -1);
    char *t = g_strdup_printf("<b>%s</b>%s", e, g_file_test(s->see.video, G_FILE_TEST_IS_DIR) ? _(" (carpeta)") : "");
    gtk_label_set_markup(GTK_LABEL(a->se_video), t);
    gtk_widget_set_tooltip_text(a->se_video, s->see.video);
    g_free(t); g_free(e); g_free(b);
}

static void buttons(App *a)
{
    TsStudy *s = cur(a);
    int busy = a->se_job != NULL;
    gtk_widget_set_sensitive(a->se_run, s && s->see.video[0] && ts_seeing_scale(s) > 0 && !busy);
    gtk_widget_set_sensitive(a->se_cancel, busy);
    if (!busy) {
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->se_progress), 0);
        gtk_progress_bar_set_text(GTK_PROGRESS_BAR(a->se_progress), "");
    }
}

static void show_result(App *a)
{
    TsStudy *s = cur(a);
    if (!s) return;
    if (!s->see.done) { gtk_label_set_markup(GTK_LABEL(a->se_result), _("<small>Todavía sin analizar.</small>")); return; }
    const TsSeeResult *r = &s->see.res;
    GString *g = g_string_new("");
    g_string_append_printf(g, _("<b>Seeing %.2f″</b> a 500 nm"), r->eps_500);
    if (isfinite(r->eps_500z)) g_string_append_printf(g, _(", %.2f″ al cenit"), r->eps_500z);
    g_string_append_printf(g, _("\nr0 %.1f cm a 500 nm · Antoniadi %s (%s) · Pickering %d\n"), 100 * r->r0_500,
                           ts_antoniadi_roman(r->antoniadi), ts_antoniadi_name(r->antoniadi), r->pickering);
    if (isfinite(r->V)) g_string_append_printf(g, _("V %.1f m/s · τ0 %.1f ms a 500 nm\n"), r->V, 1000 * r->tau0_500);
    else if (isfinite(r->r0_B_lo)) g_string_append_printf(g, "%s\n", _("V y τ0 sin determinar (pocos fps)"));
    g_string_append_printf(g, _("<small>σ %.3f″ (%s) · Strehl instantáneo %.2f · %d de %d cuadros</small>"), r->sigma_used,
                           r->axis_used == SE_AXIS_BOTH ? _("x e y") : _("un eje"), r->strehl_med, r->nvalid, r->N);
    for (int k = 0; k < r->nwarn; k++) {
        char *e = g_markup_escape_text(r->warn[k], -1);
        g_string_append_printf(g, "\n<small><span foreground='#d98a2b'>⚠ %s</span></small>", e);
        g_free(e);
    }
    gtk_label_set_markup(GTK_LABEL(a->se_result), g->str);
    g_string_free(g, TRUE);
}

void seeing_new_defaults(App *a, TsStudy *s)
{
    (void)a;
    s->lambda_nm = 550;
    s->see.pixel_um = s->scope.pixel_um;
    SasProfile p;
    memset(&p, 0, sizeof p);
    if (sas_profile_load(&p, sas_profile_path()) && p.current >= 0 && p.current < p.nsites) {
        const SasSite *st = &p.sites[p.current];
        snprintf(s->see.site, sizeof s->see.site, "%s", st->name);
        s->see.lat = st->lat;
        s->see.lon = st->lon;
    }
    sas_profile_free(&p);
}

void seeing_open(App *a)
{
    TsStudy *s = cur(a);
    ts_see_plot_free(&a->see_plot);
    if (!s) return;
    if (s->see.done) ts_seeing_load_plot(s, &a->see_plot);
    a->filling++;
    const TsSeeing *g = &s->see;
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->se_channel), g->channel);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_pixel), g->pixel_um);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_barlow), g->barlow);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_scale), g->scale_as);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_lambda), s->lambda_nm);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_exp), g->exp_ms);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_fps), g->fps);
    gtk_entry_set_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(a->se_star))), g->star);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_alt), g->altitude);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_L0), g->L0);
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->se_rej), g->rejection >= 3 ? 2 : g->rejection >= 2 ? 1 : 0);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_hp), g->hp_sec);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_deg), g->deg);
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->se_axis), g->axis);
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->se_dscale), g->drift_scale);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_from), g->from_s);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->se_to), g->to_s);
    a->filling--;
    video_label(a);
    scale_note(a);
    site_label(a);
    show_result(a);
    buttons(a);
}

static void on_param(GtkWidget *w, App *a)
{
    (void)w;
    if (a->filling) return;
    TsStudy *s = cur(a);
    if (!s) return;
    TsSeeing *g = &s->see;
#define SV(x) gtk_spin_button_get_value(GTK_SPIN_BUTTON(x))
    g->channel = gtk_combo_box_get_active(GTK_COMBO_BOX(a->se_channel));
    g->pixel_um = SV(a->se_pixel);
    g->barlow = SV(a->se_barlow);
    g->scale_as = SV(a->se_scale);
    s->lambda_nm = SV(a->se_lambda);
    g->exp_ms = SV(a->se_exp);
    g->fps = SV(a->se_fps);
    snprintf(g->star, sizeof g->star, "%s", gtk_entry_get_text(GTK_ENTRY(gtk_bin_get_child(GTK_BIN(a->se_star)))));
    g->altitude = SV(a->se_alt);
    g->L0 = SV(a->se_L0);
    int rj = gtk_combo_box_get_active(GTK_COMBO_BOX(a->se_rej));
    g->rejection = rj == 2 ? 3 : rj == 1 ? 2 : 0;
    g->hp_sec = SV(a->se_hp);
    g->deg = (int)SV(a->se_deg);
    g->axis = gtk_combo_box_get_active(GTK_COMBO_BOX(a->se_axis));
    g->drift_scale = gtk_combo_box_get_active(GTK_COMBO_BOX(a->se_dscale));
    g->from_s = SV(a->se_from);
    g->to_s = SV(a->se_to);
#undef SV
    scale_note(a);
    buttons(a);
    studies_save_soon(a);
}

static void choose(App *a, int folder)
{
    TsStudy *s = cur(a);
    if (!s) return;
    GtkWidget *d = gtk_file_chooser_dialog_new(folder ? _("La carpeta con los cuadros") : _("El video SER"), GTK_WINDOW(a->win),
                                               folder ? GTK_FILE_CHOOSER_ACTION_SELECT_FOLDER : GTK_FILE_CHOOSER_ACTION_OPEN,
                                               GTK_STOCK_CANCEL, GTK_RESPONSE_CANCEL, GTK_STOCK_OPEN, GTK_RESPONSE_ACCEPT, NULL);
    if (!folder) {
        GtkFileFilter *f = gtk_file_filter_new();
        gtk_file_filter_set_name(f, _("Videos SER"));
        gtk_file_filter_add_pattern(f, "*.ser");
        gtk_file_filter_add_pattern(f, "*.SER");
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(d), f);
    }
    if (s->see.video[0]) {
        char *dir = g_path_get_dirname(s->see.video);
        gtk_file_chooser_set_current_folder(GTK_FILE_CHOOSER(d), dir);
        g_free(dir);
    }
    if (gtk_dialog_run(GTK_DIALOG(d)) == GTK_RESPONSE_ACCEPT) {
        char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(d));
        snprintf(s->see.video, sizeof s->see.video, "%s", f ? f : "");
        g_free(f);
        video_label(a);
        buttons(a);
        studies_save_soon(a);
    }
    gtk_widget_destroy(d);
}

static void on_ser(GtkWidget *w, App *a) { (void)w; choose(a, 0); }
static void on_dir(GtkWidget *w, App *a) { (void)w; choose(a, 1); }

static gboolean poll_job(gpointer d)
{
    App *a = d;
    struct SeJob *j = a->se_job;
    if (!j) { a->se_timer = 0; return FALSE; }
    if (!j->done) {
        char b[160];
        snprintf(b, sizeof b, j->prog < 0.6 ? _("Siguiendo la estrella… %.0f %%") : j->prog < 0.88 ? _("El modelo de la turbulencia… %.0f %%")
                                                                                                    : _("Apilados y espectro… %.0f %%"), 100 * j->prog);
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->se_progress), j->prog < 1 ? j->prog : 1);
        gtk_progress_bar_set_text(GTK_PROGRESS_BAR(a->se_progress), b);
        return TRUE;
    }
    g_thread_join(j->th);
    a->se_job = NULL;
    a->se_timer = 0;
    int i = ts_studies_find(&a->studies, j->study_id);
    if (j->done < 0) app_status(a, j->cancel ? _("Análisis cancelado.") : _("No se pudo analizar: %s"), j->err);
    else if (i >= 0) {
        TsStudy *s = &a->studies.s[i];
        s->see.done = 1;
        s->see.res = j->res;
        memset(&s->see.res.plot, 0, sizeof s->see.res.plot);
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(s->see.date, sizeof s->see.date, "%Y-%m-%d %H:%M", &tm);
        s->seeing = j->res.eps_500;
        ts_seeing_save_plot(s, &j->res.plot);
        ts_study_save(s);
        if (i == a->cur_study) {
            ts_see_plot_free(&a->see_plot);
            a->see_plot = j->res.plot;
            memset(&j->res.plot, 0, sizeof j->res.plot);
            studies_save_thumb(a);
            show_result(a);
            app_sim_to_ui(a);
        }
        app_status(a, _("Seeing medido: %.2f″ a 500 nm (r0 %.1f cm), con %d cuadros."), s->see.res.eps_500,
                   100 * s->see.res.r0_500, s->see.res.nvalid);
    }
    ts_see_result_free(&j->res);
    g_free(j);
    buttons(a);
    return FALSE;
}

static void on_run(GtkWidget *w, App *a)
{
    (void)w;
    TsStudy *s = cur(a);
    if (!s || a->se_job) return;
    struct SeJob *j = g_new0(struct SeJob, 1);
    snprintf(j->study_id, sizeof j->study_id, "%s", s->id);
    snprintf(j->path, sizeof j->path, "%s", s->see.video);
    ts_seeing_opts(s, &j->o);
    a->se_job = j;
#if GLIB_CHECK_VERSION(2, 32, 0)
    j->th = g_thread_try_new("seeing", worker, j, NULL);
#else
    j->th = g_thread_create(worker, j, TRUE, NULL);
#endif
    if (!j->th) { a->se_job = NULL; g_free(j); app_status(a, _("No se pudo empezar el análisis.")); return; }
    a->se_timer = g_timeout_add(150, poll_job, a);
    buttons(a);
    app_status(a, _("Analizando… se puede seguir usando la ventana."));
}

static void on_cancel(GtkWidget *w, App *a)
{
    (void)w;
    if (a->se_job) a->se_job->cancel = 1;
}

/* ---------- construcción ---------- */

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

static GtkWidget *note(void)
{
    GtkWidget *l = gtk_label_new("");
    gtk_label_set_line_wrap(GTK_LABEL(l), TRUE);
    gtk_widget_set_size_request(l, 250, -1);
    gtk_misc_set_alignment(GTK_MISC(l), 0, 0.5);
    return l;
}

static GtkWidget *spin(double lo, double hi, double step, int digits)
{
    GtkWidget *s = gtk_spin_button_new_with_range(lo, hi, step);
    gtk_spin_button_set_digits(GTK_SPIN_BUTTON(s), digits);
    gtk_spin_button_set_numeric(GTK_SPIN_BUTTON(s), TRUE);
    gtk_entry_set_width_chars(GTK_ENTRY(s), 6);
    return s;
}

static GtkWidget *with_unit(GtkWidget *w, const char *unit)
{
    GtkWidget *h = gtk_hbox_new(FALSE, 4);
    gtk_box_pack_start(GTK_BOX(h), w, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(h), lab(unit), FALSE, FALSE, 0);
    return h;
}

static GtkWidget *combo(const char *const *items, int n, const char *tip)
{
    GtkWidget *c = gtk_combo_box_new_text();
    for (int i = 0; i < n; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(c), _(items[i]));
    if (tip) gtk_widget_set_tooltip_text(c, tip);
    return c;
}

#define ATT(t, w, c0, c1, r) gtk_table_attach(GTK_TABLE(t), w, c0, c1, r, (r) + 1, GTK_FILL, GTK_FILL, 0, 0)

static GtkWidget *table(int rows)
{
    GtkWidget *t = gtk_table_new(rows, 2, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(t), 4);
    gtk_table_set_row_spacings(GTK_TABLE(t), 2);
    return t;
}

GtkWidget *seeing_panel_new(App *a)
{
    GtkWidget *box = gtk_vbox_new(FALSE, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 4);

    /* el video */
    GtkWidget *t = table(4);
    a->se_video = note();
    ATT(t, a->se_video, 0, 2, 0);
    GtkWidget *hb = gtk_hbox_new(TRUE, 4), *b1 = gtk_button_new_with_mnemonic(_("_Video SER…")),
              *b2 = gtk_button_new_with_mnemonic(_("_Carpeta de cuadros…"));
    CONNECT(b1, "clicked", on_ser);
    CONNECT(b2, "clicked", on_dir);
    gtk_box_pack_start(GTK_BOX(hb), b1, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hb), b2, TRUE, TRUE, 0);
    ATT(t, hb, 0, 2, 1);
    ATT(t, lab(_("Canal")), 0, 1, 2);
    static const char *const CH[4] = { N_("rojo"), N_("verde"), N_("azul"), N_("promedio") };
    a->se_channel = combo(CH, 4, _("El canal de las imágenes en color y de las matrices de Bayer"));
    CONNECT(a->se_channel, "changed", on_param);
    ATT(t, a->se_channel, 1, 2, 2);
    GtkWidget *n = note();
    gtk_label_set_markup(GTK_LABEL(n), _("<small>Un video corto (1 a 2 minutos, 3000 a 6000 cuadros) de una estrella brillante, con "
                                         "exposiciones de pocos milisegundos, sin recortar ni recentrar. Mejor con seguimiento.</small>"));
    ATT(t, n, 0, 2, 3);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Video"), t), FALSE, FALSE, 0);

    /* la cámara */
    t = table(6);
    ATT(t, lab(_("Píxel")), 0, 1, 0);
    a->se_pixel = spin(0, 30, 0.01, 2);
    CONNECT(a->se_pixel, "value-changed", on_param);
    ATT(t, with_unit(a->se_pixel, "µm"), 1, 2, 0);
    ATT(t, lab(_("Barlow")), 0, 1, 1);
    a->se_barlow = spin(0.2, 10, 0.1, 2);
    CONNECT(a->se_barlow, "value-changed", on_param);
    ATT(t, with_unit(a->se_barlow, "×"), 1, 2, 1);
    ATT(t, lab(_("O la escala")), 0, 1, 2);
    a->se_scale = spin(0, 20, 0.001, 3);
    gtk_widget_set_tooltip_text(a->se_scale, _("″ por píxel, si se conoce (con un celular al ocular, por ejemplo); 0 = de la cámara"));
    CONNECT(a->se_scale, "value-changed", on_param);
    ATT(t, with_unit(a->se_scale, "″/px"), 1, 2, 2);
    a->se_scale_note = note();
    ATT(t, a->se_scale_note, 0, 2, 3);
    ATT(t, lab(_("Longitud de onda")), 0, 1, 4);
    a->se_lambda = spin(380, 1000, 10, 0);
    CONNECT(a->se_lambda, "value-changed", on_param);
    ATT(t, with_unit(a->se_lambda, "nm"), 1, 2, 4);
    ATT(t, lab(_("Exposición")), 0, 1, 5);
    a->se_exp = spin(0, 1000, 0.5, 1);
    gtk_widget_set_tooltip_text(a->se_exp, _("El tiempo de exposición de cada cuadro; el modelo corrige su efecto"));
    CONNECT(a->se_exp, "value-changed", on_param);
    ATT(t, with_unit(a->se_exp, "ms"), 1, 2, 5);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Cámara"), t), FALSE, FALSE, 0);

    /* la estrella */
    t = table(4);
    ATT(t, lab(_("Estrella")), 0, 1, 0);
    a->se_star = gtk_combo_box_entry_new_text();
    for (int i = 0; i < TS_NBRIGHT; i++) gtk_combo_box_append_text(GTK_COMBO_BOX(a->se_star), TS_BRIGHT_STARS[i].name);
    gtk_widget_set_tooltip_text(a->se_star, _("Con la estrella, el lugar y la hora se calcula la altura; sin seguimiento, también se "
                                              "calibra la escala con su deriva"));
    CONNECT(a->se_star, "changed", on_param);
    ATT(t, a->se_star, 1, 2, 0);
    ATT(t, lab(_("Altura")), 0, 1, 1);
    a->se_alt = spin(0, 90, 1, 1);
    gtk_widget_set_tooltip_text(a->se_alt, _("La altura de la estrella; 0 = calcularla"));
    CONNECT(a->se_alt, "value-changed", on_param);
    ATT(t, with_unit(a->se_alt, "°"), 1, 2, 1);
    a->se_site = note();
    ATT(t, a->se_site, 0, 2, 2);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Estrella"), t), FALSE, FALSE, 0);

    /* opciones */
    t = table(9);
    ATT(t, lab(_("fps")), 0, 1, 0);
    a->se_fps = spin(0, 2000, 1, 1);
    gtk_widget_set_tooltip_text(a->se_fps, _("Cuadros por segundo, si el video no trae marcas de tiempo (los SER sí); 0 = del video"));
    CONNECT(a->se_fps, "value-changed", on_param);
    ATT(t, a->se_fps, 1, 2, 0);
    ATT(t, lab(_("Escala externa L0")), 0, 1, 1);
    a->se_L0 = spin(0, 1000, 5, 0);
    gtk_widget_set_tooltip_text(a->se_L0, _("Metros; 0 = infinita (Kolmogorov)"));
    CONNECT(a->se_L0, "value-changed", on_param);
    ATT(t, with_unit(a->se_L0, "m"), 1, 2, 1);
    ATT(t, lab(_("Rechazo")), 0, 1, 2);
    static const char *const RJ[3] = { N_("ninguno"), N_("a 2 sigma"), N_("a 3 sigma") };
    a->se_rej = combo(RJ, 3, _("Posiciones descartadas por golpes o viento, con la corrección por el recorte"));
    CONNECT(a->se_rej, "changed", on_param);
    ATT(t, a->se_rej, 1, 2, 2);
    ATT(t, lab(_("Pasa-altos")), 0, 1, 3);
    a->se_hp = spin(0, 60, 0.5, 1);
    gtk_widget_set_tooltip_text(a->se_hp, _("Quitar además lo más lento que N segundos (errores de la montura); 0 = no. El modelo corrige "
                                            "la parte atmosférica que también se quita."));
    CONNECT(a->se_hp, "value-changed", on_param);
    ATT(t, with_unit(a->se_hp, "s"), 1, 2, 3);
    ATT(t, lab(_("Grado de la deriva")), 0, 1, 4);
    a->se_deg = spin(1, 5, 1, 0);
    CONNECT(a->se_deg, "value-changed", on_param);
    ATT(t, a->se_deg, 1, 2, 4);
    ATT(t, lab(_("Eje")), 0, 1, 5);
    static const char *const AX[5] = { N_("automático"), N_("x e y"), N_("el de menor movimiento"), N_("solo x"), N_("solo y") };
    a->se_axis = combo(AX, 5, _("Automático: solo el eje de menor movimiento si es anisótropo (la montura), o el perpendicular a la "
                                "deriva sin seguimiento"));
    CONNECT(a->se_axis, "changed", on_param);
    ATT(t, a->se_axis, 1, 2, 5);
    ATT(t, lab(_("Escala por la deriva")), 0, 1, 6);
    static const char *const DS[3] = { N_("automática"), N_("sí"), N_("no") };
    a->se_dscale = combo(DS, 3, _("Sin seguimiento, calibrar la escala con la deriva sidérea de la estrella"));
    CONNECT(a->se_dscale, "changed", on_param);
    ATT(t, a->se_dscale, 1, 2, 6);
    ATT(t, lab(_("Desde / hasta")), 0, 1, 7);
    a->se_from = spin(0, 100000, 1, 1);
    a->se_to = spin(0, 100000, 1, 1);
    gtk_widget_set_tooltip_text(a->se_from, _("Analizar solo este tramo (s); 0 = todo"));
    gtk_widget_set_tooltip_text(a->se_to, _("Analizar solo este tramo (s); 0 = todo"));
    CONNECT(a->se_from, "value-changed", on_param);
    CONNECT(a->se_to, "value-changed", on_param);
    hb = gtk_hbox_new(FALSE, 4);
    gtk_box_pack_start(GTK_BOX(hb), a->se_from, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), a->se_to, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(hb), lab("s"), FALSE, FALSE, 0);
    ATT(t, hb, 1, 2, 7);
    GtkWidget *ex = gtk_expander_new_with_mnemonic(_("_Opciones"));
    gtk_container_add(GTK_CONTAINER(ex), t);
    gtk_box_pack_start(GTK_BOX(box), ex, FALSE, FALSE, 0);

    /* analizar */
    hb = gtk_hbox_new(TRUE, 4);
    a->se_run = gtk_button_new_with_mnemonic(_("_Analizar"));
    gtk_button_set_image(GTK_BUTTON(a->se_run), gtk_image_new_from_stock(GTK_STOCK_EXECUTE, GTK_ICON_SIZE_BUTTON));
    CONNECT(a->se_run, "clicked", on_run);
    a->se_cancel = gtk_button_new_from_stock(GTK_STOCK_CANCEL);
    CONNECT(a->se_cancel, "clicked", on_cancel);
    gtk_box_pack_start(GTK_BOX(hb), a->se_run, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hb), a->se_cancel, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(box), hb, FALSE, FALSE, 0);
    a->se_progress = gtk_progress_bar_new();
    gtk_box_pack_start(GTK_BOX(box), a->se_progress, FALSE, FALSE, 0);

    /* el resultado */
    a->se_result = note();
    gtk_label_set_selectable(GTK_LABEL(a->se_result), TRUE);
    gtk_widget_set_can_focus(a->se_result, FALSE);
    GtkWidget *rv = gtk_vbox_new(FALSE, 0);
    gtk_box_pack_start(GTK_BOX(rv), a->se_result, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Resultado"), rv), FALSE, FALSE, 0);

    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_add_with_viewport(GTK_SCROLLED_WINDOW(sc), box);
    gtk_viewport_set_shadow_type(GTK_VIEWPORT(gtk_bin_get_child(GTK_BIN(sc))), GTK_SHADOW_NONE);
    return sc;
}
