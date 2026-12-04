/* Telescopium — los sistemas ópticos en JSON (dentro de un estudio o en un archivo suelto).
 *   { "name": "…", "aperture": 80, "obstruction": 0, "field_deg": 0.5, "focus": "best", "focus_shift": 0,
 *     "wavelengths": [ { "um": 0.5461, "weight": 1 }, … ],
 *     "surfaces": [ { "radius": 712.3, "conic": 0, "asphere": [0, 0, 0, 0], "thickness": 8, "glass": "N-BK7",
 *                     "semi_diameter": 0, "note": "crown" }, … ] }
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. Sin GTK ni GLib. */
#ifndef TS_RTIO_H
#define TS_RTIO_H

#include "raytrace.h"
#include "json.h"
#include "jsonw.h"

void rt_system_write(JW *w, const char *key, const RtSystem *s);
void rt_system_read(const JVal *o, RtSystem *s);
int  rt_system_save_file(const char *path, const RtSystem *s);
int  rt_system_load_file(const char *path, RtSystem *s, char *err, int nerr);

#endif
