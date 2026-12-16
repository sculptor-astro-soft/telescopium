/* Telescopium — escribir JSON a mano (ver jsonw.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "jsonw.h"

#include <math.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "sas_compat.h"

static void put_str(FILE *f, const char *s)
{
    fputc('"', f);
    for (; s && *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') fprintf(f, "\\%c", c);
        else if (c == '\n') fputs("\\n", f);
        else if (c == '\t') fputs("\\t", f);
        else if (c < 0x20) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
    fputc('"', f);
}

static void item(JW *w, const char *key)
{
    if (!w->first[w->depth]) fputc(',', w->f);
    w->first[w->depth] = 0;
    fputc('\n', w->f);
    for (int i = 0; i < w->depth; i++) fputs("  ", w->f);
    if (key) { put_str(w->f, key); fputs(": ", w->f); }
}

void jw_begin(JW *w, FILE *f)
{
    memset(w, 0, sizeof *w);
    w->f = f;
    fputc('{', f);
    w->depth = 1;
    w->first[1] = 1;
}

static void close_level(JW *w, char c)
{
    int empty = w->first[w->depth];
    w->depth--;
    if (!empty) {
        fputc('\n', w->f);
        for (int i = 0; i < w->depth; i++) fputs("  ", w->f);
    }
    fputc(c, w->f);
}

void jw_end(JW *w) { close_level(w, '}'); fputc('\n', w->f); }

void jw_obj(JW *w, const char *key)
{
    item(w, key);
    fputc('{', w->f);
    if (w->depth < 31) w->depth++;
    w->first[w->depth] = 1;
}

void jw_arr(JW *w, const char *key)
{
    item(w, key);
    fputc('[', w->f);
    if (w->depth < 31) w->depth++;
    w->first[w->depth] = 1;
}

void jw_close_obj(JW *w) { close_level(w, '}'); }
void jw_close_arr(JW *w) { close_level(w, ']'); }

void jw_str(JW *w, const char *key, const char *v) { item(w, key); put_str(w->f, v ? v : ""); }

void jw_num(JW *w, const char *key, double v)
{
    item(w, key);
    if (isfinite(v)) fprintf(w->f, "%.10g", v);
    else fputs("null", w->f);
}

void jw_int(JW *w, const char *key, long v) { item(w, key); fprintf(w->f, "%ld", v); }
void jw_bool(JW *w, const char *key, int v) { item(w, key); fputs(v ? "true" : "false", w->f); }

void ts_mkdirs_for(const char *path)
{
    char d[1024];
    snprintf(d, sizeof d, "%s", path);
    char *slash = (char *)sas_last_sep(d);
    if (!slash) return;
    *slash = 0;
    for (char *p = d + 1; *p; p++)
        if (*p == '/') { *p = 0; mkdir(d, 0755); *p = '/'; }
    mkdir(d, 0755);
}

FILE *ts_open_tmp(const char *path)
{
    char tmp[1100];
    ts_mkdirs_for(path);
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    return fopen(tmp, "w");
}

int ts_commit(FILE *f, const char *path)
{
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    if (fclose(f) != 0) { unlink(tmp); return 0; }
    if (rename(tmp, path) != 0) { unlink(tmp); return 0; }
    return 1;
}
