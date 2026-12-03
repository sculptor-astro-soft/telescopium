/* El perfil del observador compartido (ver profile.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "profile.h"
#include "json.h"

#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <sys/time.h>
#include <unistd.h>

const char *sas_profile_path(void)
{
    static char path[1024];
    const char *x = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (x && x[0] == '/') snprintf(path, sizeof path, "%s/sculptor-astro-soft/profile.json", x);
    else snprintf(path, sizeof path, "%s/.config/sculptor-astro-soft/profile.json", home ? home : ".");
    return path;
}

void sas_profile_free(SasProfile *p)
{
    free(p->gear);
    free(p->sites);
    if (p->extra) json_free(p->extra);
    memset(p, 0, sizeof *p);
    p->current = -1;
}

static void copy(char *dst, size_t n, const char *src)
{
    snprintf(dst, n, "%s", src ? src : "");
}

static double num_or_nan(const JVal *o, const char *key)
{
    const JVal *v = json_get(o, key);
    return json_is(v, J_NUM) ? v->num : NAN;
}

static const char *KNOWN[] = { "format", "version", "updated", "source", "observer", "gear", "sites", "site", NULL };

int sas_profile_load(SasProfile *p, const char *path)
{
    memset(p, 0, sizeof *p);
    p->current = -1;
    JVal *root = json_load(path);
    if (!root) return 0;
    if (!json_is(root, J_OBJ) || strcmp(json_str(json_get(root, "format"), ""), SAS_PROFILE_FORMAT)) {
        json_free(root);
        return 0;
    }
    p->updated = (long long)json_num(json_get(root, "updated"), 0);
    copy(p->source, sizeof p->source, json_str(json_get(root, "source"), ""));
    copy(p->observer, sizeof p->observer, json_str(json_get(root, "observer"), ""));
    const JVal *g = json_get(root, "gear");
    int ng = json_is(g, J_ARR) ? json_len(g) : 0;
    p->gear = calloc((size_t)(ng ? ng : 1), sizeof *p->gear);
    for (int i = 0; i < ng; i++) {
        const JVal *o = json_at(g, i);
        if (!json_is(o, J_OBJ)) continue;
        SasGear *e = &p->gear[p->ngear++];
        copy(e->id, sizeof e->id, json_str(json_get(o, "id"), ""));
        copy(e->kind, sizeof e->kind, json_str(json_get(o, "kind"), "other"));
        copy(e->name, sizeof e->name, json_str(json_get(o, "name"), ""));
        e->aperture = num_or_nan(o, "aperture");
        e->focal = num_or_nan(o, "focal");
        e->afov = num_or_nan(o, "afov");
        e->factor = num_or_nan(o, "factor");
        e->magnification = num_or_nan(o, "magnification");
    }
    const JVal *s = json_get(root, "sites");
    int ns = json_is(s, J_ARR) ? json_len(s) : 0;
    p->sites = calloc((size_t)(ns ? ns : 1), sizeof *p->sites);
    for (int i = 0; i < ns; i++) {
        const JVal *o = json_at(s, i);
        if (!json_is(o, J_OBJ) || !json_is(json_get(o, "lat"), J_NUM) || !json_is(json_get(o, "lon"), J_NUM)) continue;
        SasSite *e = &p->sites[p->nsites++];
        copy(e->name, sizeof e->name, json_str(json_get(o, "name"), ""));
        e->lat = json_num(json_get(o, "lat"), 0);
        e->lon = json_num(json_get(o, "lon"), 0);
        e->height = json_num(json_get(o, "height"), 0);
        e->tz_hours = num_or_nan(o, "tz");
    }
    const char *cur = json_str(json_get(root, "site"), NULL);
    for (int i = 0; cur && i < p->nsites; i++)
        if (!strcmp(p->sites[i].name, cur)) { p->current = i; break; }
    if (p->current < 0 && p->nsites) p->current = 0;
    /* lo que no es de este módulo queda para guardarlo de vuelta */
    JVal *extra = calloc(1, sizeof *extra);
    extra->type = J_OBJ;
    for (int i = 0; i < root->n; i++) {
        int known = 0;
        for (int k = 0; KNOWN[k]; k++)
            if (!strcmp(root->keys[i], KNOWN[k])) known = 1;
        if (known) continue;
        extra->keys = realloc(extra->keys, sizeof(char *) * (size_t)(extra->n + 1));
        extra->items = realloc(extra->items, sizeof(JVal *) * (size_t)(extra->n + 1));
        extra->keys[extra->n] = root->keys[i];
        extra->items[extra->n] = root->items[i];
        extra->n++;
        root->keys[i] = NULL;
        root->items[i] = NULL;
    }
    p->extra = extra;
    json_free(root);
    return 1;
}

/* ------------------------------------------------------------------ escribir */
static void put_str(FILE *f, const char *s)
{
    fputc('"', f);
    for (const unsigned char *c = (const unsigned char *)s; *c; c++) {
        if (*c == '"' || *c == '\\') fprintf(f, "\\%c", *c);
        else if (*c == '\n') fputs("\\n", f);
        else if (*c == '\t') fputs("\\t", f);
        else if (*c < 0x20) fprintf(f, "\\u%04x", *c);
        else fputc(*c, f);
    }
    fputc('"', f);
}

/* Un número como lo escribiría una persona: 80, no 80.000000; 12.5; −34.9. */
static void put_num(FILE *f, double v)
{
    if (v == floor(v) && fabs(v) < 1e15) fprintf(f, "%.0f", v);
    else fprintf(f, "%.10g", v);
}

static void put_val(FILE *f, const JVal *v, int indent)
{
    if (!v) { fputs("null", f); return; }
    switch (v->type) {
    case J_NULL: fputs("null", f); break;
    case J_BOOL: fputs(v->num ? "true" : "false", f); break;
    case J_NUM: put_num(f, v->num); break;
    case J_STR: put_str(f, v->str ? v->str : ""); break;
    case J_ARR:
        fputc('[', f);
        for (int i = 0; i < v->n; i++) { if (i) fputs(", ", f); put_val(f, v->items[i], indent); }
        fputc(']', f);
        break;
    case J_OBJ:
        fputc('{', f);
        for (int i = 0; i < v->n; i++) {
            if (i) fputs(", ", f);
            put_str(f, v->keys[i]);
            fputs(": ", f);
            put_val(f, v->items[i], indent);
        }
        fputc('}', f);
        break;
    }
}

static void put_field(FILE *f, int *first, const char *key, double v)
{
    if (isnan(v)) return;
    fputs(*first ? "" : ", ", f);
    *first = 0;
    put_str(f, key);
    fputs(": ", f);
    put_num(f, v);
}

static int mkdirs(const char *path)
{
    char d[1024];
    snprintf(d, sizeof d, "%s", path);
    char *slash = strrchr(d, '/');
    if (!slash) return 1;
    *slash = 0;
    for (char *c = d + 1; *c; c++)
        if (*c == '/') {
            *c = 0;
            if (mkdir(d, 0755) && errno != EEXIST) return 0;
            *c = '/';
        }
    return !mkdir(d, 0755) || errno == EEXIST;
}

int sas_profile_save(SasProfile *p, const char *path, const char *app)
{
    struct timeval tv;
    gettimeofday(&tv, NULL);
    p->updated = (long long)tv.tv_sec * 1000 + tv.tv_usec / 1000;
    copy(p->source, sizeof p->source, app);
    if (!mkdirs(path)) return 0;
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "{\n  \"format\": \"%s\",\n  \"version\": 1,\n  \"updated\": %lld,\n  \"source\": ", SAS_PROFILE_FORMAT,
            p->updated);
    put_str(f, p->source);
    fputs(",\n  \"observer\": ", f);
    put_str(f, p->observer);
    fputs(",\n  \"gear\": [", f);
    for (int i = 0; i < p->ngear; i++) {
        const SasGear *g = &p->gear[i];
        fputs(i ? ",\n    {" : "\n    {", f);
        fputs("\"id\": ", f); put_str(f, g->id);
        fputs(", \"kind\": ", f); put_str(f, g->kind);
        fputs(", \"name\": ", f); put_str(f, g->name);
        int first = 0;
        put_field(f, &first, "aperture", g->aperture);
        put_field(f, &first, "focal", g->focal);
        put_field(f, &first, "afov", g->afov);
        put_field(f, &first, "factor", g->factor);
        put_field(f, &first, "magnification", g->magnification);
        fputc('}', f);
    }
    fputs(p->ngear ? "\n  ],\n  \"sites\": [" : "],\n  \"sites\": [", f);
    for (int i = 0; i < p->nsites; i++) {
        const SasSite *s = &p->sites[i];
        fputs(i ? ",\n    {" : "\n    {", f);
        fputs("\"name\": ", f); put_str(f, s->name);
        int first = 0;
        put_field(f, &first, "lat", s->lat);
        put_field(f, &first, "lon", s->lon);
        put_field(f, &first, "height", s->height);
        put_field(f, &first, "tz", s->tz_hours);
        fputc('}', f);
    }
    fputs(p->nsites ? "\n  ]" : "]", f);
    if (p->current >= 0 && p->current < p->nsites) {
        fputs(",\n  \"site\": ", f);
        put_str(f, p->sites[p->current].name);
    }
    const JVal *x = p->extra;
    for (int i = 0; x && i < x->n; i++) {
        fputs(",\n  ", f);
        put_str(f, x->keys[i]);
        fputs(": ", f);
        put_val(f, x->items[i], 2);
    }
    fputs("\n}\n", f);
    int ok = !ferror(f);
    if (fclose(f)) ok = 0;
    if (!ok || rename(tmp, path)) { unlink(tmp); return 0; }
    return 1;
}

/* ------------------------------------------------------------------ cambiar */
int sas_profile_set_site(SasProfile *p, const SasSite *s)
{
    int i;
    for (i = 0; i < p->nsites && strcmp(p->sites[i].name, s->name); i++) {}
    if (i == p->nsites) {
        SasSite *n = realloc(p->sites, sizeof *n * (size_t)(p->nsites + 1));
        if (!n) return p->current;
        p->sites = n;
        p->nsites++;
    }
    p->sites[i] = *s;
    p->current = i;
    return i;
}

void sas_profile_remove_site(SasProfile *p, int i)
{
    if (i < 0 || i >= p->nsites) return;
    memmove(p->sites + i, p->sites + i + 1, sizeof *p->sites * (size_t)(p->nsites - i - 1));
    p->nsites--;
    if (p->current == i) p->current = p->nsites ? 0 : -1;
    else if (p->current > i) p->current--;
}

int sas_profile_set_gear(SasProfile *p, const SasGear *g)
{
    SasGear e = *g;
    if (!e.id[0]) {
        struct timeval tv;
        gettimeofday(&tv, NULL);
        snprintf(e.id, sizeof e.id, "%lx%05lx", (unsigned long)tv.tv_sec, (unsigned long)tv.tv_usec);
    }
    int i;
    for (i = 0; i < p->ngear && strcmp(p->gear[i].id, e.id); i++) {}
    if (i == p->ngear) {
        SasGear *n = realloc(p->gear, sizeof *n * (size_t)(p->ngear + 1));
        if (!n) return -1;
        p->gear = n;
        p->ngear++;
    }
    p->gear[i] = e;
    return i;
}

void sas_profile_remove_gear(SasProfile *p, int i)
{
    if (i < 0 || i >= p->ngear) return;
    memmove(p->gear + i, p->gear + i + 1, sizeof *p->gear * (size_t)(p->ngear - i - 1));
    p->ngear--;
}
