/* Telescopium — los estudios (ver studies.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "studies.h"
#include "gettext.h"
#include "json.h"
#include "jsonw.h"
#include "scopes.h"

#include <dirent.h>
#include <stdint.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

const char *const TS_STUDY_KEYS[TS_STUDY_N] = { "simulation", "startest", "seeing" };
const char *const TS_STUDY_GROUPS[TS_STUDY_N] = { N_("Simulaciones ópticas"), N_("Star tests"), N_("Seeing") };
const char *const TS_STUDY_NAMES[TS_STUDY_N] = { N_("Simulación de difracción"), N_("Prueba de star test"),
                                                 N_("Medición de seeing") };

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
    s->defocus = 5;
    s->strehl = s->rms = s->seeing = NAN;
    s->st.channel = TS_CH_G;
    s->st.pixel_um = s->scope.pixel_um;
    s->st.barlow = 1;
    s->st.fit_gamma = 1;
    s->st.fit_z37 = 1;
}

const TsStStats *ts_startest_headline(const TsStudy *s)
{
    return s->st.include_coma ? &s->st.res.all : &s->st.res.nocoma;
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
}

void ts_startest_to_aberr(const TsStResult *r, TsAberr *ab)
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
    ab->c[TS_AB_COMA] = hypot(z7, z8);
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
    jw_obj(w, "options");
    jw_bool(w, "symmetric_defocus", t->sym_defocus);
    jw_bool(w, "fit_gamma", t->fit_gamma);
    jw_bool(w, "fit_z37", t->fit_z37);
    jw_bool(w, "include_coma", t->include_coma);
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
    JVal *op = json_get(o, "options");
    t->sym_defocus = json_bool(json_get(op, "symmetric_defocus"), 0);
    t->fit_gamma = json_bool(json_get(op, "fit_gamma"), 1);
    t->fit_z37 = json_bool(json_get(op, "fit_z37"), 1);
    t->include_coma = json_bool(json_get(op, "include_coma"), 0);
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
    jw_int(&w, "version", 1);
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
        jw_close_obj(&w);
    }
    if (s->kind == TS_STUDY_STARTEST) write_startest(&w, &s->st);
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
    snprintf(s->id, sizeof s->id, "%s", json_str(json_get(r, "id"), ""));
    snprintf(s->name, sizeof s->name, "%s", json_str(json_get(r, "name"), ""));
    snprintf(s->created, sizeof s->created, "%s", json_str(json_get(r, "created"), ""));
    snprintf(s->notes, sizeof s->notes, "%s", json_str(json_get(r, "notes"), ""));
    read_scope(json_get(r, "instrument"), &s->scope);
    s->lambda_nm = json_num(json_get(r, "lambda_nm"), 550);
    ts_aberr_zero(&s->ab);
    s->defocus = 5;
    JVal *sim = json_get(r, "simulation");
    if (sim) {
        JVal *ab = json_get(sim, "aberrations"), *an = json_get(sim, "angles");
        for (int i = 0; i < TS_AB_N; i++) {
            s->ab.c[i] = json_num(json_get(ab, TS_AB_KEYS[i]), 0);
            s->ab.angle[i] = json_num(json_get(an, TS_AB_KEYS[i]), 0);
        }
        s->ab.tde_start = json_num(json_get(sim, "turned_edge_start"), 0.85);
        s->defocus = json_num(json_get(sim, "star_test_defocus"), 5);
    }
    s->st.channel = TS_CH_G;
    s->st.pixel_um = s->scope.pixel_um;
    s->st.barlow = 1;
    s->st.fit_gamma = s->st.fit_z37 = 1;
    if (s->kind == TS_STUDY_STARTEST) read_startest(json_get(r, "startest"), &s->st);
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
