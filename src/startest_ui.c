/* Telescopium — el star test (panel derecho): las dos imágenes o videos, la cámara, las opciones del ajuste, el
 * análisis en otro hilo (con progreso y cancelar) y el resultado.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "app.h"
#include "imgload.h"
#include "sttext.h"
#include "i18n.h"
#include "../core/jsonw.h"

#include <math.h>
#include <stdio.h>
#include <string.h>
#include <time.h>

#define CONNECT(w, sig, cb) g_signal_connect(w, sig, G_CALLBACK(cb), a)

/* ---------- el análisis, en otro hilo ---------- */

struct StJob {
    char study_id[40];
    char path[2][512];
    int channel;
    TsStOpts o;
    volatile double prog;
    volatile int stage;              /* 0, 1: leyendo o apilando extra, intra; 2: ajustando */
    volatile int cancel, done;       /* done: 1 bien, −1 mal */
    int ser[2];
    TsStResult res;
    char info[2][160];
    char err[400];
    GThread *th;
};

static void prog_load(double f, void *ud)
{
    struct StJob *j = ud;
    double w = j->ser[0] || j->ser[1] ? 0.25 : 0.03;
    j->prog = w * (j->stage + f);
}

static void prog_fit(double f, void *ud)
{
    struct StJob *j = ud;
    double w = j->ser[0] || j->ser[1] ? 0.5 : 0.06;
    j->prog = w + (1 - w) * f;
}

static gpointer worker(gpointer d)
{
    struct StJob *j = d;
    TsImage im[2] = { { 0 }, { 0 } };
    char err[300];
    for (int k = 0; k < 2; k++) {
        j->stage = k;
        if (ts_input_load(j->path[k], j->channel, &im[k], j->info[k], sizeof j->info[k], prog_load, j, &j->cancel, err, sizeof err)) {
            char *b = g_path_get_basename(j->path[k]);
            snprintf(j->err, sizeof j->err, "%s: %s", b, err);
            g_free(b);
            goto out;
        }
    }
    j->stage = 2;
    if (ts_st_fit(&im[0], &im[1], &j->o, &j->res, prog_fit, j, &j->cancel)) {
        snprintf(j->err, sizeof j->err, "%s", j->res.err);
        goto out;
    }
    j->done = 1;
out:
    ts_image_free(&im[0]);
    ts_image_free(&im[1]);
    if (!j->done) j->done = -1;
    return NULL;
}

int startest_busy(const App *a) { return a->st_job != NULL; }

void startest_cancel_for(App *a, const char *id)
{
    if (a->st_job && (!id || !strcmp(a->st_job->study_id, id))) a->st_job->cancel = 1;
}

void startest_finish(App *a)
{
    if (!a->st_job) return;
    a->st_job->cancel = 1;
    g_thread_join(a->st_job->th);
    ts_st_result_free(&a->st_job->res);
    g_free(a->st_job);
    a->st_job = NULL;
}

/* ---------- el resultado en el panel ---------- */

static void show_result(App *a)
{
    TsStudy *s = app_study(a);
    if (!s || s->kind != TS_STUDY_STARTEST) return;
    gtk_widget_set_sensitive(a->st_sim_btn, s->st.done);
    if (!s->st.done) {
        gtk_label_set_markup(GTK_LABEL(a->st_result), _("<small>Todavía sin analizar.</small>"));
        return;
    }
    const TsStResult *r = &s->st.res;
    const TsStStats *h = ts_startest_headline(s);
    GString *g = g_string_new("");
    g_string_append_printf(g, _("<b>Strehl %.3f</b>   RMS %.3f λ (λ/%.0f)   P-V %.2f λ\n"), h->strehl, h->rms,
                           h->rms > 0 ? 1 / h->rms : 0, h->pv);
    g_string_append_printf(g, _("<small>Strehl con coma %.3f (68 %%: %.3f – %.3f) · sin coma %.3f · sin coma ni astigmatismo "
                                "%.3f</small>\n"), r->all.strehl, r->st_lo, r->st_hi, r->nocoma.strehl, r->nocoma_astig.strehl);
    g_string_append(g, "<small><tt>");
    for (int k = 0; k < ST_NZ; k++)
        g_string_append_printf(g, "Z%-3d %+.4f ±%.4f λ\n", ST_ZKEYS[k], r->p[9 + k], r->sig[9 + k]);
    g_string_append(g, "</tt></small>");
    g_string_append_printf(g, _("<small>W20 %.2f / %.2f ondas · desenfoque gaussiano %.2f px · gamma %.2f · residuo %.4f</small>"),
                           r->p[0], r->p[1], r->p[6], r->p[8], r->residual);
    for (int k = 0; k < r->nwarn; k++) {
        char w[600];
        st_warning_text(&r->warn[k], s->lambda_nm, w, sizeof w);
        char *e = g_markup_escape_text(w, -1);
        g_string_append_printf(g, "\n<small><span foreground='#d98a2b'>⚠ %s</span></small>", e);
        g_free(e);
    }
    gtk_label_set_markup(GTK_LABEL(a->st_result), g->str);
    g_string_free(g, TRUE);
}

static void sampling_label(App *a)
{
    TsStudy *s = app_study(a);
    if (!s || s->kind != TS_STUDY_STARTEST) return;
    double pix = ts_startest_pixel(s), N = s->scope.aperture > 0 ? s->scope.focal / s->scope.aperture : 0;
    char b[300];
    if (pix > 0 && N > 0) {
        double q = s->lambda_nm * 1e-3 * N / pix;
        snprintf(b, sizeof b, _("<small>Píxel en el foco primario %.3f µm · f/%.1f · λN/píxel %.2f%s · binning %d</small>"), pix, N, q,
                 q < 1 ? _(" (bajo)") : q < 2 ? _(" (justo)") : "", ts_st_choose_bin(pix, s->lambda_nm, N));
    } else snprintf(b, sizeof b, "%s", _("<small>Falta el tamaño del píxel de la cámara.</small>"));
    gtk_label_set_markup(GTK_LABEL(a->st_sampling), b);
}

static void file_info(App *a)
{
    TsStudy *s = app_study(a);
    if (!s) return;
    const char *info[2] = { s->st.stack_extra, s->st.stack_intra };
    for (int k = 0; k < 2; k++) {
        char *e = g_markup_escape_text(info[k], -1);
        char *t = g_strdup_printf("<small>%s</small>", e);
        gtk_label_set_markup(GTK_LABEL(a->st_file_info[k]), t);
        g_free(t);
        g_free(e);
    }
}

static void buttons(App *a)
{
    TsStudy *s = app_study(a);
    int busy = a->st_job != NULL;
    int ready = s && s->kind == TS_STUDY_STARTEST && s->st.extra[0] && s->st.intra[0] && ts_startest_pixel(s) > 0;
    gtk_widget_set_sensitive(a->st_run, ready && !busy);
    gtk_widget_set_sensitive(a->st_cancel, busy);
    if (!busy) {
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->st_progress), 0);
        gtk_progress_bar_set_text(GTK_PROGRESS_BAR(a->st_progress), "");
    }
}

/* ---------- abrir un star test ---------- */

void startest_open(App *a)
{
    TsStudy *s = app_study(a);
    ts_st_result_free(&a->fit);
    memset(&a->fit, 0, sizeof a->fit);
    if (!s || s->kind != TS_STUDY_STARTEST) return;
    if (s->st.done) {
        a->fit = s->st.res;
        a->fit.dex = a->fit.din = a->fit.mex = a->fit.min = NULL;
        if (!ts_startest_load_images(s, &a->fit)) a->fit.dex = NULL;
    }
    a->filling++;
    for (int k = 0; k < 2; k++) {
        const char *f = k ? s->st.intra : s->st.extra;
        if (f[0]) gtk_file_chooser_set_filename(GTK_FILE_CHOOSER(a->st_file[k]), f);
        else gtk_file_chooser_unselect_all(GTK_FILE_CHOOSER(a->st_file[k]));
    }
    gtk_combo_box_set_active(GTK_COMBO_BOX(a->st_channel), s->st.channel);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->st_pixel), s->st.pixel_um);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->st_barlow), s->st.barlow);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->st_dz[0]), s->st.dz_extra_mm);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->st_dz[1]), s->st.dz_intra_mm);
    gtk_spin_button_set_value(GTK_SPIN_BUTTON(a->st_lambda), s->lambda_nm);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(a->st_sym), s->st.sym_defocus);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(a->st_gamma), s->st.fit_gamma);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(a->st_z37), s->st.fit_z37);
    gtk_toggle_button_set_active(GTK_TOGGLE_BUTTON(a->st_coma), s->st.include_coma);
    a->filling--;
    file_info(a);
    sampling_label(a);
    show_result(a);
    buttons(a);
}

/* ---------- los controles ---------- */

static void on_file(GtkFileChooserButton *b, App *a)
{
    if (a->filling) return;
    TsStudy *s = app_study(a);
    if (!s || s->kind != TS_STUDY_STARTEST) return;
    int k = GTK_WIDGET(b) == a->st_file[1];
    char *f = gtk_file_chooser_get_filename(GTK_FILE_CHOOSER(b));
    snprintf(k ? s->st.intra : s->st.extra, sizeof s->st.extra, "%s", f ? f : "");
    snprintf(k ? s->st.stack_intra : s->st.stack_extra, sizeof s->st.stack_extra, "%s",
             f && ts_is_ser(f) ? _("Video SER: se apila al analizar.") : "");
    g_free(f);
    file_info(a);
    buttons(a);
    studies_save_soon(a);
}

static void on_param(GtkWidget *w, App *a)
{
    (void)w;
    if (a->filling) return;
    TsStudy *s = app_study(a);
    if (!s || s->kind != TS_STUDY_STARTEST) return;
    s->st.channel = gtk_combo_box_get_active(GTK_COMBO_BOX(a->st_channel));
    s->st.pixel_um = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->st_pixel));
    s->st.barlow = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->st_barlow));
    s->st.dz_extra_mm = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->st_dz[0]));
    s->st.dz_intra_mm = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->st_dz[1]));
    s->lambda_nm = gtk_spin_button_get_value(GTK_SPIN_BUTTON(a->st_lambda));
    s->st.sym_defocus = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(a->st_sym));
    s->st.fit_gamma = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(a->st_gamma));
    s->st.fit_z37 = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(a->st_z37));
    sampling_label(a);
    buttons(a);
    studies_save_soon(a);
}

/* Con coma o sin coma: solo cambia qué cifras van primero. */
static void on_coma(GtkWidget *w, App *a)
{
    (void)w;
    if (a->filling) return;
    TsStudy *s = app_study(a);
    if (!s || s->kind != TS_STUDY_STARTEST) return;
    s->st.include_coma = gtk_toggle_button_get_active(GTK_TOGGLE_BUTTON(a->st_coma));
    if (s->st.done) s->strehl = ts_startest_headline(s)->strehl, s->rms = ts_startest_headline(s)->rms;
    show_result(a);
    studies_save_soon(a);
    app_sim_to_ui(a);
}

static gboolean poll_job(gpointer d)
{
    App *a = d;
    struct StJob *j = a->st_job;
    if (!j) { a->st_timer = 0; return FALSE; }
    if (!j->done) {
        static const char *STAGE[3] = { N_("Leyendo la imagen extrafocal…"), N_("Leyendo la imagen intrafocal…"), N_("Ajustando…") };
        const char *t = _(STAGE[j->stage]);
        if (j->stage < 2 && j->ser[j->stage]) t = j->stage ? _("Apilando el video intrafocal…") : _("Apilando el video extrafocal…");
        char b[160];
        snprintf(b, sizeof b, "%s %.0f %%", t, 100 * j->prog);
        gtk_progress_bar_set_fraction(GTK_PROGRESS_BAR(a->st_progress), j->prog < 1 ? j->prog : 1);
        gtk_progress_bar_set_text(GTK_PROGRESS_BAR(a->st_progress), b);
        return TRUE;
    }
    g_thread_join(j->th);
    a->st_job = NULL;
    a->st_timer = 0;
    int i = ts_studies_find(&a->studies, j->study_id);
    if (j->done < 0) {
        app_status(a, j->cancel ? _("Análisis cancelado.") : _("No se pudo analizar: %s"), j->err);
    } else if (i >= 0) {
        TsStudy *s = &a->studies.s[i];
        s->st.done = 1;
        s->st.res = j->res;
        s->st.res.dex = s->st.res.din = s->st.res.mex = s->st.res.min = NULL;
        time_t now = time(NULL);
        struct tm tm;
        localtime_r(&now, &tm);
        strftime(s->st.date, sizeof s->st.date, "%Y-%m-%d %H:%M", &tm);
        for (int k = 0; k < 2; k++)
            if (j->ser[k]) snprintf(k ? s->st.stack_intra : s->st.stack_extra, sizeof s->st.stack_extra, "%s", j->info[k]);
        s->strehl = ts_startest_headline(s)->strehl;
        s->rms = ts_startest_headline(s)->rms;
        ts_startest_save_images(s, &j->res);
        ts_study_save(s);
        if (i == a->cur_study) {
            ts_st_result_free(&a->fit);
            a->fit = j->res;
            memset(&j->res, 0, sizeof j->res);
            studies_save_thumb(a);
            file_info(a);
            show_result(a);
            app_sim_to_ui(a);
        }
        app_status(a, _("Star test analizado: Strehl %.3f, RMS λ/%.0f (%d evaluaciones del modelo)."), s->strehl,
                   s->rms > 0 ? 1 / s->rms : 0, j->res.nfev ? j->res.nfev : s->st.res.nfev);
    }
    ts_st_result_free(&j->res);
    g_free(j);
    buttons(a);
    return FALSE;
}

static void on_run(GtkWidget *w, App *a)
{
    (void)w;
    TsStudy *s = app_study(a);
    if (!s || s->kind != TS_STUDY_STARTEST || a->st_job) return;
    struct StJob *j = g_new0(struct StJob, 1);
    snprintf(j->study_id, sizeof j->study_id, "%s", s->id);
    snprintf(j->path[0], sizeof j->path[0], "%s", s->st.extra);
    snprintf(j->path[1], sizeof j->path[1], "%s", s->st.intra);
    for (int k = 0; k < 2; k++) j->ser[k] = ts_is_ser(j->path[k]);
    j->channel = s->st.channel;
    ts_startest_opts(s, &j->o);
    a->st_job = j;
#if GLIB_CHECK_VERSION(2, 32, 0)
    j->th = g_thread_try_new("startest", worker, j, NULL);
#else
    j->th = g_thread_create(worker, j, TRUE, NULL);
#endif
    if (!j->th) { a->st_job = NULL; g_free(j); app_status(a, _("No se pudo empezar el análisis.")); return; }
    a->st_timer = g_timeout_add(120, poll_job, a);
    buttons(a);
    app_status(a, _("Analizando… se puede seguir usando la ventana."));
}

static void on_cancel(GtkWidget *w, App *a)
{
    (void)w;
    if (a->st_job) a->st_job->cancel = 1;
}

void startest_new_sim(App *a)
{
    TsStudy *s = app_study(a);
    if (!s || s->kind != TS_STUDY_STARTEST || !s->st.done) return;
    TsAberr ab;
    ts_startest_to_aberr(&s->st.res, &ab);
    ab.c[TS_AB_DEFOCUS] = 0;                 /* la simulación, en el mejor foco */
    a->st.ab = ab;
    a->st.lambda_nm = s->lambda_nm;
    char name[128];
    char dn[200];
    study_name(s, dn, sizeof dn);
    snprintf(name, sizeof name, _("Simulación de «%s»"), dn);
    a->sim.scope = s->scope;
    studies_new(a, TS_STUDY_SIM);
    TsStudy *n = app_study(a);
    if (n && n->kind == TS_STUDY_SIM) {
        n->ab = ab;
        snprintf(n->name, sizeof n->name, "%s", name);
        studies_open(a, a->cur_study);
        studies_fill(a);
        studies_save_soon(a);
    }
}

static void on_new_sim(GtkWidget *w, App *a) { (void)w; startest_new_sim(a); }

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

#define ATT(t, w, c0, c1, r) gtk_table_attach(GTK_TABLE(t), w, c0, c1, r, (r) + 1, GTK_FILL, GTK_FILL, 0, 0)

GtkWidget *startest_panel_new(App *a)
{
    GtkWidget *box = gtk_vbox_new(FALSE, 6);
    gtk_container_set_border_width(GTK_CONTAINER(box), 4);

    /* las imágenes */
    GtkWidget *t = gtk_table_new(6, 2, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(t), 4);
    gtk_table_set_row_spacings(GTK_TABLE(t), 2);
    const char *names[2] = { N_("Extrafocal"), N_("Intrafocal") };
    GtkFileFilter *ff = gtk_file_filter_new();
    gtk_file_filter_set_name(ff, _("Imágenes y videos SER"));
    static const char *PAT[] = { "*.png", "*.jpg", "*.jpeg", "*.tif", "*.tiff", "*.bmp", "*.fit", "*.fits", "*.fts", "*.ser",
                                 "*.PNG", "*.JPG", "*.JPEG", "*.TIF", "*.TIFF", "*.BMP", "*.FIT", "*.FITS", "*.FTS", "*.SER" };
    for (size_t i = 0; i < G_N_ELEMENTS(PAT); i++) gtk_file_filter_add_pattern(ff, PAT[i]);
    for (int k = 0; k < 2; k++) {
        ATT(t, lab(_(names[k])), 0, 1, 2 * k);
        a->st_file[k] = gtk_file_chooser_button_new(_(names[k]), GTK_FILE_CHOOSER_ACTION_OPEN);
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(a->st_file[k]), ff);
        GtkFileFilter *all = gtk_file_filter_new();
        gtk_file_filter_set_name(all, _("Todos los archivos"));
        gtk_file_filter_add_pattern(all, "*");
        gtk_file_chooser_add_filter(GTK_FILE_CHOOSER(a->st_file[k]), all);
        gtk_file_chooser_set_filter(GTK_FILE_CHOOSER(a->st_file[k]), ff);
        gtk_file_chooser_button_set_width_chars(GTK_FILE_CHOOSER_BUTTON(a->st_file[k]), 16);
        CONNECT(a->st_file[k], "file-set", on_file);
        ATT(t, a->st_file[k], 1, 2, 2 * k);
        a->st_file_info[k] = note();
        ATT(t, a->st_file_info[k], 0, 2, 2 * k + 1);
    }
    ATT(t, lab(_("Canal")), 0, 1, 4);
    a->st_channel = gtk_combo_box_new_text();
    const char *ch[4] = { N_("rojo"), N_("verde"), N_("azul"), N_("promedio") };
    for (int k = 0; k < 4; k++) gtk_combo_box_append_text(GTK_COMBO_BOX(a->st_channel), _(ch[k]));
    gtk_widget_set_tooltip_text(a->st_channel, _("El canal de las imágenes en color (y de las matrices de Bayer). El verde es el "
                                                 "más nítido en un acromático."));
    CONNECT(a->st_channel, "changed", on_param);
    ATT(t, a->st_channel, 1, 2, 4);
    GtkWidget *n = note();
    gtk_label_set_markup(GTK_LABEL(n), _("<small>PNG (8 o 16 bits), JPG, TIFF, FITS, o un video SER corto de cada lado, que se "
                                         "apila como en la app Star Test. La estrella cerca del centro, el disco entero y sin "
                                         "saturar.</small>"));
    ATT(t, n, 0, 2, 5);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Imágenes"), t), FALSE, FALSE, 0);

    /* la cámara y la luz */
    t = gtk_table_new(6, 2, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(t), 4);
    gtk_table_set_row_spacings(GTK_TABLE(t), 2);
    ATT(t, lab(_("Píxel")), 0, 1, 0);
    a->st_pixel = spin(0, 30, 0.01, 2);
    gtk_widget_set_tooltip_text(a->st_pixel, _("El tamaño del píxel de la cámara (sale del instrumento si lo tiene)"));
    CONNECT(a->st_pixel, "value-changed", on_param);
    ATT(t, with_unit(a->st_pixel, "µm"), 1, 2, 0);
    ATT(t, lab(_("Barlow")), 0, 1, 1);
    a->st_barlow = spin(0.2, 10, 0.1, 2);
    gtk_widget_set_tooltip_text(a->st_barlow, _("La amplificación delante de la cámara (Barlow, Powermate, reductor); 1 en foco primario"));
    CONNECT(a->st_barlow, "value-changed", on_param);
    ATT(t, with_unit(a->st_barlow, "×"), 1, 2, 1);
    ATT(t, lab(_("Longitud de onda")), 0, 1, 2);
    a->st_lambda = spin(380, 1000, 10, 0);
    gtk_widget_set_tooltip_text(a->st_lambda, _("La del filtro, o 540 nm para el verde de una cámara color"));
    CONNECT(a->st_lambda, "value-changed", on_param);
    ATT(t, with_unit(a->st_lambda, "nm"), 1, 2, 2);
    a->st_sampling = note();
    ATT(t, a->st_sampling, 0, 2, 3);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Cámara y luz"), t), FALSE, FALSE, 0);

    /* el ajuste */
    t = gtk_table_new(8, 2, FALSE);
    gtk_table_set_col_spacings(GTK_TABLE(t), 4);
    gtk_table_set_row_spacings(GTK_TABLE(t), 2);
    const char *dzn[2] = { N_("Desenfoque extra"), N_("Desenfoque intra") };
    for (int k = 0; k < 2; k++) {
        ATT(t, lab(_(dzn[k])), 0, 1, k);
        a->st_dz[k] = spin(0, 50, 0.05, 2);
        gtk_widget_set_tooltip_text(a->st_dz[k], _("Lo que se movió el enfocador desde el foco, si se midió (0: se deduce del "
                                                   "disco). Solo se usa para comprobar."));
        CONNECT(a->st_dz[k], "value-changed", on_param);
        ATT(t, with_unit(a->st_dz[k], "mm"), 1, 2, k);
    }
    a->st_sym = gtk_check_button_new_with_mnemonic(_("El _mismo desenfoque en las dos"));
    CONNECT(a->st_sym, "toggled", on_param);
    ATT(t, a->st_sym, 0, 2, 2);
    a->st_gamma = gtk_check_button_new_with_mnemonic(_("Ajustar la _gamma de la cámara"));
    CONNECT(a->st_gamma, "toggled", on_param);
    ATT(t, a->st_gamma, 0, 2, 3);
    a->st_z37 = gtk_check_button_new_with_mnemonic(_("Ajustar la esférica 3.ª (Z37)"));
    CONNECT(a->st_z37, "toggled", on_param);
    ATT(t, a->st_z37, 0, 2, 4);
    a->st_run = gtk_button_new_with_mnemonic(_("_Analizar"));
    gtk_button_set_image(GTK_BUTTON(a->st_run), gtk_image_new_from_stock(GTK_STOCK_EXECUTE, GTK_ICON_SIZE_BUTTON));
    CONNECT(a->st_run, "clicked", on_run);
    a->st_cancel = gtk_button_new_from_stock(GTK_STOCK_CANCEL);
    CONNECT(a->st_cancel, "clicked", on_cancel);
    GtkWidget *hb = gtk_hbox_new(TRUE, 4);
    gtk_box_pack_start(GTK_BOX(hb), a->st_run, TRUE, TRUE, 0);
    gtk_box_pack_start(GTK_BOX(hb), a->st_cancel, TRUE, TRUE, 0);
    gtk_table_attach(GTK_TABLE(t), hb, 0, 2, 5, 6, GTK_FILL, GTK_FILL, 0, 4);
    a->st_progress = gtk_progress_bar_new();
    ATT(t, a->st_progress, 0, 2, 6);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Ajuste"), t), FALSE, FALSE, 0);

    /* el resultado */
    GtkWidget *v = gtk_vbox_new(FALSE, 4);
    a->st_result = note();
    gtk_label_set_selectable(GTK_LABEL(a->st_result), TRUE);
    gtk_widget_set_can_focus(a->st_result, FALSE);
    gtk_box_pack_start(GTK_BOX(v), a->st_result, FALSE, FALSE, 0);
    a->st_coma = gtk_check_button_new_with_mnemonic(_("Cifras principales _con la coma"));
    gtk_widget_set_tooltip_text(a->st_coma, _("La coma suele ser de colimación, no de la óptica: por eso, si no se marca, el "
                                              "Strehl y el RMS principales van sin ella."));
    CONNECT(a->st_coma, "toggled", on_coma);
    gtk_box_pack_start(GTK_BOX(v), a->st_coma, FALSE, FALSE, 0);
    a->st_sim_btn = gtk_button_new_with_mnemonic(_("_Simular con estas aberraciones"));
    gtk_widget_set_tooltip_text(a->st_sim_btn, _("Una simulación de difracción nueva con el telescopio y las aberraciones "
                                                 "medidas, para mover cada una y ver qué cambia"));
    CONNECT(a->st_sim_btn, "clicked", on_new_sim);
    gtk_box_pack_start(GTK_BOX(v), a->st_sim_btn, FALSE, FALSE, 0);
    gtk_box_pack_start(GTK_BOX(box), frame(_("Resultado"), v), FALSE, FALSE, 0);

    GtkWidget *sc = gtk_scrolled_window_new(NULL, NULL);
    gtk_scrolled_window_set_policy(GTK_SCROLLED_WINDOW(sc), GTK_POLICY_NEVER, GTK_POLICY_AUTOMATIC);
    gtk_scrolled_window_add_with_viewport(GTK_SCROLLED_WINDOW(sc), box);
    gtk_viewport_set_shadow_type(GTK_VIEWPORT(gtk_bin_get_child(GTK_BIN(sc))), GTK_SHADOW_NONE);
    return sc;
}
