/* Telescopium — línea de comandos, sin ventana: simular un telescopio, ver el informe y guardar las vistas en PNG o
 * las curvas en CSV.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "cli.h"
#include "draw.h"
#include "settings.h"
#include "sim.h"
#include "version.h"
#include "i18n.h"
#include "report.h"
#include "../core/rtio.h"
#include "imgload.h"
#include "sttext.h"
#include "../core/profile.h"
#include "../core/scopes.h"
#include "../core/studies.h"

#include <cairo.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char *CMDS[] = { "--sim", "--startest", "--seeing", "--sheet", "--system", "--list", "--help", "-h", "--version", NULL };

int ts_cli_wants(int argc, char **argv)
{
    for (int i = 1; i < argc; i++)
        for (int k = 0; CMDS[k]; k++)
            if (!strcmp(argv[i], CMDS[k])) return 1;
    return 0;
}

static void usage(void)
{
    printf(_("Uso:\n"
             "  telescopium                          la ventana\n"
             "  telescopium --list                   los instrumentos (los del perfil compartido y los propios)\n"
             "  telescopium --sim [opciones]         simular sin ventana: informe, vistas en PNG, curvas en CSV\n"
             "  telescopium --startest EXTRA INTRA [opciones]\n"
             "                                       analizar un star test: dos imágenes (PNG, JPG, TIFF, FITS) o videos SER\n"
             "  telescopium --seeing VIDEO [opciones] medir el seeing con un video SER (o una carpeta de cuadros) de una estrella\n"
             "  telescopium --sheet [opciones]       las características del instrumento (resolución, luz, magnitudes…)\n"
             "  telescopium --system [ARCHIVO] [opciones]   un sistema óptico con trazado de rayos (diagramas de puntos…)\n"
             "\nEl telescopio (por defecto el último que se usó en la ventana):\n"
             "  --instrument NOMBRE   uno de la lista (o el principio de su nombre)\n"
             "  --type T              achromat, apochromat, newtonian, cassegrain, ritchey-chretien, sct, maksutov, other\n"
             "  --aperture MM  --focal MM\n"
             "  --obstruction F       obstrucción central, fracción del diámetro (0,33) o en %% (33%%)\n"
             "  --vanes N  --vane-mm MM  --vane-angle GRADOS     la araña\n"
             "\nLas aberraciones (ondas RMS, o P-V con --pv):\n"
             "  --defocus C  --spherical C  --spherical2 C  --spherical3 C  --astigmatism C  --coma C  --trefoil C  --turned-edge C\n"
             "  --astigmatism-angle G  --coma-angle G  --trefoil-angle G  --turned-edge-start R (0,85)\n"
             "  --pv                  los coeficientes son el pico a valle de cada término\n"
             "  --perfect             sin aberraciones\n"
             "\nLa simulación y las salidas:\n"
             "  --lambda NM           longitud de onda (550)\n"
             "  --star-defocus W      desenfoque del star test, ondas P-V (5)\n"
             "  --png ARCHIVO         la vista en PNG\n"
             "  --view V              focus, startest, wavefront, mtf, ee o ronchi (startest)\n"
             "  --size ANCHOxALTO     tamaño del PNG (1000x640)\n"
             "  --zoom R              medio campo de la imagen en foco, λ/D (5)\n"
             "  --stretch S           linear, gamma o log (gamma)\n"
             "  --interferogram       el frente de onda como franjas\n"
             "  --night               en rojo, visión nocturna\n"
             "  --pdf ARCHIVO.pdf     el informe en PDF (con --title TÍTULO)\n"
             "  --mtf ARCHIVO.csv     la MTF\n"
             "  --ee ARCHIVO.csv      la energía encerrada\n"
             "\nEl star test (además de --instrument, --type, --aperture, --focal, --obstruction, --png, --pdf y --title):\n"
             "  --pixel UM            el píxel de la cámara (el del instrumento si lo tiene)\n"
             "  --barlow X            la amplificación delante de la cámara (1)\n"
             "  --lambda NM           (540)\n"
             "  --channel C           red, green, blue o mean (green)\n"
             "  --dz-extra MM  --dz-intra MM   el desenfoque medido en el enfocador, para comprobar\n"
             "  --star-distance M     estrella artificial a M metros (la focal efectiva y, en un newtoniano, la esférica)\n"
             "  --symmetric           el mismo desenfoque en las dos\n"
             "  --no-gamma  --no-z37  sin ajustar la gamma o la esférica 3.ª\n"
             "  --save                guardarlo también como estudio, para verlo en la ventana\n"
             "\nEl seeing (además de --instrument, --aperture, --focal, --pixel, --barlow, --lambda, --channel, --png, --pdf,\n"
             "--title y --save):\n"
             "  --scale S             la escala en ″/px (en lugar de la cámara y la focal)\n"
             "  --exp MS              la exposición de cada cuadro\n"
             "  --fps F               si el video no trae marcas de tiempo\n"
             "  --star NOMBRE         la estrella (Sirio, Achernar, alf Cen…): con el lugar y la hora da la altura\n"
             "  --altitude G          la altura de la estrella, si no se calcula\n"
             "  --lat G  --lon G      el lugar (por defecto, el del perfil compartido)\n"
             "  --L0 M                escala externa (25; 0 = infinita)\n"
             "  --rejection N         rechazo a N sigma (3; 0 = no)\n"
             "  --high-pass S         quitar además lo más lento que S segundos\n"
             "  --drift-degree N      grado del polinomio de la deriva (2)\n"
             "  --axis A              auto, both, minor, x o y\n"
             "  --drift-scale D       auto, yes o no: la escala con la deriva sidérea\n"
             "  --from S  --to S      analizar solo ese tramo\n"
             "\nLas características (además de las opciones del telescopio, --pdf y --png):\n"
             "  --mirrors N  --reflectivity R  --glass N  --transmission T   espejos y superficies de vidrio\n"
             "  --coating C           uncoated, coated, fully-coated, multi-coated, fully-multi-coated o premium\n"
             "  --mirror-coating C    aluminum, enhanced, silver o dielectric\n"
             "  --nelm M              magnitud límite a simple vista (6)\n"
             "  --sqm M               brillo del cielo, mag/″² (20,5)\n"
             "  --seeing S            ″ (2,5)\n"
             "  --qe Q  --read-noise E   la cámara (0,5 y 2 e⁻, una CMOS color)\n"
             "  --exposures A,B,C     segundos (1,30,300)\n"
             "  --diagonal D          none, dielectric, enhanced, aluminum o prism (dielectric)\n"));
    printf("%s", _("\nMás de la simulación (--sim), como en Aberrator:\n"
             "  --zone H[,R,A]        una zona: alto en ondas P-V, radio y medio ancho (0,7 y 0,06 del radio)\n"
             "  --roughness RMS[,T,N] rugosidad en ondas RMS, tamaño de las ondulaciones (0,08 de D) y n.º\n"
             "  --tube PV[,G]         corrientes en el tubo, ondas P-V, del lado de G grados (90)\n"
             "  --light L             mono, visual o rgb: una λ, o luz blanca como la ve el ojo o una cámara color\n"
             "  --traced  --ideal     el objetivo trazado con rayos según el tipo (su color y su esférica), o ideal\n"
             "  --glasses A,B         los vidrios del refractor trazado (N-BK7,F2; S-FPL53,S-BSM2 en el apo)\n"
             "  --seeing S            seeing a 500 nm en ″ (0: sin atmósfera; --clear-sky lo saca)\n"
             "  --exposure E          short (un cuadro), long o stacked (larga recentrada, como un apilado)\n"
             "  --frame N             otro cuadro instantáneo de la turbulencia\n"
             "  --double S[,DM,AP]    una doble: separación ″, Δm y ángulo de posición (--single la saca)\n"
             "  --ronchi L[,N]        la red de Ronchi: líneas/mm y líneas sobre la pupila (4 y 4), con --view ronchi\n"));
    printf("%s", _("\nUn sistema óptico (--system ARCHIVO.json, o una plantilla):\n"
                   "  --templates           las plantillas\n"
                   "  --template T          singlet, doublet, doublet-air, ed-doublet, sphere, newtonian, cassegrain, rc,\n"
                   "                        dall-kirkham, sct, maksutov o schmidt (doublet)\n"
                   "  --aperture MM  --focal MM   para la plantilla (80 y 1200)\n"
                   "  --glasses A,B         los vidrios de un doblete (N-BK7,F2; S-FPL53,S-BSM2 en el ED)\n"
                   "  --field GRADOS        el semicampo\n"
                   "  --obstruction E       la obstrucción central\n"
                   "  --focus F             best, paraxial o fixed; --focus-shift MM lo corre\n"
                   "  --view V              para --png: dashboard, spots, longitudinal, fans, wavefront o layout\n"
                   "  --save ARCHIVO.json   guardar el sistema\n"));
}

static double num(const char *s)
{
    char *e;
    double v = strtod(s, &e);
    if (e && *e == '%') v /= 100;
    return v;
}

static int cmd_list(void)
{
    TsScopes l;
    ts_scopes_load_all(&l);
    for (int i = 0; i < l.n; i++) {
        if (l.hidden[i]) continue;
        const TsScope *s = &l.s[i];
        printf("%-32s %-24s %5.0f mm f/%-5.1f", s->name, _(TS_TYPE_NAMES[s->type]), s->aperture,
               s->aperture > 0 ? s->focal / s->aperture : 0);
        if (s->obstruction > 0) printf(_("  obstrucción %.0f %%"), 100 * s->obstruction);
        if (s->vanes > 0) printf(_("  araña %d × %.1f mm"), s->vanes, s->vane_mm);
        printf("%s\n", s->id[0] ? "" : _("  (ejemplo)"));
    }
    ts_scopes_free(&l);
    return 0;
}

static int find_scope(const TsScopes *l, const char *q)
{
    for (int i = 0; i < l->n; i++) if (!l->hidden[i] && (!strcasecmp(l->s[i].name, q) || !strcmp(l->s[i].id, q))) return i;
    for (int i = 0; i < l->n; i++) if (!l->hidden[i] && !strncasecmp(l->s[i].name, q, strlen(q))) return i;
    return -1;
}

static int write_csv(const char *path, const char *head, const double *x, const double *const *cols, int ncols, int n)
{
    FILE *f = fopen(path, "w");
    if (!f) { fprintf(stderr, "telescopium: %s\n", path); return 1; }
    fprintf(f, "%s\n", head);
    for (int i = 0; i < n; i++) {
        fprintf(f, "%.5f", x[i]);
        for (int c = 0; c < ncols; c++) fprintf(f, ",%.6f", cols[c][i]);
        fprintf(f, "\n");
    }
    fclose(f);
    return 0;
}

static void report(const Sim *s)
{
    const TsScope *sc = &s->scope;
    printf("%s\n", sc->name[0] ? sc->name : _("(sin nombre)"));
    printf(_("  %s, %.0f mm f/%.2f (focal %.0f mm)\n"), _(TS_TYPE_NAMES[sc->type]), sc->aperture, sim_fratio(s), sc->focal);
    if (sc->obstruction > 0) printf(_("  obstrucción central %.0f %% del diámetro\n"), 100 * sc->obstruction);
    if (sc->vanes > 0) printf(_("  araña de %d brazos de %.1f mm\n"), sc->vanes, sc->vane_mm);
    printf(_("  longitud de onda %.0f nm, λ/D = %.3f″\n"), s->lambda_nm, sim_lambda_d(s));
    for (int k = 0; k < TS_AB_N; k++) {
        if (s->ab.c[k] == 0) continue;
        printf(_("  %-22s %.4f ondas RMS  (%.4f P-V)"), _(TS_AB_NAMES[k]), s->ab.c[k],
               s->ab.c[k] * ts_term_pv(k, s->ab.tde_start));
        if (TS_AB_HAS_ANGLE[k]) printf(_("  a %.0f°"), s->ab.angle[k]);
        printf("\n");
    }
    const TsAberr *a = &s->ab;
    if (a->zone_h != 0) printf(_("  zona de %+.3f ondas P-V en %.2f del radio (ancho %.2f)\n"), a->zone_h, a->zone_r, a->zone_w);
    if (a->rough_rms > 0) printf(_("  rugosidad de %.3f ondas RMS, ondulaciones de %.2f del diámetro\n"), a->rough_rms, a->rough_scale);
    if (a->tube_pv != 0) printf(_("  corrientes en el tubo: %.3f ondas P-V del lado de %.0f°\n"), a->tube_pv, a->tube_angle);
    char cond[640];
    draw_sim_conditions(s, cond, sizeof cond);
    if (cond[0]) printf("  %s\n", cond);
    printf(_("Frente de onda: P-V %.4f ondas (λ/%.1f), RMS %.4f ondas (λ/%.1f)\n"), s->pup.pv,
           s->pup.pv > 1e-9 ? 1 / s->pup.pv : INFINITY, s->pup.rms, s->pup.rms > 1e-9 ? 1 / s->pup.rms : INFINITY);
    if (sim_poly(s) || s->cond.design || s->r0_mm > 0) printf(_("Strehl %.4f (en foco, con todo lo de arriba)\n"), s->strehl);
    else printf(_("Strehl %.4f (Maréchal %.4f)\n"), s->strehl, s->marechal);
    printf(_("Energía encerrada: 50 %% en %.2f λ/D (%.3f″), 80 %% en %.2f λ/D (%.3f″)\n"), s->ee50, s->ee50 * sim_lambda_d(s),
           s->ee80, s->ee80 * sim_lambda_d(s));
    printf(_("Star test a ±%.1f ondas: ±%.3f mm en el enfocador\n"), s->defocus, sim_focus_shift(s));
    if (sc->pixel_um > 0)
        printf(_("Cámara %s, píxel de %.2f µm: %.3f″/px, %.2f px por λ/D (Nyquist pide 2: f/%.1f)\n"), sc->camera,
               sc->pixel_um, ts_plate_scale(sc->pixel_um, sc->focal), sim_lambda_d(s) / ts_plate_scale(sc->pixel_um, sc->focal),
               ts_nyquist_fratio(sc->pixel_um, s->lambda_nm));
}

static int cmd_sim(int argc, char **argv)
{
    Settings st;
    settings_load(&st);
    Sim s;
    sim_init(&s);
    s.lambda_nm = st.lambda_nm;
    s.defocus = st.defocus;
    s.ab = st.ab;
    s.cond = st.cond;
    TsScopes l;
    ts_scopes_load_all(&l);
    int k = st.instrument[0] ? find_scope(&l, st.instrument) : -1;
    if (k < 0) for (int i = 0; i < l.n && k < 0; i++) if (!l.hidden[i]) k = i;
    if (k >= 0) s.scope = l.s[k];
    DrawOpts o = st.draw;
    const char *png = NULL, *mtf = NULL, *ee = NULL, *pdf = NULL, *title = NULL;
    int W = 1000, H = 640, pv = 0, named = 0, custom = 0;
    double coef[TS_AB_N];
    int set[TS_AB_N] = { 0 };
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
#define OPT(name) (!strcmp(a, name) && v && (++i, 1))
        if (!strcmp(a, "--sim")) continue;
        else if (!strcmp(a, "--pv")) pv = 1;
        else if (!strcmp(a, "--perfect")) { ts_aberr_zero(&s.ab); ts_cond_default(&s.cond); }
        else if (!strcmp(a, "--interferogram")) o.interferogram = 1;
        else if (!strcmp(a, "--night")) o.night = 1;
        else if (OPT("--instrument")) {
            int j = find_scope(&l, v);
            if (j < 0) { fprintf(stderr, _("telescopium: no hay un instrumento «%s» (telescopium --list)\n"), v); return 1; }
            s.scope = l.s[j];
            named = 1;
        }
        else if (OPT("--type")) { ts_scope_type_defaults(&s.scope, ts_type_from_key(v)); custom = 1; }
        else if (OPT("--aperture")) { s.scope.aperture = num(v); custom = 1; }
        else if (OPT("--focal")) s.scope.focal = num(v);
        else if (OPT("--obstruction")) { double e = num(v); s.scope.obstruction = e > 1 ? e / 100 : e; }
        else if (OPT("--vanes")) s.scope.vanes = atoi(v);
        else if (OPT("--vane-mm")) s.scope.vane_mm = num(v);
        else if (OPT("--vane-angle")) s.scope.vane_angle = num(v);
        else if (OPT("--lambda")) s.lambda_nm = num(v);
        else if (OPT("--star-defocus")) s.defocus = fabs(num(v));
        else if (OPT("--turned-edge-start")) s.ab.tde_start = num(v);
        else if (OPT("--zone")) {            /* ALTO[,RADIO[,ANCHO]] */
            double x[3] = { 0, s.ab.zone_r, s.ab.zone_w };
            sscanf(v, "%lf,%lf,%lf", &x[0], &x[1], &x[2]);
            s.ab.zone_h = x[0]; s.ab.zone_r = x[1]; s.ab.zone_w = x[2];
        }
        else if (OPT("--roughness")) {       /* RMS[,ESCALA[,SEMILLA]] */
            double x[3] = { 0, s.ab.rough_scale, s.ab.rough_seed };
            sscanf(v, "%lf,%lf,%lf", &x[0], &x[1], &x[2]);
            s.ab.rough_rms = x[0]; s.ab.rough_scale = x[1]; s.ab.rough_seed = (int)x[2];
        }
        else if (OPT("--tube")) {            /* P-V[,ÁNGULO] */
            double x[2] = { 0, s.ab.tube_angle };
            sscanf(v, "%lf,%lf", &x[0], &x[1]);
            s.ab.tube_pv = x[0]; s.ab.tube_angle = x[1];
        }
        else if (OPT("--light")) {
            int f = -1;
            for (int j = 0; j < TS_SPEC_N; j++) if (!strcmp(v, TS_SPEC_KEYS[j])) f = j;
            if (f < 0) { fprintf(stderr, _("telescopium: --light es mono, visual o rgb\n")); return 1; }
            s.cond.spectrum = f;
        }
        else if (!strcmp(a, "--traced")) s.cond.design = 1;
        else if (!strcmp(a, "--ideal")) s.cond.design = 0;
        else if (OPT("--glasses")) {
            char g1[64] = "", g2[64] = "";
            sscanf(v, "%63[^,],%63s", g1, g2);
            snprintf(s.cond.glass1, sizeof s.cond.glass1, "%s", g1);
            snprintf(s.cond.glass2, sizeof s.cond.glass2, "%s", g2);
            s.cond.design = 1;
        }
        else if (OPT("--seeing")) s.cond.seeing = num(v);
        else if (OPT("--exposure")) {
            int f = -1;
            for (int j = 0; j < TS_EXP_N; j++) if (!strcmp(v, TS_EXP_KEYS[j])) f = j;
            if (f < 0) { fprintf(stderr, _("telescopium: --exposure es short, long o stacked\n")); return 1; }
            s.cond.exposure = f;
        }
        else if (OPT("--frame")) s.cond.seed = atoi(v);
        else if (OPT("--double")) {          /* SEP[,ΔMAG[,AP]] */
            double x[3] = { 0, s.cond.dmag, s.cond.pa };
            sscanf(v, "%lf,%lf,%lf", &x[0], &x[1], &x[2]);
            s.cond.object = x[0] > 0 ? TS_OBJ_DOUBLE : TS_OBJ_STAR;
            s.cond.sep = x[0]; s.cond.dmag = x[1]; s.cond.pa = x[2];
        }
        else if (!strcmp(a, "--single")) s.cond.object = TS_OBJ_STAR;
        else if (!strcmp(a, "--clear-sky")) s.cond.seeing = 0;
        else if (OPT("--ronchi")) {          /* LÍNEAS/MM[,LÍNEAS EN LA PUPILA] */
            double x[2] = { o.ronchi_lpmm, o.ronchi_bands };
            sscanf(v, "%lf,%lf", &x[0], &x[1]);
            o.ronchi_lpmm = x[0]; o.ronchi_bands = x[1];
        }
        else if (OPT("--png")) png = v;
        else if (OPT("--pdf")) pdf = v;
        else if (OPT("--title")) title = v;
        else if (OPT("--mtf")) mtf = v;
        else if (OPT("--ee")) ee = v;
        else if (OPT("--zoom")) o.zoom = num(v);
        else if (OPT("--size")) { if (sscanf(v, "%dx%d", &W, &H) != 2 || W < 200 || H < 150) { W = 1000; H = 640; } }
        else if (OPT("--stretch")) o.stretch = !strcmp(v, "linear") ? ST_LINEAR : !strcmp(v, "log") ? ST_LOG : ST_GAMMA;
        else if (OPT("--view")) {
            for (int j = 0; j < V_N; j++) if (!strcmp(v, V_KEYS[j])) o.view = j;
        } else {
            int done = 0;
            for (int j = 0; j < TS_AB_N && !done; j++) {
                char an[64];
                snprintf(an, sizeof an, "--%s-angle", TS_AB_KEYS[j]);
                if (!strcmp(a, an) && v) { s.ab.angle[j] = num(v); i++; done = 1; }
                snprintf(an, sizeof an, "--%s", TS_AB_KEYS[j]);
                if (!done && !strcmp(a, an) && v) { coef[j] = num(v); set[j] = 1; i++; done = 1; }
            }
            if (!done) { fprintf(stderr, _("telescopium: no entiendo «%s» (telescopium --help)\n"), a); return 1; }
        }
#undef OPT
    }
    if (!named && custom) s.scope.name[0] = 0;   /* un telescopio armado con opciones no es el último que se usó */
    for (int j = 0; j < TS_AB_N; j++)
        if (set[j]) s.ab.c[j] = pv ? coef[j] / ts_term_pv(j, s.ab.tde_start) : coef[j];
    ts_scopes_free(&l);
    if (!(s.scope.aperture > 0) || !(s.scope.focal > 0)) { fprintf(stderr, _("telescopium: falta la abertura o la focal\n")); return 1; }
    if (sim_run(&s)) { fprintf(stderr, _("telescopium: no hay memoria para la simulación\n")); return 1; }
    report(&s);
    int err = 0;
    if (png) {
        cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H);
        cairo_t *cr = cairo_create(sf);
        draw_view(cr, W, H, &s, &o);
        cairo_destroy(cr);
        if (cairo_surface_write_to_png(sf, png) != CAIRO_STATUS_SUCCESS) { fprintf(stderr, "telescopium: %s\n", png); err = 1; }
        cairo_surface_destroy(sf);
    }
    if (pdf) {
        TsStudy st;
        ts_study_new(&st, TS_STUDY_SIM, &s.scope);
        snprintf(st.name, sizeof st.name, "%s", title ? title : _("Simulación de difracción"));
        st.ab = s.ab;
        st.cond = s.cond;
        st.lambda_nm = s.lambda_nm;
        st.defocus = s.defocus;
        if (!ts_report_simulation(pdf, &st, &s, &o)) { fprintf(stderr, "telescopium: %s\n", pdf); err = 1; }
    }
    if (mtf) {
        double x[SIM_NMTF], clear[SIM_NMTF];
        for (int i = 0; i < SIM_NMTF; i++) { x[i] = (double)i / (SIM_NMTF - 1); clear[i] = ts_mtf_clear(x[i]); }
        const double *cols[] = { s.mtf_avg, s.mtf_x, s.mtf_y, s.mtf_perfect, clear };
        err |= write_csv(mtf, "nu_cutoff,mtf,mtf_x,mtf_y,mtf_perfect_same_pupil,mtf_clear_aperture", x, cols, 5, SIM_NMTF);
    }
    if (ee) {
        double x[SIM_NEE];
        for (int i = 0; i < SIM_NEE; i++) x[i] = SIM_EE_RMAX * i / (SIM_NEE - 1);
        const double *cols[] = { s.ee, s.ee_perfect };
        err |= write_csv(ee, "radius_lambda_over_d,ee,ee_perfect_same_pupil", x, cols, 2, SIM_NEE);
    }
    sim_free(&s);
    return err;
}

static void st_progress(double f, void *ud)
{
    int *last = ud, p = (int)(f * 20);
    if (p != *last) { fputc('.', stderr); fflush(stderr); *last = p; }
}

static int cmd_startest(int argc, char **argv)
{
    Settings set;
    settings_load(&set);
    TsScopes l;
    ts_scopes_load_all(&l);
    int k = set.instrument[0] ? find_scope(&l, set.instrument) : -1;
    if (k < 0) for (int i = 0; i < l.n && k < 0; i++) if (!l.hidden[i]) k = i;
    TsStudy st;
    ts_study_new(&st, TS_STUDY_STARTEST, k >= 0 ? &l.s[k] : NULL);
    st.lambda_nm = 540;
    const char *files[2] = { NULL, NULL }, *png = NULL, *pdf = NULL, *title = NULL;
    int nf = 0, save = 0, W = 1100, H = 700, named = 0, custom = 0;
    double pixel = -1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
#define OPT(name) (!strcmp(a, name) && v && (++i, 1))
        if (!strcmp(a, "--startest")) continue;
        else if (!strcmp(a, "--symmetric")) st.st.sym_defocus = 1;
        else if (!strcmp(a, "--no-gamma")) st.st.fit_gamma = 0;
        else if (!strcmp(a, "--no-z37")) st.st.fit_z37 = 0;
        else if (!strcmp(a, "--save")) save = 1;
        else if (OPT("--instrument")) {
            int j = find_scope(&l, v);
            if (j < 0) { fprintf(stderr, _("telescopium: no hay un instrumento «%s» (telescopium --list)\n"), v); return 1; }
            st.scope = l.s[j];
            named = 1;
        }
        else if (OPT("--type")) { ts_scope_type_defaults(&st.scope, ts_type_from_key(v)); custom = 1; }
        else if (OPT("--aperture")) { st.scope.aperture = num(v); custom = 1; }
        else if (OPT("--focal")) { st.scope.focal = num(v); custom = 1; }
        else if (OPT("--obstruction")) { double e = num(v); st.scope.obstruction = e > 1 ? e / 100 : e; }
        else if (OPT("--pixel")) pixel = num(v);
        else if (OPT("--barlow")) st.st.barlow = num(v);
        else if (OPT("--lambda")) st.lambda_nm = num(v);
        else if (OPT("--channel")) st.st.channel = !strcmp(v, "red") ? TS_CH_R : !strcmp(v, "blue") ? TS_CH_B : !strcmp(v, "mean") ? TS_CH_MEAN : TS_CH_G;
        else if (OPT("--dz-extra")) st.st.dz_extra_mm = num(v);
        else if (OPT("--dz-intra")) st.st.dz_intra_mm = num(v);
        else if (OPT("--star-distance")) st.st.star_distance_m = num(v);
        else if (OPT("--png")) png = v;
        else if (OPT("--pdf")) pdf = v;
        else if (OPT("--title")) title = v;
        else if (OPT("--size")) { if (sscanf(v, "%dx%d", &W, &H) != 2 || W < 300 || H < 200) { W = 1100; H = 700; } }
        else if (a[0] != '-' && nf < 2) files[nf++] = a;
        else { fprintf(stderr, _("telescopium: no entiendo «%s» (telescopium --help)\n"), a); return 1; }
#undef OPT
    }
    ts_scopes_free(&l);
    if (nf < 2) { fprintf(stderr, _("telescopium: faltan las dos imágenes: --startest EXTRAFOCAL INTRAFOCAL\n")); return 1; }
    if (!named && custom) snprintf(st.scope.name, sizeof st.scope.name, "%s", _("sin nombre"));
    st.st.pixel_um = pixel >= 0 ? pixel : st.scope.pixel_um;
    if (!(ts_startest_pixel(&st) > 0)) { fprintf(stderr, _("telescopium: falta el píxel de la cámara (--pixel)\n")); return 1; }
    snprintf(st.st.extra, sizeof st.st.extra, "%s", files[0]);
    snprintf(st.st.intra, sizeof st.st.intra, "%s", files[1]);
    TsImage im[2];
    char err[300];
    int last = -1;
    for (int i = 0; i < 2; i++) {
        char *info = i ? st.st.stack_intra : st.st.stack_extra;
        if (ts_input_load(files[i], st.st.channel, &im[i], info, sizeof st.st.stack_extra, st_progress, &last, NULL, err, sizeof err)) {
            fprintf(stderr, "telescopium: %s: %s\n", files[i], err);
            return 1;
        }
        if (info[0]) fprintf(stderr, " %s\n", info);
    }
    TsStOpts o;
    ts_startest_opts(&st, &o);
    TsStResult r;
    int fail = ts_st_fit(&im[0], &im[1], &o, &r, st_progress, &last, NULL);
    fputc('\n', stderr);
    ts_image_free(&im[0]);
    ts_image_free(&im[1]);
    if (fail) { fprintf(stderr, "telescopium: %s\n", r.err); return 1; }
    st.st.done = 1;
    st.st.res = r;
    st.st.res.dex = st.st.res.din = st.st.res.mex = st.st.res.min = NULL;
    snprintf(st.st.date, sizeof st.st.date, "%s", st.created);
    const TsStStats *h = ts_startest_headline(&st);
    st.strehl = h->strehl;
    st.rms = h->rms;
    snprintf(st.name, sizeof st.name, "%s", title ? title : _("Prueba de star test"));

    printf(_("%s, %.0f mm f/%.1f · %.0f nm · píxel %.3f µm (binning %d, λN/píxel %.2f)\n"),
           st.scope.name[0] ? st.scope.name : _("(sin nombre)"), st.scope.aperture, r.N, st.lambda_nm, ts_startest_pixel(&st), r.bin, r.q);
    printf(_("Discos de %.0f y %.0f px: desenfoque %.2f y %.2f mm; W20 ajustado %.3f y %.3f ondas\n"), r.disk_extra, r.disk_intra,
           r.dz_extra, r.dz_intra, r.p[0], r.p[1]);
    if (st.st.star_distance_m > 0) {
        printf(_("Estrella artificial a %.4g m: focal efectiva %.1f mm (f/%.2f)"), st.st.star_distance_m, r.focal_eff, r.N);
        if (r.sa_removed) printf(_("; esférica por la distancia %+.1f nm RMS, quitada de Z11\n"), r.sa_distance * st.lambda_nm);
        else printf(_("; la esférica por la distancia no se calcula para este tipo\n"));
    }
    for (int i = 0; i < ST_NZ; i++)
        printf("  Z%-3d %+.4f ± %.4f  (%+.1f nm)  %s\n", ST_ZKEYS[i], r.p[9 + i], r.sig[9 + i], r.p[9 + i] * st.lambda_nm,
               st_zname(ST_ZKEYS[i]));
    printf(_("Desenfoque gaussiano %.2f px, gamma %.3f, residuo %.4f (%d evaluaciones)\n"), r.p[6], r.p[8], r.residual, r.nfev);
    printf(_("Con coma:            Strehl %.3f  RMS %.4f (λ/%.0f)  P-V %.3f\n"), r.all.strehl, r.all.rms, 1 / r.all.rms, r.all.pv);
    printf(_("Sin coma:            Strehl %.3f  RMS %.4f (λ/%.0f)  P-V %.3f\n"), r.nocoma.strehl, r.nocoma.rms, 1 / r.nocoma.rms, r.nocoma.pv);
    printf(_("Sin coma ni astig.:  Strehl %.3f  RMS %.4f (λ/%.0f)  P-V %.3f\n"), r.nocoma_astig.strehl, r.nocoma_astig.rms,
           1 / r.nocoma_astig.rms, r.nocoma_astig.pv);
    printf(_("Intervalo del 68 %%: RMS %.4f – %.4f, Strehl (Maréchal) %.3f – %.3f\n"), r.rms_lo, r.rms_hi, r.st_lo, r.st_hi);
    for (int i = 0; i < r.nwarn; i++) {
        char w[600];
        st_warning_text(&r.warn[i], st.lambda_nm, w, sizeof w);
        printf(_("Aviso: %s\n"), w);
    }
    int ret = 0;
    char head[600];
    st_headline(&st, head, sizeof head);
    if (png) {
        cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H);
        cairo_t *cr = cairo_create(sf);
        draw_fit(cr, W, H, &r, head, &set.draw);
        cairo_destroy(cr);
        if (cairo_surface_write_to_png(sf, png) != CAIRO_STATUS_SUCCESS) { fprintf(stderr, "telescopium: %s\n", png); ret = 1; }
        cairo_surface_destroy(sf);
    }
    if (pdf) {
        Sim s;
        sim_init(&s);
        s.scope = st.scope;
        s.lambda_nm = st.lambda_nm;
        ts_startest_to_aberr(&r, 0, &s.ab);
        double w = (r.p[0] + r.p[1]) / 2;
        s.defocus = w < 0.5 ? 0.5 : w > SIM_DEFOCUS_MAX ? SIM_DEFOCUS_MAX : round(w * 2) / 2;
        if (sim_run(&s) || !ts_report_startest(pdf, &st, &r, &s, &set.draw)) { fprintf(stderr, "telescopium: %s\n", pdf); ret = 1; }
        sim_free(&s);
    }
    if (save) {
        if (ts_study_save(&st) && ts_startest_save_images(&st, &r)) {
            char t[1100];
            ts_study_paths(&st, NULL, t, NULL, sizeof t);
            cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 48, 48);
            cairo_t *cr = cairo_create(sf);
            draw_fit_thumb(cr, 48, &r);
            cairo_destroy(cr);
            cairo_surface_write_to_png(sf, t);
            cairo_surface_destroy(sf);
            printf(_("Guardado como estudio: %s\n"), st.name);
        } else { fprintf(stderr, _("telescopium: no se pudo guardar el estudio\n")); ret = 1; }
    }
    ts_st_result_free(&r);
    return ret;
}

static int cmd_seeing(int argc, char **argv)
{
    Settings set;
    settings_load(&set);
    TsScopes l;
    ts_scopes_load_all(&l);
    int k = set.instrument[0] ? find_scope(&l, set.instrument) : -1;
    if (k < 0) for (int i = 0; i < l.n && k < 0; i++) if (!l.hidden[i]) k = i;
    TsStudy st;
    ts_study_new(&st, TS_STUDY_SEEING, k >= 0 ? &l.s[k] : NULL);
    st.lambda_nm = 550;
    /* el lugar del perfil */
    SasProfile pr;
    memset(&pr, 0, sizeof pr);
    if (sas_profile_load(&pr, sas_profile_path()) && pr.current >= 0 && pr.current < pr.nsites) {
        snprintf(st.see.site, sizeof st.see.site, "%s", pr.sites[pr.current].name);
        st.see.lat = pr.sites[pr.current].lat;
        st.see.lon = pr.sites[pr.current].lon;
    }
    sas_profile_free(&pr);
    const char *video = NULL, *png = NULL, *pdf = NULL, *title = NULL;
    int save = 0, W = 1300, H = 860, named = 0, custom = 0;
    double pixel = -1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
#define OPT(name) (!strcmp(a, name) && v && (++i, 1))
        if (!strcmp(a, "--seeing")) continue;
        else if (!strcmp(a, "--save")) save = 1;
        else if (OPT("--instrument")) {
            int j = find_scope(&l, v);
            if (j < 0) { fprintf(stderr, _("telescopium: no hay un instrumento «%s» (telescopium --list)\n"), v); return 1; }
            st.scope = l.s[j];
            named = 1;
        }
        else if (OPT("--aperture")) { st.scope.aperture = num(v); custom = 1; }
        else if (OPT("--focal")) { st.scope.focal = num(v); custom = 1; }
        else if (OPT("--pixel")) pixel = num(v);
        else if (OPT("--barlow")) st.see.barlow = num(v);
        else if (OPT("--scale")) st.see.scale_as = num(v);
        else if (OPT("--lambda")) st.lambda_nm = num(v);
        else if (OPT("--channel")) st.see.channel = !strcmp(v, "red") ? TS_CH_R : !strcmp(v, "blue") ? TS_CH_B : !strcmp(v, "mean") ? TS_CH_MEAN : TS_CH_G;
        else if (OPT("--exp")) st.see.exp_ms = num(v);
        else if (OPT("--fps")) st.see.fps = num(v);
        else if (OPT("--star")) snprintf(st.see.star, sizeof st.see.star, "%s", v);
        else if (OPT("--altitude")) st.see.altitude = num(v);
        else if (OPT("--lat")) { st.see.lat = num(v); st.see.site[0] = 0; }
        else if (OPT("--lon")) { st.see.lon = num(v); st.see.site[0] = 0; }
        else if (OPT("--L0")) st.see.L0 = num(v);
        else if (OPT("--rejection")) st.see.rejection = num(v);
        else if (OPT("--high-pass")) st.see.hp_sec = num(v);
        else if (OPT("--drift-degree")) st.see.deg = atoi(v);
        else if (OPT("--axis")) { static const char *AX[5] = { "auto", "both", "minor", "x", "y" }; for (int q = 0; q < 5; q++) if (!strcmp(v, AX[q])) st.see.axis = q; }
        else if (OPT("--drift-scale")) st.see.drift_scale = !strcmp(v, "yes") ? SE_SCALE_YES : !strcmp(v, "no") ? SE_SCALE_NO : SE_SCALE_AUTO;
        else if (OPT("--from")) st.see.from_s = num(v);
        else if (OPT("--to")) st.see.to_s = num(v);
        else if (OPT("--png")) png = v;
        else if (OPT("--pdf")) pdf = v;
        else if (OPT("--title")) title = v;
        else if (OPT("--size")) { if (sscanf(v, "%dx%d", &W, &H) != 2 || W < 400 || H < 300) { W = 1300; H = 860; } }
        else if (a[0] != '-' && !video) video = a;
        else { fprintf(stderr, _("telescopium: no entiendo «%s» (telescopium --help)\n"), a); return 1; }
#undef OPT
    }
    ts_scopes_free(&l);
    if (!video) { fprintf(stderr, _("telescopium: falta el video: --seeing VIDEO.ser\n")); return 1; }
    if (!named && custom) snprintf(st.scope.name, sizeof st.scope.name, "%s", _("sin nombre"));
    if (pixel >= 0) st.see.pixel_um = pixel;
    if (!(ts_seeing_scale(&st) > 0)) { fprintf(stderr, _("telescopium: falta la escala (--pixel con la focal, o --scale)\n")); return 1; }
    char *rp = realpath(video, NULL);
    snprintf(st.see.video, sizeof st.see.video, "%s", rp ? rp : video);
    free(rp);
    TsFrames fr;
    char err[300];
    if (ts_frames_open(&fr, st.see.video, err, sizeof err)) { fprintf(stderr, "telescopium: %s: %s\n", video, err); return 1; }
    TsSeeOpts o;
    ts_seeing_opts(&st, &o);
    TsSeeResult r;
    int last = -1;
    int fail = ts_see_run(&fr, &o, &r, st_progress, &last, NULL);
    fputc('\n', stderr);
    ts_frames_close(&fr);
    if (fail) { fprintf(stderr, "telescopium: %s\n", r.err); return 1; }
    st.see.done = 1;
    st.see.res = r;
    memset(&st.see.res.plot, 0, sizeof st.see.res.plot);
    snprintf(st.see.date, sizeof st.see.date, "%s", st.created);
    st.seeing = r.eps_500;
    snprintf(st.name, sizeof st.name, "%s", title ? title : _("Medición de seeing"));

    char when[64];
    jd_text(r.start_jd, when, sizeof when);
    printf(_("%s · %d de %d cuadros%s · %.3f″/px · λ/D %.2f px\n"), when[0] ? when : video, r.nvalid, r.N,
           r.fps > 0 ? "" : _(" (sin fps)"), r.scale_as, r.lod_px);
    printf(_("σ usada %.3f″ (x %.3f″, y %.3f″) · ruido del centroide %.3f″ · %d rechazadas\n"), r.sigma_used, r.sigma_x, r.sigma_y,
           r.noise_as, r.nrej);
    printf(_("r0 a %.0f nm: A %.2f · B %.2f · C %.2f · D larga %.2f · D corta %.2f cm\n"), st.lambda_nm, 100 * r.r0_A, 100 * r.r0_B,
           100 * r.r0_C, 100 * r.r0_Dle, 100 * r.r0_Dse);
    printf(_("r0 a 500 nm: %.2f cm · seeing %.2f″ a 500 nm"), 100 * r.r0_500, r.eps_500);
    if (isfinite(r.eps_500z)) printf(_(" (%.2f″ al cenit)"), r.eps_500z);
    printf(_(" · Antoniadi %s (%s) · Pickering %d\n"), ts_antoniadi_roman(r.antoniadi), ts_antoniadi_name(r.antoniadi), r.pickering);
    if (isfinite(r.V)) printf(_("Viento V %.1f m/s · τ0 a 500 nm %.2f ms\n"), r.V, 1000 * r.tau0_500);
    printf(_("Strehl instantáneo: mediana %.2f, p90 %.2f\n"), r.strehl_med, r.strehl_p90);
    for (int i = 0; i < r.nwarn; i++) printf(_("Aviso: %s\n"), r.warn[i]);
    int ret = 0;
    if (png) {
        char head[600];
        see_headline(&st, head, sizeof head);
        cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, W, H);
        cairo_t *cr = cairo_create(sf);
        draw_seeing(cr, W, H, &r, &r.plot, head, &set.draw, SP_DASH);
        cairo_destroy(cr);
        if (cairo_surface_write_to_png(sf, png) != CAIRO_STATUS_SUCCESS) { fprintf(stderr, "telescopium: %s\n", png); ret = 1; }
        cairo_surface_destroy(sf);
    }
    if (pdf && !ts_report_seeing(pdf, &st, &r.plot, &set.draw)) { fprintf(stderr, "telescopium: %s\n", pdf); ret = 1; }
    if (save) {
        if (ts_study_save(&st) && ts_seeing_save_plot(&st, &r.plot)) {
            char t[1100];
            ts_study_paths(&st, NULL, t, NULL, sizeof t);
            cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 48, 48);
            cairo_t *cr = cairo_create(sf);
            draw_seeing_thumb(cr, 48, &r.plot);
            cairo_destroy(cr);
            cairo_surface_write_to_png(sf, t);
            cairo_surface_destroy(sf);
            printf(_("Guardado como estudio: %s\n"), st.name);
        } else { fprintf(stderr, _("telescopium: no se pudo guardar el estudio\n")); ret = 1; }
    }
    ts_see_result_free(&r);
    return ret;
}

static int key_index(const char *const *keys, int n, const char *v)
{
    for (int i = 0; i < n; i++) if (!strcmp(keys[i], v)) return i;
    return -1;
}

static int cmd_system(int argc, char **argv)
{
    RtSystem s;
    rt_system_init(&s);
    const char *file = NULL, *tmpl = "doublet", *pdf = NULL, *png = NULL, *save = NULL, *view = "dashboard";
    char g1[32] = "", g2[32] = "";
    double D = 80, F = 1200, field = -1, obs = -1, shift = 0;
    int list = 0, focus = -1;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
#define OPT(name) (!strcmp(a, name) && v && (++i, 1))
        if (!strcmp(a, "--system")) { if (v && v[0] != '-') { file = v; i++; } }
        else if (!strcmp(a, "--templates")) list = 1;
        else if (OPT("--template")) tmpl = v;
        else if (OPT("--aperture")) D = num(v);
        else if (OPT("--focal")) F = num(v);
        else if (OPT("--glasses")) { char t[80]; snprintf(t, sizeof t, "%s", v); char *c = strchr(t, ','); if (c) { *c = 0; snprintf(g2, sizeof g2, "%.31s", c + 1); } snprintf(g1, sizeof g1, "%.31s", t); }
        else if (OPT("--field")) field = num(v);
        else if (OPT("--obstruction")) { double e = num(v); obs = e > 1 ? e / 100 : e; }
        else if (OPT("--focus")) focus = !strcmp(v, "paraxial") ? RT_FOCUS_PARAXIAL : !strcmp(v, "fixed") ? RT_FOCUS_FIXED : RT_FOCUS_BEST;
        else if (OPT("--focus-shift")) shift = num(v);
        else if (OPT("--view")) view = v;
        else if (OPT("--pdf")) pdf = v;
        else if (OPT("--png")) png = v;
        else if (OPT("--save")) save = v;
        else { fprintf(stderr, _("telescopium: no entiendo «%s» (telescopium --help)\n"), a); return 1; }
#undef OPT
    }
    if (list) {
        for (int k = 0; k < RT_T_N; k++) printf("%-14s %s\n", RT_TEMPLATE_KEYS[k], _(RT_TEMPLATE_NAMES[k]));
        return 0;
    }
    char err[300];
    if (file) {
        if (!rt_system_load_file(file, &s, err, sizeof err)) { fprintf(stderr, "telescopium: %s\n", err); return 1; }
    } else {
        int t = -1;
        for (int k = 0; k < RT_T_N; k++) if (!strcmp(tmpl, RT_TEMPLATE_KEYS[k])) t = k;
        if (t < 0) { fprintf(stderr, _("telescopium: no hay una plantilla «%s» (telescopium --system --templates)\n"), tmpl); return 1; }
        if (!rt_template(&s, t, D, F, g1, g2, err, sizeof err)) { fprintf(stderr, "telescopium: %s\n", err); return 1; }
    }
    if (field >= 0) s.field_deg = field;
    if (obs >= 0) s.obstruction = obs;
    if (focus >= 0) s.focus = focus;
    s.focus_shift += shift;
    static RtPlot P;
    if (!rt_plot_compute(&P, &s)) { fprintf(stderr, "telescopium: %s\n", P.err); return 1; }
    const RtSummary *u = &P.sum;
    printf("%s\n", s.name);
    printf(_("Focal %.2f mm, f/%.2f, tiraje %.2f mm; plano imagen a %+.4f mm del foco paraxial\n"), u->par.efl,
           u->par.f_number, u->par.bfl, P.zimg - u->par.focus_z);
    printf(_("   superficie  radio          cónica      a4           a6           espesor    vidrio\n"));
    for (int i = 0; i < s.n; i++)
        printf("   %2d %-8.8s %12.4f %11.5f %12.4e %12.4e %10.4f  %s\n", i + 1, s.s[i].note, s.s[i].r, s.s[i].k, s.s[i].a[0],
               s.s[i].a[1], s.s[i].t, s.s[i].glass[0] ? s.s[i].glass : _("aire"));
    for (int k = 0; k < s.nw; k++)
        printf(_("   %.1f nm: Strehl %.3f  RMS %.4f λ  puntos RMS %.2f µm  foco %+.4f mm\n"), s.wl[k] * 1000, u->strehl[k],
               u->rms_w[k], u->spot_rms[k] * 1000, u->focus_lam[k]);
    printf(_("Strehl policromático %.3f · espectro secundario %.4f mm · Airy %.2f µm\n"), u->strehl_poly, u->sec_spectrum, u->airy_um);
    printf(_("En el eje: Z11 %+.4f  Z22 %+.4f  Z37 %+.4f ondas\n"), P.wave_l[0].z[11], P.wave_l[0].z[22], P.wave_l[0].z[37]);
    if (s.field_deg > 0)
        printf(_("A %.2f°: Strehl %.3f · coma %.4f λ · astigmatismo %.4f λ\n"), s.field_deg, P.wave[RP_NF - 1].strehl,
               hypot(P.wave[RP_NF - 1].z[7], P.wave[RP_NF - 1].z[8]), hypot(P.wave[RP_NF - 1].z[5], P.wave[RP_NF - 1].z[6]));
    int ret = 0;
    if (save && !rt_system_save_file(save, &s)) { fprintf(stderr, "telescopium: %s\n", save); ret = 1; }
    if (png) {
        int vv = RV_DASH;
        for (int k = 0; k < RV_N; k++) if (!strcmp(view, RV_KEYS[k])) vv = k;
        DrawOpts o;
        draw_opts_default(&o);
        cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1400, 900);
        cairo_t *cr = cairo_create(sf);
        draw_rt(cr, 1400, 900, &P, vv, &o);
        cairo_destroy(cr);
        if (cairo_surface_write_to_png(sf, png) != CAIRO_STATUS_SUCCESS) { fprintf(stderr, "telescopium: %s\n", png); ret = 1; }
        cairo_surface_destroy(sf);
    }
    if (pdf && !ts_report_system(pdf, &P, NULL)) { fprintf(stderr, "telescopium: %s\n", pdf); ret = 1; }
    rt_plot_free(&P);
    return ret;
}

static int cmd_sheet(int argc, char **argv)
{
    Settings st;
    settings_load(&st);
    TsScopes l;
    ts_scopes_load_all(&l);
    TsScope sc;
    ts_scope_init(&sc);
    int k = st.instrument[0] ? find_scope(&l, st.instrument) : -1;
    if (k < 0) for (int i = 0; i < l.n && k < 0; i++) if (!l.hidden[i]) k = i;
    if (k >= 0) sc = l.s[k];
    TsSheetIn in = st.sheet;
    const char *pdf = NULL, *png = NULL;
    int named = 0, custom = 0;
    for (int i = 1; i < argc; i++) {
        const char *a = argv[i], *v = i + 1 < argc ? argv[i + 1] : NULL;
#define OPT(name) (!strcmp(a, name) && v && (++i, 1))
        if (!strcmp(a, "--sheet")) continue;
        else if (OPT("--diagonal")) {
            int j = key_index(TS_DIAG_KEYS, TS_NDIAG, v);
            if (j < 0) { fprintf(stderr, _("telescopium: no entiendo «%s» (telescopium --help)\n"), v); return 1; }
            in.diagonal = j;
        }
        else if (OPT("--coating")) {
            int j = key_index(TS_LENS_COAT_KEYS, TS_NLENSCOAT, v);
            if (j < 0) { fprintf(stderr, _("telescopium: no entiendo «%s» (telescopium --help)\n"), v); return 1; }
            sc.transmit = TS_LENS_COATS[j].value;
        }
        else if (OPT("--mirror-coating")) {
            int j = key_index(TS_MIRROR_COAT_KEYS, TS_NMIRRCOAT, v);
            if (j < 0) { fprintf(stderr, _("telescopium: no entiendo «%s» (telescopium --help)\n"), v); return 1; }
            sc.reflect = TS_MIRROR_COATS[j].value;
        }
        else if (OPT("--instrument")) {
            int j = find_scope(&l, v);
            if (j < 0) { fprintf(stderr, _("telescopium: no hay un instrumento «%s» (telescopium --list)\n"), v); return 1; }
            sc = l.s[j];
            named = 1;
        }
        else if (OPT("--type")) { ts_scope_type_defaults(&sc, ts_type_from_key(v)); custom = 1; }
        else if (OPT("--aperture")) { sc.aperture = num(v); custom = 1; }
        else if (OPT("--focal")) { sc.focal = num(v); custom = 1; }
        else if (OPT("--obstruction")) { double e = num(v); sc.obstruction = e > 1 ? e / 100 : e; }
        else if (OPT("--vanes")) sc.vanes = atoi(v);
        else if (OPT("--vane-mm")) sc.vane_mm = num(v);
        else if (OPT("--pixel")) sc.pixel_um = num(v);
        else if (OPT("--mirrors")) sc.mirrors = atoi(v);
        else if (OPT("--reflectivity")) { double r = num(v); sc.reflect = r > 1 ? r / 100 : r; }
        else if (OPT("--glass")) sc.glass = atoi(v);
        else if (OPT("--transmission")) { double r = num(v); sc.transmit = r > 1 ? r / 100 : r; }
        else if (OPT("--lambda")) in.lambda_nm = num(v);
        else if (OPT("--nelm")) in.nelm = num(v);
        else if (OPT("--sqm")) in.sqm = num(v);
        else if (OPT("--seeing")) in.seeing = num(v);
        else if (OPT("--qe")) { double q = num(v); in.qe = q > 1 ? q / 100 : q; }
        else if (OPT("--read-noise")) in.read_noise = num(v);
        else if (OPT("--exposures")) sscanf(v, "%lf,%lf,%lf", &in.exp_s[0], &in.exp_s[1], &in.exp_s[2]);
        else if (OPT("--pdf")) pdf = v;
        else if (OPT("--png")) png = v;
        else { fprintf(stderr, _("telescopium: no entiendo «%s» (telescopium --help)\n"), a); return 1; }
#undef OPT
    }
    ts_scopes_free(&l);
    if (!named && custom) snprintf(sc.name, sizeof sc.name, "%s", _("sin nombre"));
    TsSheet h;
    ts_sheet_compute(&sc, &in, &h);
    printf("%s · %s · %.0f/%.0f mm f/%.1f\n", sc.name[0] ? sc.name : _("sin nombre"), _(TS_TYPE_NAMES[sc.type]), sc.aperture, sc.focal, h.N);
    printf(_("Resolución: Rayleigh %.2f″, Dawes %.2f″, Sparrow %.2f″ · disco de Airy %.2f″ (%.1f µm) · %.0f %% de la energía\n"),
           h.rayleigh, h.dawes, h.sparrow, h.airy_as, h.airy_um, 100 * h.ee_core);
    printf(_("Luz: %.0f× el ojo (%+.1f mag) · transmisión %.0f %% (visual %.0f %%) · equivale a %.0f mm libres\n"), h.gain,
           h.gain_mag, 100 * h.T, 100 * h.T_vis, h.D_eq);
    printf(_("Magnitud límite: visual %.1f (ojo entrenado %.1f) · cámara %.1f / %.1f / %.1f en %.0f / %.0f / %.0f s\n"), h.mlim_vis,
           h.mlim_vis_trained, h.mlim_ccd[0], h.mlim_ccd[1], h.mlim_ccd[2], in.exp_s[0], in.exp_s[1], in.exp_s[2]);
    printf(_("Aumentos: mínimo %.0f×, resolutivo %.0f×–%.0f×, máximo útil %.0f×\n"), h.mag_min, h.mag_res_lo, h.mag_res_hi, h.mag_max);
    printf(_("Cámara: %.3f″/px, %.2f px por λ/D, Nyquist a f/%.1f · Luna: %.1f km (%.1f km con el seeing)\n"), h.cam_scale,
           h.px_per_lod, h.N_nyquist, h.moon_km, h.moon_km_seeing);
    int ret = 0;
    if (pdf || png) {
        Sim s;
        sim_init(&s);
        s.scope = sc;
        s.lambda_nm = in.lambda_nm;
        ts_aberr_zero(&s.ab);
        if (sim_run(&s)) { fprintf(stderr, _("telescopium: no se pudo simular\n")); return 1; }
        if (pdf && !ts_report_sheet(pdf, &sc, &in, &h, &s, &st.draw)) { fprintf(stderr, "telescopium: %s\n", pdf); ret = 1; }
        if (png) {
            cairo_surface_t *sf = cairo_image_surface_create(CAIRO_FORMAT_RGB24, 1190, 1684);
            cairo_t *cr = cairo_create(sf);
            cairo_scale(cr, 2, 2);
            ts_sheet_page(cr, &sc, &in, &h, &s, &st.draw);
            cairo_destroy(cr);
            if (cairo_surface_write_to_png(sf, png) != CAIRO_STATUS_SUCCESS) { fprintf(stderr, "telescopium: %s\n", png); ret = 1; }
            cairo_surface_destroy(sf);
        }
        sim_free(&s);
    }
    return ret;
}

int ts_cli_run(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) { usage(); return 0; }
        if (!strcmp(argv[i], "--version")) { printf("Sculptor Telescopium %s\n", TS_VERSION); return 0; }
        if (!strcmp(argv[i], "--list")) return cmd_list();
        /* el primer comando manda: --sim también tiene --seeing (la turbulencia simulada) */
        if (!strcmp(argv[i], "--sim")) return cmd_sim(argc, argv);
        if (!strcmp(argv[i], "--startest")) return cmd_startest(argc, argv);
        if (!strcmp(argv[i], "--seeing")) return cmd_seeing(argc, argv);
        if (!strcmp(argv[i], "--sheet")) return cmd_sheet(argc, argv);
        if (!strcmp(argv[i], "--system")) return cmd_system(argc, argv);
    }
    return cmd_sim(argc, argv);
}
