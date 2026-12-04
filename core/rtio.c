/* Telescopium — los sistemas ópticos en JSON. Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "rtio.h"
#include "gettext.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

static const char *FOCUS[] = { "best", "paraxial", "fixed" };

void rt_system_write(JW *w, const char *key, const RtSystem *s)
{
    jw_obj(w, key);
    jw_str(w, "name", s->name);
    jw_num(w, "aperture", s->aperture);
    jw_num(w, "obstruction", s->obstruction);
    jw_num(w, "field_deg", s->field_deg);
    jw_str(w, "focus", FOCUS[s->focus >= 0 && s->focus < 3 ? s->focus : 0]);
    jw_num(w, "focus_shift", s->focus_shift);
    jw_arr(w, "wavelengths");
    for (int k = 0; k < s->nw; k++) {
        jw_obj(w, NULL);
        jw_num(w, "um", s->wl[k]);
        jw_num(w, "weight", s->wt[k]);
        jw_close_obj(w);
    }
    jw_close_arr(w);
    jw_arr(w, "surfaces");
    for (int i = 0; i < s->n; i++) {
        const RtSurf *f = &s->s[i];
        jw_obj(w, NULL);
        jw_num(w, "radius", f->r);
        jw_num(w, "conic", f->k);
        jw_arr(w, "asphere");
        for (int k = 0; k < 4; k++) jw_num(w, NULL, f->a[k]);
        jw_close_arr(w);
        jw_num(w, "thickness", f->t);
        jw_str(w, "glass", f->glass);
        jw_num(w, "semi_diameter", f->sd);
        jw_str(w, "note", f->note);
        jw_close_obj(w);
    }
    jw_close_arr(w);
    jw_close_obj(w);
}

static double num(const JVal *v, double d) { return json_is(v, J_NUM) ? v->num : d; }

void rt_system_read(const JVal *o, RtSystem *s)
{
    rt_system_init(s);
    if (!o) return;
    snprintf(s->name, sizeof s->name, "%s", json_str(json_get(o, "name"), ""));
    s->aperture = num(json_get(o, "aperture"), s->aperture);
    s->obstruction = num(json_get(o, "obstruction"), 0);
    s->field_deg = num(json_get(o, "field_deg"), s->field_deg);
    const char *fo = json_str(json_get(o, "focus"), "best");
    for (int k = 0; k < 3; k++) if (!strcmp(fo, FOCUS[k])) s->focus = k;
    s->focus_shift = num(json_get(o, "focus_shift"), 0);
    const JVal *wl = json_get(o, "wavelengths");
    if (json_len(wl) > 0) {
        s->nw = 0;
        for (int k = 0; k < json_len(wl) && s->nw < RT_MAXW; k++) {
            const JVal *e = json_at(wl, k);
            double um = num(json_get(e, "um"), 0);
            if (!(um > 0.2 && um < 3)) continue;
            s->wl[s->nw] = um;
            s->wt[s->nw] = num(json_get(e, "weight"), 1);
            s->nw++;
        }
        if (!s->nw) rt_system_init(s);
    }
    const JVal *sf = json_get(o, "surfaces");
    s->n = 0;
    for (int i = 0; i < json_len(sf) && s->n < RT_MAXS; i++) {
        const JVal *e = json_at(sf, i);
        RtSurf *f = &s->s[s->n++];
        memset(f, 0, sizeof *f);
        f->r = num(json_get(e, "radius"), 0);
        f->k = num(json_get(e, "conic"), 0);
        const JVal *a = json_get(e, "asphere");
        for (int k = 0; k < 4 && k < json_len(a); k++) f->a[k] = num(json_at(a, k), 0);
        f->t = num(json_get(e, "thickness"), 0);
        snprintf(f->glass, sizeof f->glass, "%s", json_str(json_get(e, "glass"), ""));
        f->sd = num(json_get(e, "semi_diameter"), 0);
        snprintf(f->note, sizeof f->note, "%s", json_str(json_get(e, "note"), ""));
    }
}

int rt_system_save_file(const char *path, const RtSystem *s)
{
    FILE *f = ts_open_tmp(path);
    if (!f) return 0;
    JW w;
    jw_begin(&w, f);
    jw_str(&w, "format", "telescopium-optical-system");
    jw_int(&w, "version", 1);
    rt_system_write(&w, "system", s);
    jw_end(&w);
    return ts_commit(f, path);
}

int rt_system_load_file(const char *path, RtSystem *s, char *err, int nerr)
{
    JVal *r = json_load(path);
    if (!r) { snprintf(err, nerr, _("no se pudo leer %s"), path); return 0; }
    const JVal *o = json_get(r, "system");
    if (!o) o = r;
    rt_system_read(o, s);
    json_free(r);
    if (!s->n) { snprintf(err, nerr, "%s", _("el archivo no tiene superficies")); return 0; }
    return 1;
}
