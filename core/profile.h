/* El perfil del observador compartido por las apps de Sculptor Astro Soft: quién observa, desde dónde y con qué.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Es el mismo formato que el sculptor_profile.json de las apps Android (ProfileShare.kt: "format": "sculptor-profile",
 * versión 1, con el observador y el equipo), más los sitios, que en escritorio se comparten también. Está en
 *     $XDG_CONFIG_HOME/sculptor-astro-soft/profile.json   (~/.config/sculptor-astro-soft/profile.json)
 * junto al idioma elegido para toda la familia. Cualquier app de escritorio lo lee; la que lo cambia lo guarda entero
 * y anota su nombre y la hora. Las claves que una app no conoce se conservan al guardar, para no borrar lo que agregue
 * otra.
 *
 *   {
 *     "format": "sculptor-profile", "version": 1,
 *     "updated": 1796263200000,          ms desde 1970, del último cambio, en cualquier app
 *     "source": "ephemerides",           la app que lo cambió
 *     "observer": "…",
 *     "gear": [ { "id": "…", "kind": "telescope", "name": "Refractor 80/1200",
 *                 "aperture": 80, "focal": 1200 },                      mm
 *               { "id": "…", "kind": "eyepiece", "name": "12.5 mm", "focal": 12.5, "afov": 52 },
 *               { "id": "…", "kind": "barlow", "name": "Barlow 2×", "factor": 2 } ],
 *               { "id": "…", "kind": "binoculars", "name": "10×50", "aperture": 50, "magnification": 10,
 *                 "afov": 6.5 },     binoculares: solo en escritorio (las apps Android los ven como "other")
 *               kind: telescope, binoculars, eyepiece, barlow, filter, camera, mount, other
 *     "sites": [ { "name": "Montevideo", "lat": -34.9, "lon": -56.16, "height": 30, "tz": -3 } ],
 *               lat y lon en grados (WGS 84, Este positiva), height en m; tz en horas, sin la clave = la del sistema
 *     "site": "Montevideo"               el sitio en uso
 *   }
 *
 * Sin GTK ni GLib: lo usan también las pruebas. Módulo común: el mismo archivo en las apps que lo usen.
 */
#ifndef SAS_PROFILE_H
#define SAS_PROFILE_H

#define SAS_PROFILE_FORMAT "sculptor-profile"

typedef struct {
    char   id[48];
    char   kind[16];          /* "telescope", "binoculars", "eyepiece", "barlow", "filter", "camera", "mount", "other" */
    char   name[96];
    double aperture, focal;   /* mm; NAN si no se sabe */
    double afov;              /* campo aparente de un ocular, o real de unos binoculares (°); NAN si no */
    double factor;            /* de una Barlow o un reductor; NAN si no */
    double magnification;     /* aumento de unos binoculares ("binoculars", solo escritorio); NAN si no */
} SasGear;

typedef struct {
    char   name[64];
    double lat, lon, height;
    double tz_hours;          /* NAN: la hora del sistema */
} SasSite;

typedef struct {
    long long updated;        /* ms */
    char   source[32];
    char   observer[96];
    int    ngear, nsites;
    SasGear *gear;
    SasSite *sites;
    int    current;           /* índice del sitio en uso; −1 si no hay sitios */
    void  *extra;             /* las claves que esta app no conoce (JVal), para guardarlas de vuelta */
} SasProfile;

/* La ruta del archivo (en un búfer estático). */
const char *sas_profile_path(void);

/* Lee el perfil. 1 si había uno válido; 0 si no existe o no es un perfil (queda vacío, current = −1). */
int  sas_profile_load(SasProfile *p, const char *path);
/* Guarda el perfil, con updated = ahora y source = app. Escribe en un temporal y lo renombra. 1 si se pudo. */
int  sas_profile_save(SasProfile *p, const char *path, const char *app);
void sas_profile_free(SasProfile *p);

/* Agrega o reemplaza (por nombre) un sitio y lo deja en uso; devuelve su índice. */
int  sas_profile_set_site(SasProfile *p, const SasSite *s);
void sas_profile_remove_site(SasProfile *p, int i);
/* Agrega o reemplaza (por id) un equipo; con id vacío le inventa uno. Devuelve su índice. */
int  sas_profile_set_gear(SasProfile *p, const SasGear *g);
void sas_profile_remove_gear(SasProfile *p, int i);

#endif
