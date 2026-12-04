/* Telescopium — preferencias y carpeta de los datos del programa.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "settings.h"

#include <glib.h>
#include <glib/gstdio.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#ifndef DATADIR
#define DATADIR "/usr/local/share/telescopium"
#endif

void settings_default(Settings *s)
{
    memset(s, 0, sizeof *s);
    s->splash = 1;
    draw_opts_default(&s->draw);
    s->lambda_nm = 550;
    ts_sheet_in_default(&s->sheet);
    s->defocus = 5;
    ts_aberr_zero(&s->ab);
}

static char *ini_path(void)
{
    return g_build_filename(g_get_user_config_dir(), "telescopium", "desktop.ini", NULL);
}

static int geti(GKeyFile *k, const char *g, const char *key, int def)
{
    GError *e = NULL;
    int v = g_key_file_get_integer(k, g, key, &e);
    if (e) { g_error_free(e); return def; }
    return v;
}

static double getd(GKeyFile *k, const char *g, const char *key, double def)
{
    GError *e = NULL;
    double v = g_key_file_get_double(k, g, key, &e);
    if (e) { g_error_free(e); return def; }
    return v;
}

void settings_load(Settings *s)
{
    settings_default(s);
    char *p = ini_path();
    GKeyFile *k = g_key_file_new();
    if (g_key_file_load_from_file(k, p, G_KEY_FILE_NONE, NULL)) {
        s->splash = geti(k, "app", "splash", s->splash);
        s->classic_theme = geti(k, "app", "theme", s->classic_theme);
        s->draw.night = geti(k, "app", "night", s->draw.night);
        s->draw.view = geti(k, "view", "view", s->draw.view);
        s->draw.stretch = geti(k, "view", "stretch", s->draw.stretch);
        s->draw.gamma = getd(k, "view", "gamma", s->draw.gamma);
        s->draw.zoom = getd(k, "view", "zoom", s->draw.zoom);
        s->draw.interferogram = geti(k, "view", "interferogram", s->draw.interferogram);
        s->draw.fringes = getd(k, "view", "fringes", s->draw.fringes);
        s->draw.show_xy = geti(k, "view", "mtf_xy", s->draw.show_xy);
        s->lambda_nm = getd(k, "sim", "lambda_nm", s->lambda_nm);
        TsSheetIn *h = &s->sheet;
        h->nelm = getd(k, "sheet", "nelm", h->nelm);
        h->eye_pupil = getd(k, "sheet", "eye_pupil", h->eye_pupil);
        h->diagonal = geti(k, "sheet", "diagonal", h->diagonal);
        if (h->diagonal < 0 || h->diagonal >= TS_NDIAG) h->diagonal = 1;
        h->sqm = getd(k, "sheet", "sqm", h->sqm);
        h->seeing = getd(k, "sheet", "seeing", h->seeing);
        h->qe = getd(k, "sheet", "qe", h->qe);
        h->read_noise = getd(k, "sheet", "read_noise", h->read_noise);
        h->pixel_um = getd(k, "sheet", "pixel_um", h->pixel_um);
        for (int q = 0; q < SH_NEXP; q++) {
            char key[16];
            snprintf(key, sizeof key, "exposure%d", q + 1);
            h->exp_s[q] = getd(k, "sheet", key, h->exp_s[q]);
        }
        s->defocus = getd(k, "sim", "defocus", s->defocus);
        s->units_pv = geti(k, "sim", "units_pv", s->units_pv);
        char *ins = g_key_file_get_string(k, "sim", "instrument", NULL);
        if (ins) { snprintf(s->instrument, sizeof s->instrument, "%s", ins); g_free(ins); }
        char *stu = g_key_file_get_string(k, "app", "study", NULL);
        if (stu) { snprintf(s->study, sizeof s->study, "%s", stu); g_free(stu); }
        for (int i = 0; i < TS_AB_N; i++) {
            s->ab.c[i] = getd(k, "aberrations", TS_AB_KEYS[i], 0);
            char key[64];
            snprintf(key, sizeof key, "%s-angle", TS_AB_KEYS[i]);
            s->ab.angle[i] = getd(k, "aberrations", key, 0);
        }
        s->ab.tde_start = getd(k, "aberrations", "turned-edge-start", s->ab.tde_start);
    }
    if (s->draw.view < 0 || s->draw.view >= V_N) s->draw.view = V_STARTEST;
    if (s->draw.stretch < 0 || s->draw.stretch >= ST_N) s->draw.stretch = ST_GAMMA;
    if (s->lambda_nm < 300 || s->lambda_nm > 2000) s->lambda_nm = 550;
    g_key_file_free(k);
    g_free(p);
}

void settings_save(const Settings *s)
{
    char *p = ini_path();
    char *dir = g_path_get_dirname(p);
    g_mkdir_with_parents(dir, 0755);
    GKeyFile *k = g_key_file_new();
    g_key_file_set_integer(k, "app", "splash", s->splash);
    g_key_file_set_integer(k, "app", "theme", s->classic_theme);
    g_key_file_set_integer(k, "app", "night", s->draw.night);
    g_key_file_set_string(k, "app", "study", s->study);
    g_key_file_set_integer(k, "view", "view", s->draw.view);
    g_key_file_set_integer(k, "view", "stretch", s->draw.stretch);
    g_key_file_set_double(k, "view", "gamma", s->draw.gamma);
    g_key_file_set_double(k, "view", "zoom", s->draw.zoom);
    g_key_file_set_integer(k, "view", "interferogram", s->draw.interferogram);
    g_key_file_set_double(k, "view", "fringes", s->draw.fringes);
    g_key_file_set_integer(k, "view", "mtf_xy", s->draw.show_xy);
    g_key_file_set_double(k, "sim", "lambda_nm", s->lambda_nm);
    g_key_file_set_double(k, "sheet", "nelm", s->sheet.nelm);
    g_key_file_set_double(k, "sheet", "eye_pupil", s->sheet.eye_pupil);
    g_key_file_set_integer(k, "sheet", "diagonal", s->sheet.diagonal);
    g_key_file_set_double(k, "sheet", "sqm", s->sheet.sqm);
    g_key_file_set_double(k, "sheet", "seeing", s->sheet.seeing);
    g_key_file_set_double(k, "sheet", "qe", s->sheet.qe);
    g_key_file_set_double(k, "sheet", "read_noise", s->sheet.read_noise);
    g_key_file_set_double(k, "sheet", "pixel_um", s->sheet.pixel_um);
    for (int q = 0; q < SH_NEXP; q++) {
        char key[16];
        snprintf(key, sizeof key, "exposure%d", q + 1);
        g_key_file_set_double(k, "sheet", key, s->sheet.exp_s[q]);
    }
    g_key_file_set_double(k, "sim", "defocus", s->defocus);
    g_key_file_set_integer(k, "sim", "units_pv", s->units_pv);
    g_key_file_set_string(k, "sim", "instrument", s->instrument);
    for (int i = 0; i < TS_AB_N; i++) {
        g_key_file_set_double(k, "aberrations", TS_AB_KEYS[i], s->ab.c[i]);
        char key[64];
        snprintf(key, sizeof key, "%s-angle", TS_AB_KEYS[i]);
        g_key_file_set_double(k, "aberrations", key, s->ab.angle[i]);
    }
    g_key_file_set_double(k, "aberrations", "turned-edge-start", s->ab.tde_start);
    gsize n;
    char *data = g_key_file_to_data(k, &n, NULL);
    if (data) g_file_set_contents(p, data, (gssize)n, NULL);
    g_free(data);
    g_key_file_free(k);
    g_free(dir);
    g_free(p);
}

static int has_data(const char *dir)
{
    char p[1200];
    struct stat st;
    snprintf(p, sizeof p, "%s/themes/classic.gtkrc", dir);
    return stat(p, &st) == 0;
}

const char *app_datadir(void)
{
    static char dir[1024];
    if (dir[0]) return dir;
    const char *env = getenv("TELESCOPIUM_SHARE");
    if (env && has_data(env)) { snprintf(dir, sizeof dir, "%s", env); return dir; }
    char exe[1024];
    ssize_t n = readlink("/proc/self/exe", exe, sizeof exe - 1);
    if (n <= 0) n = readlink("/proc/curproc/exe", exe, sizeof exe - 1);
    if (n > 0) {
        exe[n] = 0;
        char *d = g_path_get_dirname(exe);
        const char *rel[] = { "data", "../data", "../share/telescopium" };
        for (int i = 0; i < 3; i++) {
            char *c = g_build_filename(d, rel[i], NULL);
            if (has_data(c)) {
                char *r = realpath(c, NULL);
                snprintf(dir, sizeof dir, "%s", r ? r : c);
                free(r);
                g_free(c);
                g_free(d);
                return dir;
            }
            g_free(c);
        }
        g_free(d);
    }
    if (has_data("data")) { snprintf(dir, sizeof dir, "data"); return dir; }
    snprintf(dir, sizeof dir, "%s", DATADIR);
    return dir;
}
