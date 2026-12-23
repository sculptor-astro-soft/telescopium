/* El perfil del observador compartido por las apps de Sculptor Astro Soft: quién observa, desde dónde y con qué.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Es el mismo formato que el perfil de las apps Android (ProfileShare.kt: "format": "sculptor-profile", versión 2), con
 * sus mismos nombres. Está en
 *     $XDG_CONFIG_HOME/sculptor-astro-soft/profile.json   (~/.config/sculptor-astro-soft/profile.json)
 * junto al idioma elegido para toda la familia. Cualquier app de escritorio lo lee; la que lo cambia lo guarda entero
 * y anota su nombre y la hora. Las claves que una app no conoce se conservan al guardar, también las que están dentro
 * de un equipo o de un lugar, para no borrar lo que agregue otra.
 *
 *   {
 *     "format": "sculptor-profile", "version": 2,
 *     "updated": 1796263200000,          ms desde 1970, del último cambio, en cualquier app
 *     "source": "ephemerides",           la app que lo cambió
 *     "observer": "…",
 *     "gear": [ { "id": "…", "kind": "telescope", "name": "Refractor 80/1200",
 *                 "aperture": 80, "focal": 1200 },                      mm
 *               { "id": "…", "kind": "eyepiece", "name": "12.5 mm", "focal": 12.5, "afov": 52 },
 *               { "id": "…", "kind": "barlow", "name": "Barlow 2×", "factor": 2 },
 *               { "id": "…", "kind": "binocular", "name": "10×50", "aperture": 50, "magnification": 10,
 *                 "tfov": 6.5 } ],                                       tfov: el campo real (°)
 *               kind: telescope, binocular, eyepiece, barlow, filter, camera, mount, other
 *     "places": [ { "id": "…", "name": "Montevideo", "lat": -34.9, "lon": -56.16, "elev": 30,
 *                   "tz": "America/Montevideo", "default": true } ]
 *               lat y lon en grados (WGS 84, Este positiva), elev en m; tz: el huso de la base de husos horarios, o
 *               "GMT-03:00" si es una diferencia fija; sin la clave, la hora del sistema. default: el lugar en uso.
 *               Si se saben: bortle (clase), sqm (mag/″² en el cenit) y nelm (magnitud límite a ojo).
 *               Android agrega min_alt, que acá solo se conserva.
 *   }
 *
 * La versión 1 de escritorio (sites, site, height, tz en horas y binoculars con el campo en afov) se lee igual, y al
 * guardar pasa a la 2.
 *
 * Sin GTK ni GLib: lo usan también las pruebas. Módulo común: el mismo archivo en las apps que lo usen.
 */
#ifndef SAS_PROFILE_H
#define SAS_PROFILE_H

#define SAS_PROFILE_FORMAT "sculptor-profile"

typedef struct {
    char   id[48];
    char   kind[16];          /* "telescope", "binoculars" ("binocular" en el archivo), "eyepiece", "barlow", "filter",
                               * "camera", "mount", "other" */
    char   name[96];
    double aperture, focal;   /* mm; NAN si no se sabe */
    double afov;              /* campo aparente de un ocular, o real de unos binoculares (tfov en el archivo) (°); NAN si no */
    double factor;            /* de una Barlow o un reductor; NAN si no */
    double magnification;     /* aumento de unos binoculares ; NAN si no */
} SasGear;

typedef struct {
    char   name[64];
    double lat, lon, height;
    double tz_hours;          /* sin tz: la diferencia fija con UTC, o NAN, la hora del sistema */
    char   tz[48];            /* el huso con nombre, "America/Montevideo"; "" si no hay */
    char   id[48];            /* "" en uno nuevo: se le inventa al agregarlo */
    double bortle, sqm, nelm; /* clase de Bortle, brillo en el cenit (mag/″²) y magnitud límite a ojo; 0 si no se sabe */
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
    void  *orig;              /* el archivo como se leyó (JVal): de ahí salen las de cada equipo y de cada lugar */
} SasProfile;

/* La ruta del archivo (en un búfer estático). */
const char *sas_profile_path(void);

/* Lee el perfil. 1 si había uno válido; 0 si no existe o no es un perfil (queda vacío, current = −1). */
int  sas_profile_load(SasProfile *p, const char *path);
/* Guarda el perfil, con updated = ahora y source = app. Escribe en un temporal y lo renombra. 1 si se pudo. */
int  sas_profile_save(SasProfile *p, const char *path, const char *app);
void sas_profile_free(SasProfile *p);

/* Agrega o reemplaza (por nombre) un sitio y lo deja en uso; devuelve su índice. Al reemplazar conserva el id y,
 * si vienen en 0, bortle, sqm y nelm. */
int  sas_profile_set_site(SasProfile *p, const SasSite *s);
void sas_profile_remove_site(SasProfile *p, int i);
/* Agrega o reemplaza (por id) un equipo; con id vacío le inventa uno. Devuelve su índice. */
int  sas_profile_set_gear(SasProfile *p, const SasGear *g);
void sas_profile_remove_gear(SasProfile *p, int i);

#endif
