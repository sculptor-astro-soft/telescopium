/* Telescopium — los instrumentos (ver scopes.h).
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "scopes.h"
#include "json.h"

#include <ctype.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

const char *ts_scopes_path(void)
{
    static char path[1024];
    const char *x = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
    if (x && x[0] == '/') snprintf(path, sizeof path, "%s/telescopium/instruments.json", x);
    else snprintf(path, sizeof path, "%s/.config/telescopium/instruments.json", home ? home : ".");
    return path;
}

void ts_scopes_free(TsScopes *l)
{
    free(l->s);
    free(l->hidden);
    memset(l, 0, sizeof *l);
}

int ts_type_from_key(const char *key)
{
    for (int t = 0; t < TS_NTYPES; t++) if (key && !strcmp(key, TS_TYPE_KEYS[t])) return t;
    return TS_OTHER;
}

static int has(const char *low, const char *w) { return strstr(low, w) != NULL; }

int ts_type_from_name(const char *name, double aperture, double focal)
{
    char low[128];
    size_t i = 0;
    for (; name && name[i] && i < sizeof low - 2; i++) low[i + 1] = (char)tolower((unsigned char)name[i]);
    low[0] = ' ';
    low[i + 1] = 0;
    if (has(low, "sct") || has(low, "schmidt") || has(low, "c8") || has(low, "c9") || has(low, "c11") || has(low, "c14") ||
        has(low, "lx200") || has(low, "nexstar")) return TS_SCT;
    if (has(low, "mak") || has(low, "etx")) return TS_MAK;
    if (has(low, "ritchey") || has(low, " rc")) return TS_RC;
    if (has(low, "cass")) return TS_CASS;
    if (has(low, "newton") || has(low, "dob") || has(low, "reflector") || has(low, "reflect")) return TS_NEWTON;
    if (has(low, "apo") || has(low, " ed") || has(low, "fpl") || has(low, "triplet") || has(low, "triplete") ||
        has(low, "fluorit")) return TS_APO;
    if (has(low, "refract") || has(low, "acrom") || has(low, "achrom")) return TS_ACHRO;
    /* sin pistas: los rápidos y grandes suelen ser newtonianos; el resto, refractores */
    if (aperture >= 130 && focal > 0 && focal / aperture < 8) return TS_NEWTON;
    return TS_ACHRO;
}

static void copy(char *dst, size_t n, const char *src) { snprintf(dst, n, "%s", src ? src : ""); }

static int grow(TsScopes *l)
{
    TsScope *s = realloc(l->s, sizeof *s * (size_t)(l->n + 1));
    if (!s) return -1;
    l->s = s;
    int *h = realloc(l->hidden, sizeof *h * (size_t)(l->n + 1));
    if (!h) return -1;
    l->hidden = h;
    l->hidden[l->n] = 0;
    return l->n++;
}

int ts_scopes_set(TsScopes *l, const TsScope *s)
{
    for (int i = 0; i < l->n; i++)
        if ((s->id[0] && !strcmp(l->s[i].id, s->id)) || (!s->id[0] && !l->s[i].id[0] && !strcmp(l->s[i].name, s->name))) {
            l->s[i] = *s;
            return i;
        }
    int k = grow(l);
    if (k < 0) return -1;
    l->s[k] = *s;
    return k;
}

int ts_scopes_load(TsScopes *l, const char *path)
{
    memset(l, 0, sizeof *l);
    JVal *root = json_load(path);
    if (!root) return 0;
    JVal *arr = json_get(root, "instruments");
    for (int i = 0; i < json_len(arr); i++) {
        JVal *o = json_at(arr, i);
        TsScope s;
        ts_scope_init(&s);
        copy(s.id, sizeof s.id, json_str(json_get(o, "id"), ""));
        copy(s.name, sizeof s.name, json_str(json_get(o, "name"), ""));
        s.type = ts_type_from_key(json_str(json_get(o, "type"), "other"));
        s.aperture = json_num(json_get(o, "aperture"), s.aperture);
        s.focal = json_num(json_get(o, "focal"), s.focal);
        s.obstruction = json_num(json_get(o, "obstruction"), 0);
        s.vanes = (int)json_num(json_get(o, "vanes"), 0);
        s.vane_mm = json_num(json_get(o, "vane_mm"), 0);
        s.vane_angle = json_num(json_get(o, "vane_angle"), 0);
        copy(s.camera, sizeof s.camera, json_str(json_get(o, "camera"), ""));
        s.pixel_um = json_num(json_get(o, "pixel_um"), 0);
        {
            /* la luz: si el archivo es de antes, los valores típicos del tipo */
            TsScope d;
            ts_scope_init(&d);
            ts_scope_type_defaults(&d, s.type);
            s.mirrors = (int)json_num(json_get(o, "mirrors"), d.mirrors);
            s.reflect = json_num(json_get(o, "reflectivity"), d.reflect);
            s.glass = (int)json_num(json_get(o, "glass_surfaces"), d.glass);
            s.transmit = json_num(json_get(o, "transmission"), d.transmit);
        }
        if (s.aperture <= 0) continue;
        int k = ts_scopes_set(l, &s);
        if (k >= 0) l->hidden[k] = json_bool(json_get(o, "hidden"), 0);
    }
    json_free(root);
    return 1;
}

static void put_str(FILE *f, const char *s)
{
    fputc('"', f);
    for (; *s; s++) {
        unsigned char c = (unsigned char)*s;
        if (c == '"' || c == '\\') fprintf(f, "\\%c", c);
        else if (c < 0x20) fprintf(f, "\\u%04x", c);
        else fputc(c, f);
    }
    fputc('"', f);
}

static int mkdirs(const char *path)
{
    char d[1024];
    snprintf(d, sizeof d, "%s", path);
    char *slash = strrchr(d, '/');
    if (!slash) return 0;
    *slash = 0;
    for (char *p = d + 1; *p; p++)
        if (*p == '/') { *p = 0; mkdir(d, 0755); *p = '/'; }
    mkdir(d, 0755);
    return 0;
}

int ts_scopes_save(const TsScopes *l, const char *path)
{
    mkdirs(path);
    char tmp[1100];
    snprintf(tmp, sizeof tmp, "%s.tmp", path);
    FILE *f = fopen(tmp, "w");
    if (!f) return 0;
    fprintf(f, "{\n  \"format\": \"telescopium-instruments\",\n  \"version\": 1,\n  \"instruments\": [");
    for (int i = 0; i < l->n; i++) {
        const TsScope *s = &l->s[i];
        fprintf(f, "%s\n    { \"id\": ", i ? "," : "");
        put_str(f, s->id);
        fprintf(f, ", \"name\": ");
        put_str(f, s->name);
        fprintf(f, ", \"type\": \"%s\",\n      \"aperture\": %.6g, \"focal\": %.6g, \"obstruction\": %.4g, \"vanes\": %d, "
                   "\"vane_mm\": %.4g, \"vane_angle\": %.4g,\n      \"camera\": ",
                TS_TYPE_KEYS[s->type >= 0 && s->type < TS_NTYPES ? s->type : TS_OTHER], s->aperture, s->focal,
                s->obstruction, s->vanes, s->vane_mm, s->vane_angle);
        put_str(f, s->camera);
        fprintf(f, ", \"pixel_um\": %.4g,\n      \"mirrors\": %d, \"reflectivity\": %.4g, \"glass_surfaces\": %d, \"transmission\": %.4g, "
                   "\"hidden\": %s }", s->pixel_um, s->mirrors, s->reflect, s->glass, s->transmit, l->hidden[i] ? "true" : "false");
    }
    fprintf(f, "\n  ]\n}\n");
    if (fclose(f) != 0) { unlink(tmp); return 0; }
    if (rename(tmp, path) != 0) { unlink(tmp); return 0; }
    return 1;
}

int ts_scopes_merge_profile(TsScopes *l, const SasProfile *p)
{
    int added = 0;
    for (int g = 0; g < p->ngear; g++) {
        const SasGear *e = &p->gear[g];
        if (strcmp(e->kind, "telescope") || !e->id[0] || !(e->aperture > 0)) continue;
        int found = -1;
        for (int i = 0; i < l->n; i++) if (!strcmp(l->s[i].id, e->id)) { found = i; break; }
        if (found >= 0) {   /* el perfil manda en el nombre, la abertura y la focal */
            TsScope *s = &l->s[found];
            copy(s->name, sizeof s->name, e->name);
            s->aperture = e->aperture;
            if (e->focal > 0) s->focal = e->focal;
            continue;
        }
        TsScope s;
        ts_scope_init(&s);
        copy(s.id, sizeof s.id, e->id);
        copy(s.name, sizeof s.name, e->name);
        s.aperture = e->aperture;
        s.focal = e->focal > 0 ? e->focal : e->aperture * 10;
        ts_scope_type_defaults(&s, ts_type_from_name(e->name, s.aperture, s.focal));
        if (ts_scopes_set(l, &s) >= 0) added++;
    }
    return added;
}

void ts_scopes_examples(TsScopes *l)
{
    static const struct { const char *name; int type; double ap, fl; } EX[] = {
        { "Refractor 80/1200", TS_ACHRO, 80, 1200 },
        { "Newtoniano 200/1200", TS_NEWTON, 200, 1200 },
        { "Schmidt-Cassegrain 203/2032", TS_SCT, 203, 2032 },
    };
    for (size_t i = 0; i < sizeof EX / sizeof *EX; i++) {
        TsScope s;
        ts_scope_init(&s);
        copy(s.name, sizeof s.name, EX[i].name);
        s.aperture = EX[i].ap;
        s.focal = EX[i].fl;
        ts_scope_type_defaults(&s, EX[i].type);
        ts_scopes_set(l, &s);
    }
}

int ts_scopes_visible(const TsScopes *l)
{
    int k = 0;
    for (int i = 0; i < l->n; i++) k += !l->hidden[i];
    return k;
}

void ts_scopes_load_all(TsScopes *l)
{
    ts_scopes_load(l, ts_scopes_path());
    SasProfile p;
    if (sas_profile_load(&p, sas_profile_path())) ts_scopes_merge_profile(l, &p);
    sas_profile_free(&p);
    if (!ts_scopes_visible(l)) ts_scopes_examples(l);
}

int ts_scopes_store(TsScopes *l, TsScope *s)
{
    SasProfile p;
    sas_profile_load(&p, sas_profile_path());
    SasGear g;
    int found = -1;
    for (int i = 0; s->id[0] && i < p.ngear; i++) if (!strcmp(p.gear[i].id, s->id)) { found = i; break; }
    if (found >= 0) g = p.gear[found];   /* lo que el perfil tenga de más (campo del ocular…) se conserva */
    else {
        memset(&g, 0, sizeof g);
        copy(g.id, sizeof g.id, s->id);
        g.afov = g.factor = g.magnification = NAN;
    }
    copy(g.kind, sizeof g.kind, "telescope");
    copy(g.name, sizeof g.name, s->name);
    g.aperture = s->aperture;
    g.focal = s->focal;
    int k = sas_profile_set_gear(&p, &g);
    if (k >= 0) {
        copy(s->id, sizeof s->id, p.gear[k].id);
        sas_profile_save(&p, sas_profile_path(), "telescopium");
    }
    sas_profile_free(&p);
    /* un ejemplo sin id que ahora tiene uno: sale de la lista con su nombre viejo */
    for (int i = 0; i < l->n; i++)
        if (!l->s[i].id[0] && !strcmp(l->s[i].name, s->name) && s->id[0]) { l->s[i] = *s; l->hidden[i] = 0; goto save; }
    {
        int i = ts_scopes_set(l, s);
        if (i >= 0) l->hidden[i] = 0;
    }
save:
    if (!ts_scopes_save(l, ts_scopes_path())) return -1;
    for (int i = 0; i < l->n; i++) if (!strcmp(l->s[i].id, s->id) && !strcmp(l->s[i].name, s->name)) return i;
    return -1;
}

void ts_scopes_hide(TsScopes *l, int i)
{
    if (i < 0 || i >= l->n) return;
    if (l->s[i].id[0]) l->hidden[i] = 1;   /* en el perfil sigue: si se borrara, volvería a entrar al leerlo */
    else {
        memmove(l->s + i, l->s + i + 1, sizeof *l->s * (size_t)(l->n - i - 1));
        memmove(l->hidden + i, l->hidden + i + 1, sizeof *l->hidden * (size_t)(l->n - i - 1));
        l->n--;
    }
    ts_scopes_save(l, ts_scopes_path());
}
