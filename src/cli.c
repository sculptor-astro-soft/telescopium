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
#include "../core/scopes.h"
#include "../core/studies.h"

#include <cairo.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static const char *CMDS[] = { "--sim", "--list", "--help", "-h", "--version", NULL };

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
             "\nEl telescopio (por defecto el último que se usó en la ventana):\n"
             "  --instrument NOMBRE   uno de la lista (o el principio de su nombre)\n"
             "  --type T              achromat, apochromat, newtonian, cassegrain, ritchey-chretien, sct, maksutov, other\n"
             "  --aperture MM  --focal MM\n"
             "  --obstruction F       obstrucción central, fracción del diámetro (0,33) o en %% (33%%)\n"
             "  --vanes N  --vane-mm MM  --vane-angle GRADOS     la araña\n"
             "\nLas aberraciones (ondas RMS, o P-V con --pv):\n"
             "  --defocus C  --spherical C  --spherical2 C  --astigmatism C  --coma C  --trefoil C  --turned-edge C\n"
             "  --astigmatism-angle G  --coma-angle G  --trefoil-angle G  --turned-edge-start R (0,85)\n"
             "  --pv                  los coeficientes son el pico a valle de cada término\n"
             "  --perfect             sin aberraciones\n"
             "\nLa simulación y las salidas:\n"
             "  --lambda NM           longitud de onda (550)\n"
             "  --star-defocus W      desenfoque del star test, ondas P-V (5)\n"
             "  --png ARCHIVO         la vista en PNG\n"
             "  --view V              focus, startest, wavefront, mtf o ee (startest)\n"
             "  --size ANCHOxALTO     tamaño del PNG (1000x640)\n"
             "  --zoom R              medio campo de la imagen en foco, λ/D (5)\n"
             "  --stretch S           linear, gamma o log (gamma)\n"
             "  --interferogram       el frente de onda como franjas\n"
             "  --night               en rojo, visión nocturna\n"
             "  --pdf ARCHIVO.pdf     el informe en PDF (con --title TÍTULO)\n"
             "  --mtf ARCHIVO.csv     la MTF\n"
             "  --ee ARCHIVO.csv      la energía encerrada\n"));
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
    printf(_("Frente de onda: P-V %.4f ondas (λ/%.1f), RMS %.4f ondas (λ/%.1f)\n"), s->pup.pv,
           s->pup.pv > 1e-9 ? 1 / s->pup.pv : INFINITY, s->pup.rms, s->pup.rms > 1e-9 ? 1 / s->pup.rms : INFINITY);
    printf(_("Strehl %.4f (Maréchal %.4f)\n"), s->strehl, s->marechal);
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
        else if (!strcmp(a, "--perfect")) { ts_aberr_zero(&s.ab); }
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

int ts_cli_run(int argc, char **argv)
{
    for (int i = 1; i < argc; i++) {
        if (!strcmp(argv[i], "--help") || !strcmp(argv[i], "-h")) { usage(); return 0; }
        if (!strcmp(argv[i], "--version")) { printf("Sculptor Telescopium %s\n", TS_VERSION); return 0; }
        if (!strcmp(argv[i], "--list")) return cmd_list();
    }
    return cmd_sim(argc, argv);
}
