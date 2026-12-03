/* Telescopium — los estudios (ver studies.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "studies.h"
#include "gettext.h"
#include "json.h"
#include "jsonw.h"
#include "scopes.h"

#include <dirent.h>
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
