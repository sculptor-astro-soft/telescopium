/* Telescopium — el catálogo de vidrios: el índice de refracción contra la longitud de onda.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
 *
 * Schott y Ohara con sus fórmulas de dispersión (Sellmeier o polinomio, de los catálogos de los fabricantes, vía
 * refractiveindex.info, CC0), la fluorita (Malitson 1963), algunos vidrios clásicos con plomo dados por nd y Vd, y
 * los del usuario en $XDG_CONFIG_HOME/telescopium/vidrios.txt, una línea por vidrio:
 *     NOMBRE nd Vd                                  (dispersión de un vidrio normal con ese Vd)
 *     NOMBRE sellmeier B1 C1 B2 C2 B3 C3            (C en µm²)
 * Sin GTK ni GLib.
 */
#ifndef TS_GLASS_H
#define TS_GLASS_H

enum { TS_GLASS_SCHOTT, TS_GLASS_OHARA, TS_GLASS_CLASSIC, TS_GLASS_CRYSTAL, TS_GLASS_USER, TS_GLASS_NCAT };
extern const char *const TS_GLASS_CATS[TS_GLASS_NCAT];   /* «Schott», «Ohara», «clásicos», «cristales», «del usuario» (N_) */

typedef struct {
    char   name[32];
    int    cat;
    int    kind;          /* 0: por nd y Vd; 1: Sellmeier con C²; 2: Sellmeier con C; 3: polinomio n² = c0 + Σ ci λ^ei */
    int    nc;
    double c[17];
    double lo, hi;        /* el rango de las fórmulas, µm */
    double nd, vd;
} TsGlass;

extern const TsGlass TS_GLASS_DATA[];
extern const int TS_GLASS_NDATA;

/* Todos los vidrios (catálogos, clásicos y los del usuario, leídos la primera vez). */
int ts_glass_count(void);
const TsGlass *ts_glass_at(int i);
const TsGlass *ts_glass_find(const char *name);       /* sin distinguir mayúsculas; NULL si no está */
double ts_glass_n(const TsGlass *g, double lambda_um);
const char *ts_glass_user_path(void);
void ts_glass_reload(void);                            /* después de cambiar el archivo del usuario */

/* Las rayas de Fraunhofer, µm */
#define TS_LINE_d 0.5875618
#define TS_LINE_e 0.5460740
#define TS_LINE_F 0.4861327
#define TS_LINE_C 0.6562725
#define TS_LINE_g 0.4358343

#endif
