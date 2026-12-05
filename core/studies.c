/* Telescopium — los estudios (ver studies.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "studies.h"
#include "gettext.h"
#include "json.h"
#include "jsonw.h"
#include "scopes.h"
#include "rtio.h"

#include <dirent.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

const char *const TS_STUDY_KEYS[TS_STUDY_N] = { "simulation", "startest", "seeing", "system" };
const char *const TS_STUDY_GROUPS[TS_STUDY_N] = { N_("Simulaciones ópticas"), N_("Star tests"), N_("Seeing"),
                                                  N_("Sistemas ópticos") };
const char *const TS_STUDY_NAMES[TS_STUDY_N] = { N_("Simulación de difracción"), N_("Prueba de star test"),
                                                 N_("Medición de seeing"), N_("Sistema óptico") };

const char *ts_studies_dir(void)
{
    static char dir[1024];
    const char *x = getenv("XDG_DATA_HOME"), *home = getenv("HOME");
    if (x && x[0] == '/') snprintf(dir, sizeof dir, "%s/telescopium/estudios", x);
    else snprintf(dir, sizeof dir, "%s/.local/share/telescopium/estudios", home ? home : ".");
    return dir;
}

void ts_study_paths(const TsStudy *s, char *json, char *thumb, char *dir, size_t n)
{
    const char *d = ts_studies_dir();
    if (json) snprintf(json, n, "%s/%s.json", d, s->id);
    if (thumb) snprintf(thumb, n, "%s/%s.png", d, s->id);
    if (dir) snprintf(dir, n, "%s/%s", d, s->id);
}

static void seeing_defaults(TsSeeing *g, const TsScope *sc);

void ts_study_new(TsStudy *s, int kind, const TsScope *scope)
{
    memset(s, 0, sizeof *s);
    s->kind = kind >= 0 && kind < TS_STUDY_N ? kind : TS_STUDY_SIM;
    time_t t = time(NULL);
    struct tm tm;
    localtime_r(&t, &tm);
    static unsigned seq;
    unsigned r = (unsigned)(t ^ (getpid() << 8)) + 7919u * ++seq;
    char stamp[20];
    strftime(stamp, sizeof stamp, "%Y%m%d-%H%M%S", &tm);
    snprintf(s->id, sizeof s->id, "%s-%04x", stamp, r & 0xffff);
    strftime(s->created, sizeof s->created, "%Y-%m-%d %H:%M", &tm);
    if (scope) s->scope = *scope;
    else ts_scope_init(&s->scope);
    s->lambda_nm = 550;
    ts_aberr_zero(&s->ab);
    ts_cond_default(&s->cond);
    s->defocus = 5;
    s->strehl = s->rms = s->seeing = NAN;
    s->st.channel = TS_CH_G;
    s->st.pixel_um = s->scope.pixel_um;
    s->st.barlow = 1;
    s->st.fit_gamma = 1;
    s->st.fit_z37 = 1;
    seeing_defaults(&s->see, &s->scope);
    rt_system_init(&s->sys);
    s->sys_template = RT_T_DOUBLET;
    s->sys_D = s->scope.aperture;
    s->sys_F = s->scope.focal;
}

static void seeing_defaults(TsSeeing *g, const TsScope *sc)
{
    memset(g, 0, sizeof *g);
    g->channel = TS_CH_G;
    g->pixel_um = sc ? sc->pixel_um : 0;
    g->barlow = 1;
    g->lat = g->lon = NAN;
    g->L0 = 25;
    g->rejection = 3;
    g->deg = 2;
    g->axis = SE_AXIS_AUTO;
    g->drift_scale = SE_SCALE_AUTO;
}

double ts_seeing_scale(const TsStudy *s)
{
    if (s->see.scale_as > 0) return s->see.scale_as;
    double f = s->scope.focal * (s->see.barlow > 0 ? s->see.barlow : 1);
    return s->see.pixel_um > 0 && f > 0 ? s->see.pixel_um * 1e-3 / f * 206264.806 : 0;
}

void ts_seeing_opts(const TsStudy *s, TsSeeOpts *o)
{
    const TsSeeing *g = &s->see;
    ts_see_opts_default(o);
    o->D_mm = s->scope.aperture;
    o->lambda_nm = s->lambda_nm > 0 ? s->lambda_nm : 550;
    o->scale_as = ts_seeing_scale(s);
    o->exp_ms = g->exp_ms;
    o->fps = g->fps;
    o->altitude = g->altitude;
    o->lat = g->lat;
    o->lon = g->lon;
    o->L0 = g->L0;
    o->rejection = g->rejection;
    o->hp_sec = g->hp_sec;
    o->from_s = g->from_s > 0 ? g->from_s : NAN;
    o->to_s = g->to_s > 0 ? g->to_s : NAN;
    o->deg = g->deg > 0 ? g->deg : 2;
    o->axis = g->axis;
    o->drift_scale = g->drift_scale;
    o->channel = g->channel;
    snprintf(o->star, sizeof o->star, "%s", g->star);
}

/* seeing.bin: «TSSEE1», y por cada arreglo: una etiqueta de 4 letras, la cantidad (int32) y los float */
static void put_arr(FILE *f, const char *tag, const float *a, int32_t n)
{
    if (!a || n <= 0) return;
    fwrite(tag, 1, 4, f);
    fwrite(&n, sizeof n, 1, f);
    fwrite(a, sizeof(float), (size_t)n, f);
}

int ts_seeing_save_plot(const TsStudy *s, const TsSeePlot *p)
{
    char d[1100], path[1200];
    ts_study_paths(s, NULL, NULL, d, sizeof d);
    snprintf(path, sizeof path, "%s/seeing.bin", d);
    ts_mkdirs_for(path);
    FILE *f = ts_open_tmp(path);
    if (!f) return 0;
    fwrite("TSSEE1\n", 1, 8, f);
    int32_t nv = p->nv, nsf = p->nsf, np = p->npsd, ns = p->nstack * p->nstack, nm = p->nmtf;
    put_arr(f, "time", p->t, nv); put_arr(f, "posx", p->x, nv); put_arr(f, "posy", p->y, nv);
    put_arr(f, "trnx", p->xt, nv); put_arr(f, "trny", p->yt, nv); put_arr(f, "flux", p->flux, nv);
    put_arr(f, "strl", p->strehl, nv);
    put_arr(f, "sftu", p->sf_tau, nsf); put_arr(f, "sfdm", p->sf_D, nsf); put_arr(f, "sfmo", p->sf_model, nsf);
    put_arr(f, "psdf", p->psd_f, np); put_arr(f, "psdp", p->psd_P, np); put_arr(f, "psdx", p->psd_Px, np);
    put_arr(f, "psdy", p->psd_Py, np);
    put_arr(f, "stsa", p->saa, ns); put_arr(f, "stle", p->le, ns);
    put_arr(f, "mtff", p->mtf_f, nm); put_arr(f, "mtfs", p->mtf_saa, nm); put_arr(f, "mtfl", p->mtf_le, nm);
    return ts_commit(f, path);
}

int ts_seeing_load_plot(const TsStudy *s, TsSeePlot *p)
{
    memset(p, 0, sizeof *p);
    char d[1100], path[1200], magic[8];
    ts_study_paths(s, NULL, NULL, d, sizeof d);
    snprintf(path, sizeof path, "%s/seeing.bin", d);
    FILE *f = fopen(path, "rb");
    if (!f) return 0;
    if (fread(magic, 1, 8, f) != 8 || memcmp(magic, "TSSEE1\n", 8)) { fclose(f); return 0; }
    static const char *const TAGS[] = { "time", "posx", "posy", "trnx", "trny", "flux", "strl", "sftu", "sfdm", "sfmo",
                                        "psdf", "psdp", "psdx", "psdy", "stsa", "stle", "mtff", "mtfs", "mtfl" };
    float **dst[] = { &p->t, &p->x, &p->y, &p->xt, &p->yt, &p->flux, &p->strehl, &p->sf_tau, &p->sf_D, &p->sf_model,
                      &p->psd_f, &p->psd_P, &p->psd_Px, &p->psd_Py, &p->saa, &p->le, &p->mtf_f, &p->mtf_saa, &p->mtf_le };
    int *cnt[] = { &p->nv, &p->nv, &p->nv, &p->nv, &p->nv, &p->nv, &p->nv, &p->nsf, &p->nsf, &p->nsf,
                   &p->npsd, &p->npsd, &p->npsd, &p->npsd, &p->nstack, &p->nstack, &p->nmtf, &p->nmtf, &p->nmtf };
    char tag[4];
    int32_t n;
    int ok = 1;
    while (fread(tag, 1, 4, f) == 4 && fread(&n, sizeof n, 1, f) == 1) {
        if (n <= 0 || n > 50000000) { ok = 0; break; }
        float *a = malloc(sizeof(float) * (size_t)n);
        if (!a || fread(a, sizeof(float), (size_t)n, f) != (size_t)n) { free(a); ok = 0; break; }
        int k = -1;
        for (size_t q = 0; q < sizeof TAGS / sizeof TAGS[0]; q++) if (!memcmp(tag, TAGS[q], 4)) k = (int)q;
        if (k < 0 || *dst[k]) { free(a); continue; }
        *dst[k] = a;
        *cnt[k] = (k == 14 || k == 15) ? (int)lround(sqrt((double)n)) : n;
    }
    fclose(f);
    if (!ok) ts_see_plot_free(p);
    return ok;
}

static const char *const AXIS_KEYS[5] = { "auto", "both", "minor", "x", "y" };
static const char *const DSCALE_KEYS[3] = { "auto", "yes", "no" };

static void write_seeing(JW *w, const TsSeeing *g)
{
    jw_obj(w, "seeing");
    jw_str(w, "video", g->video);
    jw_str(w, "channel", (const char *[]){ "red", "green", "blue", "mean" }[g->channel & 3]);
    jw_num(w, "pixel_um", g->pixel_um);
    jw_num(w, "barlow", g->barlow);
    jw_num(w, "scale_arcsec_px", g->scale_as);
    jw_num(w, "fps", g->fps);
    jw_num(w, "exposure_ms", g->exp_ms);
    jw_str(w, "star", g->star);
    jw_num(w, "altitude_deg", g->altitude);
    jw_str(w, "site", g->site);
    jw_num(w, "lat", g->lat);
    jw_num(w, "lon", g->lon);
    jw_obj(w, "options");
    jw_num(w, "L0_m", g->L0);
    jw_num(w, "rejection_sigma", g->rejection);
    jw_num(w, "high_pass_s", g->hp_sec);
    jw_num(w, "from_s", g->from_s);
    jw_num(w, "to_s", g->to_s);
    jw_int(w, "drift_degree", g->deg);
    jw_str(w, "axis", AXIS_KEYS[g->axis >= 0 && g->axis < 5 ? g->axis : 0]);
    jw_str(w, "drift_scale", DSCALE_KEYS[g->drift_scale >= 0 && g->drift_scale < 3 ? g->drift_scale : 0]);
    jw_close_obj(w);
    if (g->done) {
        const TsSeeResult *r = &g->res;
        jw_obj(w, "result");
        jw_str(w, "date", g->date);
        jw_int(w, "frames", r->N);
        jw_int(w, "valid_frames", r->nvalid);
        jw_num(w, "fps", r->fps);
        jw_num(w, "duration_s", r->duration);
        jw_int(w, "times", r->times);
        jw_num(w, "scale_arcsec_px", r->scale_as);
        jw_num(w, "scale_nominal_arcsec_px", r->scale_nominal);
        jw_bool(w, "scale_from_drift", r->scale_from_drift);
        jw_int(w, "tracking", r->tracking);
        jw_num(w, "lambda_over_d_px", r->lod_px);
        jw_num(w, "aperture_px", r->r_ap);
        jw_num(w, "saturated_pct", r->sat_pct);
        jw_num(w, "start_jd", r->start_jd);
        jw_str(w, "star", r->star);
        jw_num(w, "star_dec", r->star_dec);
        jw_num(w, "altitude_calc_deg", r->alt_calc);
        jw_num(w, "altitude_deg", r->altitude);
        jw_arr(w, "excluded_s");
        for (int k = 0; k < r->nexcl; k++) { jw_arr(w, NULL); jw_num(w, NULL, r->excl[k][0]); jw_num(w, NULL, r->excl[k][1]); jw_close_arr(w); }
        jw_close_arr(w);
        jw_num(w, "drift_x_arcsec_s", r->vdx);
        jw_num(w, "drift_y_arcsec_s", r->vdy);
        jw_num(w, "sigma_x_arcsec", r->sigma_x);
        jw_num(w, "sigma_y_arcsec", r->sigma_y);
        jw_num(w, "sigma_used_arcsec", r->sigma_used);
        jw_num(w, "sigma_raw_arcsec", r->sigma_raw);
        jw_num(w, "centroid_noise_arcsec", r->noise_as);
        jw_num(w, "anisotropy", r->aniso);
        jw_num(w, "angle_min_deg", r->ang_min);
        jw_int(w, "axis_used", r->axis_used);
        jw_bool(w, "drift_axis", r->drift_axis);
        jw_num(w, "kurtosis", r->kurt);
        jw_int(w, "rejected", r->nrej);
        jw_num(w, "K_Gtilt", r->K);
        jw_num(w, "model_variance_fraction", r->frac_model);
        jw_num(w, "r0_A_m", r->r0_A);
        jw_num(w, "r0_B_m", r->r0_B);
        jw_num(w, "r0_C_m", r->r0_C);
        jw_num(w, "r0_D_long_m", r->r0_Dle);
        jw_num(w, "r0_D_short_m", r->r0_Dse);
        jw_num(w, "r0_B_lo_m", r->r0_B_lo);
        jw_num(w, "r0_B_hi_m", r->r0_B_hi);
        jw_num(w, "V_ms", r->V);
        jw_num(w, "V_fit_ms", r->V_fit);
        jw_num(w, "nugget_px2", r->nug);
        jw_bool(w, "V_undetermined", r->v_limit);
        jw_num(w, "sf_rms", r->sf_rms);
        jw_num(w, "r0_m", r->r0);
        jw_num(w, "r0_500_m", r->r0_500);
        jw_num(w, "seeing_lambda_arcsec", r->eps_lam);
        jw_num(w, "seeing_500_arcsec", r->eps_500);
        jw_num(w, "r0_500_zenith_m", r->r0_500z);
        jw_num(w, "seeing_500_zenith_arcsec", r->eps_500z);
        jw_num(w, "tau0_s", r->tau0);
        jw_num(w, "tau0_500_s", r->tau0_500);
        jw_num(w, "tau0_500_zenith_s", r->tau0_500z);
        jw_int(w, "antoniadi", r->antoniadi);
        jw_int(w, "pickering", r->pickering);
        jw_num(w, "D_over_r0", r->D_r0);
        jw_num(w, "strehl_median", r->strehl_med);
        jw_num(w, "strehl_p90", r->strehl_p90);
        jw_num(w, "strehl_frac_05", r->strehl_f05);
        jw_arr(w, "vibrations_hz");
        for (int k = 0; k < r->nvib; k++) jw_num(w, NULL, r->vib[k]);
        jw_close_arr(w);
        jw_arr(w, "warnings");
        for (int k = 0; k < r->nwarn; k++) jw_str(w, NULL, r->warn[k]);
        jw_close_arr(w);
        jw_close_obj(w);
    }
    jw_close_obj(w);
}

static double jn_or(const JVal *v, double d) { return json_is(v, J_NUM) ? v->num : d; }

static void read_seeing(const JVal *o, TsSeeing *g)
{
    if (!o) return;
    snprintf(g->video, sizeof g->video, "%s", json_str(json_get(o, "video"), ""));
    const char *ch = json_str(json_get(o, "channel"), "green");
    g->channel = !strcmp(ch, "red") ? TS_CH_R : !strcmp(ch, "blue") ? TS_CH_B : !strcmp(ch, "mean") ? TS_CH_MEAN : TS_CH_G;
    g->pixel_um = jn_or(json_get(o, "pixel_um"), g->pixel_um);
    g->barlow = jn_or(json_get(o, "barlow"), 1);
    g->scale_as = jn_or(json_get(o, "scale_arcsec_px"), 0);
    g->fps = jn_or(json_get(o, "fps"), 0);
    g->exp_ms = jn_or(json_get(o, "exposure_ms"), 0);
    snprintf(g->star, sizeof g->star, "%s", json_str(json_get(o, "star"), ""));
    g->altitude = jn_or(json_get(o, "altitude_deg"), 0);
    snprintf(g->site, sizeof g->site, "%s", json_str(json_get(o, "site"), ""));
    g->lat = jn_or(json_get(o, "lat"), NAN);
    g->lon = jn_or(json_get(o, "lon"), NAN);
    JVal *op = json_get(o, "options");
    g->L0 = jn_or(json_get(op, "L0_m"), 25);
    g->rejection = jn_or(json_get(op, "rejection_sigma"), 3);
    g->hp_sec = jn_or(json_get(op, "high_pass_s"), 0);
    g->from_s = jn_or(json_get(op, "from_s"), 0);
    g->to_s = jn_or(json_get(op, "to_s"), 0);
    g->deg = (int)jn_or(json_get(op, "drift_degree"), 2);
    const char *ax = json_str(json_get(op, "axis"), "auto"), *ds = json_str(json_get(op, "drift_scale"), "auto");
    for (int k = 0; k < 5; k++) if (!strcmp(ax, AXIS_KEYS[k])) g->axis = k;
    for (int k = 0; k < 3; k++) if (!strcmp(ds, DSCALE_KEYS[k])) g->drift_scale = k;
    JVal *r = json_get(o, "result");
    if (!r) return;
    TsSeeResult *s = &g->res;
    memset(s, 0, sizeof *s);
    g->done = 1;
    s->ok = 1;
    snprintf(g->date, sizeof g->date, "%s", json_str(json_get(r, "date"), ""));
#define GN(key, field, d) s->field = jn_or(json_get(r, key), d)
#define GI(key, field, d) s->field = (int)jn_or(json_get(r, key), d)
    GI("frames", N, 0); GI("valid_frames", nvalid, 0); GN("fps", fps, 0); GN("duration_s", duration, NAN); GI("times", times, 0);
    GN("scale_arcsec_px", scale_as, 0); GN("scale_nominal_arcsec_px", scale_nominal, 0);
    s->scale_from_drift = json_bool(json_get(r, "scale_from_drift"), 0);
    GI("tracking", tracking, -1); GN("lambda_over_d_px", lod_px, 0); GN("aperture_px", r_ap, 0); GN("saturated_pct", sat_pct, 0);
    GN("start_jd", start_jd, 0);
    snprintf(s->star, sizeof s->star, "%s", json_str(json_get(r, "star"), ""));
    GN("star_dec", star_dec, NAN); GN("altitude_calc_deg", alt_calc, NAN); GN("altitude_deg", altitude, 0);
    JVal *ex = json_get(r, "excluded_s");
    for (int k = 0; k < json_len(ex) && s->nexcl < SE_MAXEXCL; k++) {
        s->excl[s->nexcl][0] = jn_or(json_at(json_at(ex, k), 0), 0);
        s->excl[s->nexcl][1] = jn_or(json_at(json_at(ex, k), 1), 0);
        s->nexcl++;
    }
    GN("drift_x_arcsec_s", vdx, NAN); GN("drift_y_arcsec_s", vdy, NAN);
    GN("sigma_x_arcsec", sigma_x, NAN); GN("sigma_y_arcsec", sigma_y, NAN); GN("sigma_used_arcsec", sigma_used, NAN);
    GN("sigma_raw_arcsec", sigma_raw, NAN); GN("centroid_noise_arcsec", noise_as, NAN); GN("anisotropy", aniso, 1);
    GN("angle_min_deg", ang_min, 0); GI("axis_used", axis_used, SE_AXIS_BOTH);
    s->drift_axis = json_bool(json_get(r, "drift_axis"), 0);
    GN("kurtosis", kurt, 0); GI("rejected", nrej, 0); GN("K_Gtilt", K, NAN); GN("model_variance_fraction", frac_model, NAN);
    GN("r0_A_m", r0_A, NAN); GN("r0_B_m", r0_B, NAN); GN("r0_C_m", r0_C, NAN); GN("r0_D_long_m", r0_Dle, NAN);
    GN("r0_D_short_m", r0_Dse, NAN); GN("r0_B_lo_m", r0_B_lo, NAN); GN("r0_B_hi_m", r0_B_hi, NAN);
    GN("V_ms", V, NAN); GN("V_fit_ms", V_fit, NAN); GN("nugget_px2", nug, NAN);
    s->v_limit = json_bool(json_get(r, "V_undetermined"), 0);
    GN("sf_rms", sf_rms, NAN); GN("r0_m", r0, NAN); GN("r0_500_m", r0_500, NAN); GN("seeing_lambda_arcsec", eps_lam, NAN);
    GN("seeing_500_arcsec", eps_500, NAN); GN("r0_500_zenith_m", r0_500z, NAN); GN("seeing_500_zenith_arcsec", eps_500z, NAN);
    GN("tau0_s", tau0, NAN); GN("tau0_500_s", tau0_500, NAN); GN("tau0_500_zenith_s", tau0_500z, NAN);
    GI("antoniadi", antoniadi, 0); GI("pickering", pickering, 0); GN("D_over_r0", D_r0, NAN);
    GN("strehl_median", strehl_med, NAN); GN("strehl_p90", strehl_p90, NAN); GN("strehl_frac_05", strehl_f05, NAN);
#undef GN
#undef GI
    JVal *vb = json_get(r, "vibrations_hz");
    for (int k = 0; k < json_len(vb) && k < 3; k++) s->vib[s->nvib++] = jn_or(json_at(vb, k), 0);
    JVal *wa = json_get(r, "warnings");
    for (int k = 0; k < json_len(wa) && s->nwarn < SE_MAXWARN; k++)
        snprintf(s->warn[s->nwarn++], sizeof s->warn[0], "%s", json_str(json_at(wa, k), ""));
}

const TsStStats *ts_startest_headline(const TsStudy *s)
{
    return &s->st.res.nocoma;
}

double ts_startest_pixel(const TsStudy *s)
{
    return s->st.pixel_um / (s->st.barlow > 0 ? s->st.barlow : 1);
}

void ts_startest_opts(const TsStudy *s, TsStOpts *o)
{
    ts_st_opts_default(o);
    o->aperture = s->scope.aperture;
    o->focal = s->scope.focal;
    o->obstruction = s->scope.obstruction;
    o->lambda_nm = s->lambda_nm > 0 ? s->lambda_nm : 540;
    o->pixel_um = ts_startest_pixel(s);
    o->dz_extra_mm = s->st.dz_extra_mm;
    o->dz_intra_mm = s->st.dz_intra_mm;
    o->sym_defocus = s->st.sym_defocus;
    o->fit_gamma = s->st.fit_gamma;
    o->fit_z37 = s->st.fit_z37;
    o->star_distance_m = s->st.star_distance_m;
    /* la esférica de la distancia se calcula para el espejo parabólico de un newtoniano */
    o->mirror_focal_mm = s->scope.type == TS_NEWTON ? s->scope.focal : 0;
}

void ts_startest_to_aberr(const TsStResult *r, int with_coma, TsAberr *ab)
{
    ts_aberr_zero(ab);
    /* W = w·ρ² = w/(2√3)·Z4 + constante */
    ab->c[TS_AB_DEFOCUS] = r->w_best / (2 * sqrt(3.0));
    ab->c[TS_AB_SPHERICAL] = ts_st_z(r, 11);
    ab->c[TS_AB_SPHERICAL2] = ts_st_z(r, 22);
    ab->c[TS_AB_SPHERICAL3] = ts_st_z(r, 37);
    /* Z6 = √6ρ²cos2θ, Z5 = √6ρ²sin2θ: A·cos 2(θ − α) con A = hypot, α = atan2(Z5, Z6)/2 (y así coma y trébol) */
    double z5 = ts_st_z(r, 5), z6 = ts_st_z(r, 6), z7 = ts_st_z(r, 7), z8 = ts_st_z(r, 8), z9 = ts_st_z(r, 9), z10 = ts_st_z(r, 10);
    ab->c[TS_AB_ASTIG] = hypot(z5, z6);
    ab->angle[TS_AB_ASTIG] = atan2(z5, z6) / 2 * 180 / M_PI;
    ab->c[TS_AB_COMA] = with_coma ? hypot(z7, z8) : 0;
    ab->angle[TS_AB_COMA] = atan2(z7, z8) * 180 / M_PI;
    ab->c[TS_AB_TREFOIL] = hypot(z9, z10);
    ab->angle[TS_AB_TREFOIL] = atan2(z9, z10) / 3 * 180 / M_PI;
}

static void images_path(const TsStudy *s, char *p, size_t n)
{
    char d[1100];
    ts_study_paths(s, NULL, NULL, d, sizeof d);
    snprintf(p, n, "%s/ajuste.bin", d);
}

/* «TSFIT1», el lado (int32) y las cuatro imágenes en float de la máquina */
int ts_startest_save_images(const TsStudy *s, const TsStResult *r)
{
    if (!r->dex || !r->din || !r->mex || !r->min || r->crop < 1) return 0;
    char p[1200];
    images_path(s, p, sizeof p);
    ts_mkdirs_for(p);
    FILE *f = ts_open_tmp(p);
    if (!f) return 0;
    int32_t c = r->crop;
    size_t n = (size_t)c * c;
    fwrite("TSFIT1\n", 1, 8, f);
    fwrite(&c, sizeof c, 1, f);
    const float *im[4] = { r->dex, r->din, r->mex, r->min };
    for (int k = 0; k < 4; k++) fwrite(im[k], sizeof(float), n, f);
    return ts_commit(f, p);
}

int ts_startest_load_images(const TsStudy *s, TsStResult *r)
{
    char p[1200], magic[8];
    images_path(s, p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) return 0;
    int32_t c = 0;
    int ok = fread(magic, 1, 8, f) == 8 && !memcmp(magic, "TSFIT1\n", 8) && fread(&c, sizeof c, 1, f) == 1 && c > 0 &&
             c <= 4096 && (!r->crop || c == r->crop);
    float **im[4] = { &r->dex, &r->din, &r->mex, &r->min };
    size_t n = (size_t)c * c;
    for (int k = 0; k < 4 && ok; k++) {
        *im[k] = malloc(sizeof(float) * n);
        ok = *im[k] && fread(*im[k], sizeof(float), n, f) == n;
    }
    fclose(f);
    if (!ok) { free(r->dex); free(r->din); free(r->mex); free(r->min); r->dex = r->din = r->mex = r->min = NULL; return 0; }
    r->crop = c;
    return 1;
}

static void write_stats(JW *w, const char *key, const TsStStats *s)
{
    jw_obj(w, key);
    jw_num(w, "strehl", s->strehl);
    jw_num(w, "marechal", s->marechal);
    jw_num(w, "rms_waves", s->rms);
    jw_num(w, "pv_waves", s->pv);
    jw_close_obj(w);
}

static void read_stats(const JVal *o, TsStStats *s)
{
    s->strehl = json_num(json_get(o, "strehl"), NAN);
    s->marechal = json_num(json_get(o, "marechal"), NAN);
    s->rms = json_num(json_get(o, "rms_waves"), NAN);
    s->pv = json_num(json_get(o, "pv_waves"), NAN);
}

static const char *const CH_KEYS[4] = { "red", "green", "blue", "mean" };

static void write_startest(JW *w, const TsStarTest *t)
{
    jw_obj(w, "startest");
    jw_obj(w, "files");
    jw_str(w, "extra", t->extra);
    jw_str(w, "intra", t->intra);
    jw_close_obj(w);
    jw_str(w, "channel", CH_KEYS[t->channel & 3]);
    jw_num(w, "pixel_um", t->pixel_um);
    jw_num(w, "barlow", t->barlow);
    jw_num(w, "defocus_extra_mm", t->dz_extra_mm);
    jw_num(w, "defocus_intra_mm", t->dz_intra_mm);
    jw_num(w, "star_distance_m", t->star_distance_m);
    jw_obj(w, "options");
    jw_bool(w, "symmetric_defocus", t->sym_defocus);
    jw_bool(w, "fit_gamma", t->fit_gamma);
    jw_bool(w, "fit_z37", t->fit_z37);
    jw_close_obj(w);
    jw_obj(w, "stacking");
    jw_str(w, "extra", t->stack_extra);
    jw_str(w, "intra", t->stack_intra);
    jw_close_obj(w);
    if (t->done) {
        const TsStResult *r = &t->res;
        jw_obj(w, "result");
        jw_str(w, "date", t->date);
        jw_int(w, "bin", r->bin);
        jw_int(w, "crop", r->crop);
        jw_int(w, "grid", r->ng);
        jw_num(w, "fratio", r->N);
        jw_num(w, "pixel_eff_um", r->pix_eff);
        jw_num(w, "pupil_radius_px", r->R0);
        jw_num(w, "sampling", r->q);
        jw_num(w, "disk_extra_px", r->disk_extra);
        jw_num(w, "disk_intra_px", r->disk_intra);
        jw_num(w, "defocus_extra_mm", r->dz_extra);
        jw_num(w, "defocus_intra_mm", r->dz_intra);
        jw_num(w, "w20_extra_start", r->w20e0);
        jw_num(w, "w20_intra_start", r->w20i0);
        jw_obj(w, "parameters");
        for (int k = 0; k < ST_NP; k++) {
            char key[32];
            if (k < 9) snprintf(key, sizeof key, "%s", (const char *[]){ "w20_extra", "w20_intra", "dx_extra", "dy_extra", "dx_intra",
                                                                          "dy_intra", "blur", "scale", "gamma" }[k]);
            else snprintf(key, sizeof key, "Z%d", ST_ZKEYS[k - 9]);
            jw_arr(w, key);
            jw_num(w, NULL, r->p[k]);
            jw_num(w, NULL, r->sig[k]);
            jw_close_arr(w);
        }
        jw_close_obj(w);
        jw_num(w, "residual", r->residual);
        jw_num(w, "focal_effective_mm", r->focal_eff);
        jw_num(w, "spherical_distance_waves", r->sa_distance);
        jw_bool(w, "spherical_distance_removed", r->sa_removed);
        jw_int(w, "evaluations", r->nfev);
        write_stats(w, "all", &r->all);
        write_stats(w, "without_coma", &r->nocoma);
        write_stats(w, "without_coma_astigmatism", &r->nocoma_astig);
        jw_num(w, "best_focus_waves", r->w_best);
        jw_arr(w, "rms_range");
        jw_num(w, NULL, r->rms_lo);
        jw_num(w, NULL, r->rms_hi);
        jw_close_arr(w);
        jw_arr(w, "strehl_range");
        jw_num(w, NULL, r->st_lo);
        jw_num(w, NULL, r->st_hi);
        jw_close_arr(w);
        jw_arr(w, "warnings");
        for (int k = 0; k < r->nwarn; k++) {
            jw_obj(w, NULL);
            jw_int(w, "code", r->warn[k].code);
            jw_num(w, "a", r->warn[k].a);
            jw_num(w, "b", r->warn[k].b);
            jw_num(w, "c", r->warn[k].c);
            jw_str(w, "what", r->warn[k].what);
            jw_close_obj(w);
        }
        jw_close_arr(w);
        jw_close_obj(w);
    }
    jw_close_obj(w);
}

static void read_startest(const JVal *o, TsStarTest *t)
{
    if (!o) return;
    JVal *f = json_get(o, "files");
    snprintf(t->extra, sizeof t->extra, "%s", json_str(json_get(f, "extra"), ""));
    snprintf(t->intra, sizeof t->intra, "%s", json_str(json_get(f, "intra"), ""));
    const char *ch = json_str(json_get(o, "channel"), "green");
    for (int k = 0; k < 4; k++) if (!strcmp(ch, CH_KEYS[k])) t->channel = k;
    t->pixel_um = json_num(json_get(o, "pixel_um"), t->pixel_um);
    t->barlow = json_num(json_get(o, "barlow"), 1);
    t->dz_extra_mm = json_num(json_get(o, "defocus_extra_mm"), 0);
    t->dz_intra_mm = json_num(json_get(o, "defocus_intra_mm"), 0);
    t->star_distance_m = json_num(json_get(o, "star_distance_m"), 0);
    JVal *op = json_get(o, "options");
    t->sym_defocus = json_bool(json_get(op, "symmetric_defocus"), 0);
    t->fit_gamma = json_bool(json_get(op, "fit_gamma"), 1);
    t->fit_z37 = json_bool(json_get(op, "fit_z37"), 1);
    JVal *sk = json_get(o, "stacking");
    snprintf(t->stack_extra, sizeof t->stack_extra, "%s", json_str(json_get(sk, "extra"), ""));
    snprintf(t->stack_intra, sizeof t->stack_intra, "%s", json_str(json_get(sk, "intra"), ""));
    JVal *r = json_get(o, "result");
    if (!r) return;
    TsStResult *s = &t->res;
    t->done = 1;
    s->ok = 1;
    snprintf(t->date, sizeof t->date, "%s", json_str(json_get(r, "date"), ""));
    s->bin = (int)json_num(json_get(r, "bin"), 1);
    s->crop = (int)json_num(json_get(r, "crop"), 0);
    s->ng = (int)json_num(json_get(r, "grid"), 0);
    s->N = json_num(json_get(r, "fratio"), 0);
    s->pix_eff = json_num(json_get(r, "pixel_eff_um"), 0);
    s->R0 = json_num(json_get(r, "pupil_radius_px"), 0);
    s->q = json_num(json_get(r, "sampling"), 0);
    s->disk_extra = json_num(json_get(r, "disk_extra_px"), 0);
    s->disk_intra = json_num(json_get(r, "disk_intra_px"), 0);
    s->dz_extra = json_num(json_get(r, "defocus_extra_mm"), 0);
    s->dz_intra = json_num(json_get(r, "defocus_intra_mm"), 0);
    s->w20e0 = json_num(json_get(r, "w20_extra_start"), 0);
    s->w20i0 = json_num(json_get(r, "w20_intra_start"), 0);
    JVal *p = json_get(r, "parameters");
    static const char *K9[9] = { "w20_extra", "w20_intra", "dx_extra", "dy_extra", "dx_intra", "dy_intra", "blur", "scale", "gamma" };
    for (int k = 0; k < ST_NP; k++) {
        char key[32];
        if (k < 9) snprintf(key, sizeof key, "%s", K9[k]);
        else snprintf(key, sizeof key, "Z%d", ST_ZKEYS[k - 9]);
        JVal *a = json_get(p, key);
        s->p[k] = json_num(json_at(a, 0), 0);
        s->sig[k] = json_num(json_at(a, 1), 0);
    }
    s->residual = json_num(json_get(r, "residual"), NAN);
    s->focal_eff = json_num(json_get(r, "focal_effective_mm"), 0);
    s->sa_distance = json_num(json_get(r, "spherical_distance_waves"), 0);
    s->sa_removed = json_bool(json_get(r, "spherical_distance_removed"), 0);
    s->nfev = (int)json_num(json_get(r, "evaluations"), 0);
    read_stats(json_get(r, "all"), &s->all);
    read_stats(json_get(r, "without_coma"), &s->nocoma);
    read_stats(json_get(r, "without_coma_astigmatism"), &s->nocoma_astig);
    s->w_best = json_num(json_get(r, "best_focus_waves"), 0);
    s->rms_lo = json_num(json_at(json_get(r, "rms_range"), 0), NAN);
    s->rms_hi = json_num(json_at(json_get(r, "rms_range"), 1), NAN);
    s->st_lo = json_num(json_at(json_get(r, "strehl_range"), 0), NAN);
    s->st_hi = json_num(json_at(json_get(r, "strehl_range"), 1), NAN);
    JVal *wa = json_get(r, "warnings");
    for (int k = 0; k < json_len(wa) && s->nwarn < ST_MAXWARN; k++) {
        JVal *x = json_at(wa, k);
        TsStWarn *v = &s->warn[s->nwarn++];
        v->code = (int)json_num(json_get(x, "code"), 0);
        v->a = json_num(json_get(x, "a"), 0);
        v->b = json_num(json_get(x, "b"), 0);
        v->c = json_num(json_get(x, "c"), 0);
        snprintf(v->what, sizeof v->what, "%s", json_str(json_get(x, "what"), ""));
    }
}

static void write_scope(JW *w, const TsScope *s)
{
    jw_obj(w, "instrument");
    jw_str(w, "id", s->id);
    jw_str(w, "name", s->name);
    jw_str(w, "type", TS_TYPE_KEYS[s->type >= 0 && s->type < TS_NTYPES ? s->type : TS_OTHER]);
    jw_num(w, "aperture", s->aperture);
    jw_num(w, "focal", s->focal);
    jw_num(w, "obstruction", s->obstruction);
    jw_int(w, "vanes", s->vanes);
    jw_num(w, "vane_mm", s->vane_mm);
    jw_num(w, "vane_angle", s->vane_angle);
    jw_str(w, "camera", s->camera);
    jw_num(w, "pixel_um", s->pixel_um);
    jw_close_obj(w);
}

static void read_scope(const JVal *o, TsScope *s)
{
    ts_scope_init(s);
    if (!o) return;
    snprintf(s->id, sizeof s->id, "%s", json_str(json_get(o, "id"), ""));
    snprintf(s->name, sizeof s->name, "%s", json_str(json_get(o, "name"), ""));
    s->type = ts_type_from_key(json_str(json_get(o, "type"), "other"));
    s->aperture = json_num(json_get(o, "aperture"), s->aperture);
    s->focal = json_num(json_get(o, "focal"), s->focal);
    s->obstruction = json_num(json_get(o, "obstruction"), 0);
    s->vanes = (int)json_num(json_get(o, "vanes"), 0);
    s->vane_mm = json_num(json_get(o, "vane_mm"), 0);
    s->vane_angle = json_num(json_get(o, "vane_angle"), 0);
    snprintf(s->camera, sizeof s->camera, "%s", json_str(json_get(o, "camera"), ""));
    s->pixel_um = json_num(json_get(o, "pixel_um"), 0);
}

int ts_study_save(const TsStudy *s)
{
    char path[1100];
    ts_study_paths(s, path, NULL, NULL, sizeof path);
    FILE *f = ts_open_tmp(path);
    if (!f) return 0;
    JW w;
    jw_begin(&w, f);
    jw_str(&w, "format", "telescopium-study");
    jw_int(&w, "version", 2);   /* 2: los ángulos y los Zernike como en la imagen intrafocal, y hacia arriba */
    jw_str(&w, "kind", TS_STUDY_KEYS[s->kind]);
    jw_str(&w, "id", s->id);
    jw_str(&w, "name", s->name);
    jw_str(&w, "created", s->created);
    jw_str(&w, "notes", s->notes);
    write_scope(&w, &s->scope);
    jw_num(&w, "lambda_nm", s->lambda_nm);
    if (s->kind == TS_STUDY_SIM) {
        jw_obj(&w, "simulation");
        jw_obj(&w, "aberrations");
        for (int k = 0; k < TS_AB_N; k++) jw_num(&w, TS_AB_KEYS[k], s->ab.c[k]);
        jw_close_obj(&w);
        jw_obj(&w, "angles");
        for (int k = 0; k < TS_AB_N; k++) if (TS_AB_HAS_ANGLE[k]) jw_num(&w, TS_AB_KEYS[k], s->ab.angle[k]);
        jw_close_obj(&w);
        jw_num(&w, "turned_edge_start", s->ab.tde_start);
        jw_num(&w, "star_test_defocus", s->defocus);
        const TsAberr *a = &s->ab;
        jw_obj(&w, "surface");
        jw_num(&w, "zone_pv", a->zone_h);
        jw_num(&w, "zone_radius", a->zone_r);
        jw_num(&w, "zone_width", a->zone_w);
        jw_num(&w, "roughness_rms", a->rough_rms);
        jw_num(&w, "roughness_scale", a->rough_scale);
        jw_int(&w, "roughness_seed", a->rough_seed);
        jw_num(&w, "tube_currents_pv", a->tube_pv);
        jw_num(&w, "tube_currents_angle", a->tube_angle);
        jw_close_obj(&w);
        const TsCond *c = &s->cond;
        jw_obj(&w, "conditions");
        jw_str(&w, "light", TS_SPEC_KEYS[c->spectrum % TS_SPEC_N]);
        jw_bool(&w, "traced_objective", c->design);
        jw_str(&w, "glass1", c->glass1);
        jw_str(&w, "glass2", c->glass2);
        jw_num(&w, "seeing_arcsec", c->seeing);
        jw_str(&w, "exposure", TS_EXP_KEYS[c->exposure % TS_EXP_N]);
        jw_int(&w, "frame", c->seed);
        jw_str(&w, "object", TS_OBJ_KEYS[c->object % TS_OBJ_N]);
        jw_num(&w, "separation_arcsec", c->sep);
        jw_num(&w, "delta_mag", c->dmag);
        jw_num(&w, "position_angle", c->pa);
        jw_close_obj(&w);
        jw_close_obj(&w);
    }
    if (s->kind == TS_STUDY_STARTEST) write_startest(&w, &s->st);
    if (s->kind == TS_STUDY_SEEING) write_seeing(&w, &s->see);
    if (s->kind == TS_STUDY_SYSTEM) {
        jw_obj(&w, "optical_system");
        jw_str(&w, "template", s->sys_template >= 0 && s->sys_template < RT_T_N ? RT_TEMPLATE_KEYS[s->sys_template] : "");
        jw_num(&w, "template_aperture", s->sys_D);
        jw_num(&w, "template_focal", s->sys_F);
        jw_str(&w, "template_glass1", s->sys_g1);
        jw_str(&w, "template_glass2", s->sys_g2);
        jw_int(&w, "view", s->sys_view);
        rt_system_write(&w, "system", &s->sys);
        jw_close_obj(&w);
    }
    jw_obj(&w, "summary");
    jw_num(&w, "strehl", s->strehl);
    jw_num(&w, "rms_waves", s->rms);
    jw_num(&w, "seeing_arcsec", s->seeing);
    jw_close_obj(&w);
    jw_end(&w);
    return ts_commit(f, path);
}

static double num_or_nan(const JVal *v) { return json_is(v, J_NUM) ? v->num : NAN; }

int ts_study_load(TsStudy *s, const char *path)
{
    JVal *r = json_load(path);
    if (!r) return 0;
    if (strcmp(json_str(json_get(r, "format"), ""), "telescopium-study")) { json_free(r); return 0; }
    memset(s, 0, sizeof *s);
    const char *k = json_str(json_get(r, "kind"), "");
    s->kind = -1;
    for (int i = 0; i < TS_STUDY_N; i++) if (!strcmp(k, TS_STUDY_KEYS[i])) s->kind = i;
    if (s->kind < 0) { json_free(r); return 0; }
    int version = (int)json_num(json_get(r, "version"), 1);
    snprintf(s->id, sizeof s->id, "%s", json_str(json_get(r, "id"), ""));
    snprintf(s->name, sizeof s->name, "%s", json_str(json_get(r, "name"), ""));
    snprintf(s->created, sizeof s->created, "%s", json_str(json_get(r, "created"), ""));
    snprintf(s->notes, sizeof s->notes, "%s", json_str(json_get(r, "notes"), ""));
    read_scope(json_get(r, "instrument"), &s->scope);
    s->lambda_nm = json_num(json_get(r, "lambda_nm"), 550);
    ts_aberr_zero(&s->ab);
    ts_cond_default(&s->cond);
    s->defocus = 5;
    JVal *sim = json_get(r, "simulation");
    if (sim) {
        JVal *ab = json_get(sim, "aberrations"), *an = json_get(sim, "angles");
        for (int i = 0; i < TS_AB_N; i++) {
            s->ab.c[i] = json_num(json_get(ab, TS_AB_KEYS[i]), 0);
            s->ab.angle[i] = json_num(json_get(an, TS_AB_KEYS[i]), 0);
        }
        s->ab.tde_start = json_num(json_get(sim, "turned_edge_start"), 0.85);
        if (version < 2) {
            /* hasta la versión 1 los ángulos se medían en la malla girada (como la imagen extrafocal, y hacia abajo):
             * la misma óptica tiene ahora el ángulo −α, más 180°/m en los términos de orden impar */
            static const int M[TS_AB_N] = { [TS_AB_ASTIG] = 2, [TS_AB_COMA] = 1, [TS_AB_TREFOIL] = 3 };
            for (int i = 0; i < TS_AB_N; i++)
                if (M[i]) s->ab.angle[i] = -s->ab.angle[i] + (M[i] % 2 ? 180.0 / M[i] : 0);
        }
        s->defocus = json_num(json_get(sim, "star_test_defocus"), 5);
        JVal *f = json_get(sim, "surface");
        if (f) {
            TsAberr *a = &s->ab;
            a->zone_h = json_num(json_get(f, "zone_pv"), 0);
            a->zone_r = json_num(json_get(f, "zone_radius"), a->zone_r);
            a->zone_w = json_num(json_get(f, "zone_width"), a->zone_w);
            a->rough_rms = json_num(json_get(f, "roughness_rms"), 0);
            a->rough_scale = json_num(json_get(f, "roughness_scale"), a->rough_scale);
            a->rough_seed = (int)json_num(json_get(f, "roughness_seed"), a->rough_seed);
            a->tube_pv = json_num(json_get(f, "tube_currents_pv"), 0);
            a->tube_angle = json_num(json_get(f, "tube_currents_angle"), a->tube_angle);
        }
        JVal *c = json_get(sim, "conditions");
        if (c) {
            TsCond *k = &s->cond;
            const char *v = json_str(json_get(c, "light"), "mono");
            for (int i = 0; i < TS_SPEC_N; i++) if (!strcmp(v, TS_SPEC_KEYS[i])) k->spectrum = i;
            k->design = json_bool(json_get(c, "traced_objective"), 0);
            snprintf(k->glass1, sizeof k->glass1, "%s", json_str(json_get(c, "glass1"), ""));
            snprintf(k->glass2, sizeof k->glass2, "%s", json_str(json_get(c, "glass2"), ""));
            k->seeing = json_num(json_get(c, "seeing_arcsec"), 0);
            v = json_str(json_get(c, "exposure"), "short");
            for (int i = 0; i < TS_EXP_N; i++) if (!strcmp(v, TS_EXP_KEYS[i])) k->exposure = i;
            k->seed = (int)json_num(json_get(c, "frame"), 1);
            v = json_str(json_get(c, "object"), "star");
            for (int i = 0; i < TS_OBJ_N; i++) if (!strcmp(v, TS_OBJ_KEYS[i])) k->object = i;
            k->sep = json_num(json_get(c, "separation_arcsec"), k->sep);
            k->dmag = json_num(json_get(c, "delta_mag"), k->dmag);
            k->pa = json_num(json_get(c, "position_angle"), k->pa);
        }
    }
    s->st.channel = TS_CH_G;
    s->st.pixel_um = s->scope.pixel_um;
    s->st.barlow = 1;
    s->st.fit_gamma = s->st.fit_z37 = 1;
    if (s->kind == TS_STUDY_STARTEST) {
        read_startest(json_get(r, "startest"), &s->st);
        if (version < 2) {
            /* el espejo en x que lleva de la convención vieja a la nueva: cambian de signo cos mθ con m impar y
             * sen mθ con m par (Z5, Z8, Z10, Z13, Z15, Z16) */
            static const int FLIP[] = { 5, 8, 10, 13, 15, 16 };
            for (int k = 0; k < ST_NZ; k++)
                for (size_t f = 0; f < sizeof FLIP / sizeof *FLIP; f++)
                    if (ST_ZKEYS[k] == FLIP[f]) s->st.res.p[9 + k] = -s->st.res.p[9 + k];
        }
    }
    seeing_defaults(&s->see, &s->scope);
    if (s->kind == TS_STUDY_SEEING) read_seeing(json_get(r, "seeing"), &s->see);
    if (s->kind == TS_STUDY_SYSTEM) {
        const JVal *o = json_get(r, "optical_system");
        const char *t = json_str(json_get(o, "template"), "");
        s->sys_template = -1;
        for (int k = 0; k < RT_T_N; k++) if (!strcmp(t, RT_TEMPLATE_KEYS[k])) s->sys_template = k;
        s->sys_D = jn_or(json_get(o, "template_aperture"), s->scope.aperture);
        s->sys_F = jn_or(json_get(o, "template_focal"), s->scope.focal);
        snprintf(s->sys_g1, sizeof s->sys_g1, "%s", json_str(json_get(o, "template_glass1"), ""));
        snprintf(s->sys_g2, sizeof s->sys_g2, "%s", json_str(json_get(o, "template_glass2"), ""));
        s->sys_view = (int)jn_or(json_get(o, "view"), 0);
        rt_system_read(json_get(o, "system"), &s->sys);
    }
    JVal *sum = json_get(r, "summary");
    s->strehl = num_or_nan(json_get(sum, "strehl"));
    s->rms = num_or_nan(json_get(sum, "rms_waves"));
    s->seeing = num_or_nan(json_get(sum, "seeing_arcsec"));
    json_free(r);
    return s->id[0] != 0;
}

static void rm_tree(const char *path)
{
    DIR *d = opendir(path);
    if (!d) { unlink(path); return; }
    struct dirent *e;
    while ((e = readdir(d))) {
        if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
        char p[1400];
        snprintf(p, sizeof p, "%s/%s", path, e->d_name);
        struct stat st;
        if (lstat(p, &st) == 0 && S_ISDIR(st.st_mode)) rm_tree(p);
        else unlink(p);
    }
    closedir(d);
    rmdir(path);
}

void ts_study_delete(const TsStudy *s)
{
    char j[1100], t[1100], d[1100];
    if (!s->id[0]) return;
    ts_study_paths(s, j, t, d, sizeof j);
    unlink(j);
    unlink(t);
    rm_tree(d);
}

void ts_studies_free(TsStudies *l)
{
    free(l->s);
    memset(l, 0, sizeof *l);
}

int ts_studies_add(TsStudies *l, const TsStudy *s)
{
    TsStudy *n = realloc(l->s, sizeof *n * (size_t)(l->n + 1));
    if (!n) return -1;
    l->s = n;
    l->s[l->n] = *s;
    return l->n++;
}

void ts_studies_remove(TsStudies *l, int i)
{
    if (i < 0 || i >= l->n) return;
    memmove(l->s + i, l->s + i + 1, sizeof *l->s * (size_t)(l->n - i - 1));
    l->n--;
}

int ts_studies_find(const TsStudies *l, const char *id)
{
    for (int i = 0; i < l->n; i++) if (!strcmp(l->s[i].id, id)) return i;
    return -1;
}

static int newest_first(const void *a, const void *b)
{
    return strcmp(((const TsStudy *)b)->id, ((const TsStudy *)a)->id);
}

void ts_studies_load(TsStudies *l)
{
    memset(l, 0, sizeof *l);
    DIR *d = opendir(ts_studies_dir());
    if (!d) return;
    struct dirent *e;
    while ((e = readdir(d))) {
        size_t n = strlen(e->d_name);
        if (n < 6 || strcmp(e->d_name + n - 5, ".json")) continue;
        char p[1400];
        snprintf(p, sizeof p, "%s/%s", ts_studies_dir(), e->d_name);
        TsStudy s;
        if (ts_study_load(&s, p)) ts_studies_add(l, &s);
    }
    closedir(d);
    if (l->n > 1) qsort(l->s, (size_t)l->n, sizeof *l->s, newest_first);
}
