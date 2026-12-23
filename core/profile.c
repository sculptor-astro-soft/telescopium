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
#include "sas_compat.h"

const char *sas_profile_path(void)
{
    static char path[1024];
    char base[700];
    snprintf(path, sizeof path, "%s/sculptor-astro-soft/profile.json", sas_user_config_dir(base, sizeof base));
    return path;
}

void sas_profile_free(SasProfile *p)
{
    free(p->gear);
    free(p->sites);
    if (p->extra) json_free(p->extra);
    if (p->orig) json_free(p->orig);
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

/* Lo que este módulo lee y escribe, en el archivo, en cada equipo y en cada lugar (con los nombres de la versión 1, que
 * no se vuelven a escribir); lo demás se conserva. */
static const char *KNOWN[] = { "format", "version", "updated", "source", "observer", "gear", "places", "sites", "site", NULL };
static const char *KNOWN_GEAR[] = { "id", "kind", "name", "aperture", "focal", "afov", "factor", "magnification", NULL };
static const char *KNOWN_BINO[] = { "id", "kind", "name", "aperture", "focal", "afov", "factor", "magnification", "tfov", NULL };
static const char *KNOWN_PLACE[] = { "id", "name", "lat", "lon", "elev", "height", "tz", "default", "bortle", "sqm", "nelm", NULL };

static int in_list(const char *const *list, const char *key)
{
    for (int k = 0; list[k]; k++)
        if (!strcmp(list[k], key)) return 1;
    return 0;
}

static void new_id(char *out, size_t n)
{
    static unsigned count;   /* dos en el mismo microsegundo */
    struct timeval tv;
    gettimeofday(&tv, NULL);
    snprintf(out, n, "%lx%05lx%x", (unsigned long)tv.tv_sec, (unsigned long)tv.tv_usec, count++ & 15);
}

/* "GMT-03:00", "UTC+5", "GMT": la diferencia fija, en horas; NAN si es otra cosa. */
static double fixed_offset(const char *z)
{
    if (strncmp(z, "GMT", 3) && strncmp(z, "UTC", 3)) return NAN;
    z += 3;
    if (!*z) return 0;
    if (*z != '+' && *z != '-') return NAN;
    int h = 0, m = 0, n = 0, sign = *z == '-' ? -1 : 1;
    if (sscanf(z + 1, "%2d:%2d%n", &h, &m, &n) != 2 || z[1 + n]) {
        m = n = 0;
        if (sscanf(z + 1, "%2d%n", &h, &n) != 1 || z[1 + n]) return NAN;
    }
    return h > 14 || h < 0 || m > 59 || m < 0 ? NAN : sign * (h + m / 60.0);
}

static void read_tz(const JVal *v, SasSite *e)
{
    e->tz_hours = NAN;
    if (json_is(v, J_NUM)) e->tz_hours = v->num;   /* versión 1 */
    else if (json_is(v, J_STR) && v->str) {
        e->tz_hours = fixed_offset(v->str);
        if (isnan(e->tz_hours)) copy(e->tz, sizeof e->tz, v->str);
    }
}

/* Los lugares de places (versión 2) o de sites (versión 1). Uno de sites con el nombre de otro que ya está se saltea. */
static void read_places(SasProfile *p, const JVal *a)
{
    int n = json_is(a, J_ARR) ? json_len(a) : 0;
    if (!n) return;
    SasSite *r = realloc(p->sites, sizeof *r * (size_t)(p->nsites + n));
    if (!r) return;
    p->sites = r;
    int before = p->nsites;
    for (int i = 0; i < n; i++) {
        const JVal *o = json_at(a, i);
        if (!json_is(o, J_OBJ) || !json_is(json_get(o, "lat"), J_NUM) || !json_is(json_get(o, "lon"), J_NUM)) continue;
        const char *name = json_str(json_get(o, "name"), "");
        int dup = 0;
        for (int k = 0; k < before; k++) dup |= !strcmp(p->sites[k].name, name);
        if (dup) continue;
        SasSite *e = &p->sites[p->nsites];
        memset(e, 0, sizeof *e);
        copy(e->name, sizeof e->name, name);
        copy(e->id, sizeof e->id, json_str(json_get(o, "id"), ""));
        e->lat = json_num(json_get(o, "lat"), 0);
        e->lon = json_num(json_get(o, "lon"), 0);
        e->height = json_num(json_get(o, "elev"), json_num(json_get(o, "height"), 0));
        read_tz(json_get(o, "tz"), e);
        e->bortle = json_num(json_get(o, "bortle"), 0);
        e->sqm = json_num(json_get(o, "sqm"), 0);
        e->nelm = json_num(json_get(o, "nelm"), 0);
        if (json_bool(json_get(o, "default"), 0) && p->current < 0) p->current = p->nsites;
        p->nsites++;
    }
}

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
        if (!strcmp(e->kind, "binocular")) copy(e->kind, sizeof e->kind, "binoculars");
        if (!strcmp(e->kind, "binoculars") && json_is(json_get(o, "tfov"), J_NUM)) e->afov = num_or_nan(o, "tfov");
    }
    read_places(p, json_get(root, "places"));
    read_places(p, json_get(root, "sites"));
    const char *cur = json_str(json_get(root, "site"), NULL);
    for (int i = 0; cur && i < p->nsites; i++)
        if (!strcmp(p->sites[i].name, cur)) { p->current = i; break; }
    if (p->current < 0 && p->nsites) p->current = 0;
    for (int i = 0; i < p->nsites; i++)
        if (!p->sites[i].id[0]) new_id(p->sites[i].id, sizeof p->sites[i].id);
    /* lo que no es de este módulo queda para guardarlo de vuelta */
    JVal *extra = calloc(1, sizeof *extra);
    extra->type = J_OBJ;
    for (int i = 0; i < root->n; i++) {
        if (in_list(KNOWN, root->keys[i])) continue;
        extra->keys = realloc(extra->keys, sizeof(char *) * (size_t)(extra->n + 1));
        extra->items = realloc(extra->items, sizeof(JVal *) * (size_t)(extra->n + 1));
        extra->keys[extra->n] = root->keys[i];
        extra->items[extra->n] = root->items[i];
        extra->n++;
        root->keys[i] = NULL;
        root->items[i] = NULL;
    }
    p->extra = extra;
    /* las claves que pasaron a extra se sacan de root, que queda para lo de adentro de los equipos y los lugares */
    int kept = 0;
    for (int i = 0; i < root->n; i++)
        if (root->keys[i]) { root->keys[kept] = root->keys[i]; root->items[kept++] = root->items[i]; }
    root->n = kept;
    p->orig = root;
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
    char *slash = (char *)sas_last_sep(d);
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

/* El objeto que se leyó con ese id en la lista key o, si no hay, el de ese nombre: siempre (by_name, los lugares, que
 * no se repiten) o solo si no tenía id. NULL si es nuevo. */
static const JVal *original(const SasProfile *p, const char *key, const char *id, const char *name, int by_name)
{
    const JVal *a = p->orig ? json_get(p->orig, key) : NULL;
    int n = json_is(a, J_ARR) ? json_len(a) : 0;
    for (int i = 0; id[0] && i < n; i++)
        if (!strcmp(json_str(json_get(json_at(a, i), "id"), ""), id)) return json_at(a, i);
    for (int i = 0; i < n; i++) {
        const JVal *o = json_at(a, i);
        if ((by_name || !json_str(json_get(o, "id"), "")[0]) && !strcmp(json_str(json_get(o, "name"), ""), name)) return o;
    }
    return NULL;
}

/* Las claves de ese objeto que este módulo no conoce. */
static void put_unknown(FILE *f, const JVal *o, const char *const *known)
{
    for (int i = 0; json_is(o, J_OBJ) && i < o->n; i++) {
        if (in_list(known, o->keys[i])) continue;
        fputs(", ", f);
        put_str(f, o->keys[i]);
        fputs(": ", f);
        put_val(f, o->items[i], 0);
    }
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
    fprintf(f, "{\n  \"format\": \"%s\",\n  \"version\": 2,\n  \"updated\": %lld,\n  \"source\": ", SAS_PROFILE_FORMAT,
            p->updated);
    put_str(f, p->source);
    fputs(",\n  \"observer\": ", f);
    put_str(f, p->observer);
    fputs(",\n  \"gear\": [", f);
    for (int i = 0; i < p->ngear; i++) {
        const SasGear *g = &p->gear[i];
        fputs(i ? ",\n    {" : "\n    {", f);
        int bino = !strcmp(g->kind, "binoculars");
        if (g->id[0]) { fputs("\"id\": ", f); put_str(f, g->id); fputs(", ", f); }
        fputs("\"kind\": ", f); put_str(f, bino ? "binocular" : g->kind);
        fputs(", \"name\": ", f); put_str(f, g->name);
        int first = 0;
        put_field(f, &first, "aperture", g->aperture);
        put_field(f, &first, "focal", g->focal);
        put_field(f, &first, bino ? "tfov" : "afov", g->afov);
        put_field(f, &first, "factor", g->factor);
        put_field(f, &first, "magnification", g->magnification);
        put_unknown(f, original(p, "gear", g->id, g->name, 0), bino ? KNOWN_BINO : KNOWN_GEAR);
        fputc('}', f);
    }
    fputs(p->ngear ? "\n  ],\n  \"places\": [" : "],\n  \"places\": [", f);
    for (int i = 0; i < p->nsites; i++) {
        const SasSite *s = &p->sites[i];
        fputs(i ? ",\n    {" : "\n    {", f);
        if (s->id[0]) { fputs("\"id\": ", f); put_str(f, s->id); fputs(", ", f); }
        fputs("\"name\": ", f); put_str(f, s->name);
        int first = 0;
        put_field(f, &first, "lat", s->lat);
        put_field(f, &first, "lon", s->lon);
        put_field(f, &first, "elev", s->height);
        if (s->tz[0]) { fputs(", \"tz\": ", f); put_str(f, s->tz); }
        else if (isfinite(s->tz_hours)) {
            int min = (int)floor(fabs(s->tz_hours) * 60 + 0.5);
            fprintf(f, ", \"tz\": \"GMT%c%02d:%02d\"", s->tz_hours < 0 ? '-' : '+', min / 60, min % 60);
        }
        if (i == p->current) fputs(", \"default\": true", f);
        if (s->bortle > 0) put_field(f, &first, "bortle", s->bortle);
        if (s->sqm > 0) put_field(f, &first, "sqm", s->sqm);
        if (s->nelm > 0) put_field(f, &first, "nelm", s->nelm);
        put_unknown(f, original(p, "places", s->id, s->name, 1), KNOWN_PLACE);
        fputc('}', f);
    }
    fputs(p->nsites ? "\n  ]" : "]", f);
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
    int i, had = p->nsites;
    for (i = 0; i < p->nsites && strcmp(p->sites[i].name, s->name); i++) {}
    if (i == p->nsites) {
        SasSite *n = realloc(p->sites, sizeof *n * (size_t)(p->nsites + 1));
        if (!n) return p->current;
        p->sites = n;
        p->nsites++;
    }
    char id[sizeof s->id] = "";
    if (s->id[0]) copy(id, sizeof id, s->id);
    else if (i < had) copy(id, sizeof id, p->sites[i].id);
    else new_id(id, sizeof id);
    SasSite old;
    memset(&old, 0, sizeof old);
    if (i < had) old = p->sites[i];
    p->sites[i] = *s;
    if (!(s->bortle > 0)) p->sites[i].bortle = old.bortle;
    if (!(s->sqm > 0)) p->sites[i].sqm = old.sqm;
    if (!(s->nelm > 0)) p->sites[i].nelm = old.nelm;
    copy(p->sites[i].id, sizeof p->sites[i].id, id);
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
    if (!e.id[0]) new_id(e.id, sizeof e.id);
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
