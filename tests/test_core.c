/* Telescopium — pruebas del núcleo (sin GTK): make test.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "../core/optics.h"
#include "../core/profile.h"
#include "../core/scopes.h"
#include "../core/studies.h"
#include "../core/image.h"
#include "../core/ser.h"
#include "../core/ststack.h"
#include "../core/stfit.h"
#include "../core/seeing.h"
#include "../core/sheet.h"
#include "../core/glass.h"
#include "../core/raytrace.h"
#include "../core/rtio.h"
#include "../core/rtplot.h"
#include "../core/turb.h"
#include "../core/chroma.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>
#include "../core/sas_compat.h"

static int fails, total;
#define CHECK(c, ...) do { total++; if (!(c)) { fails++; printf("FALLA %s:%d: ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)
#define NEAR(a, b, tol, what) CHECK(fabs((a) - (b)) <= (tol), "%s = %.6g, se esperaba %.6g ± %g", what, (double)(a), (double)(b), (double)(tol))

/* RMS y media de un término sobre el disco, por Monte Carlo determinista (grilla fina) */
static void term_stats(int k, double *mean, double *rms)
{
    double s = 0, s2 = 0; int n = 0;
    for (int j = 0; j < 600; j++)
        for (int i = 0; i < 600; i++) {
            double x = (i + 0.5) / 300 - 1, y = (j + 0.5) / 300 - 1, r = hypot(x, y);
            if (r > 1) continue;
            double v = ts_term(k, r, atan2(y, x), 30, 0.85);
            s += v; s2 += v * v; n++;
        }
    *mean = s / n;
    *rms = sqrt(s2 / n - *mean * *mean);
}

static void test_terms(void)
{
    for (int k = 0; k < TS_AB_N; k++) {
        double m, r;
        term_stats(k, &m, &r);
        char w[64];
        snprintf(w, sizeof w, "RMS del término %s", TS_AB_KEYS[k]);
        NEAR(r, 1, 0.01, w);
        snprintf(w, sizeof w, "media del término %s", TS_AB_KEYS[k]);
        NEAR(m, 0, 0.01, w);
    }
    NEAR(ts_term_pv(TS_AB_SPHERICAL, 0.85), 1.5 * sqrt(5), 1e-3, "P-V de la esférica (1,5·√5)");
    NEAR(ts_term_pv(TS_AB_DEFOCUS, 0.85), 2 * sqrt(3), 1e-3, "P-V del desenfoque (2·√3)");
    NEAR(ts_term_pv(TS_AB_ASTIG, 0.85), 2 * sqrt(6), 1e-3, "P-V del astigmatismo (2·√6)");
    NEAR(ts_term_pv(TS_AB_COMA, 0.85), 2 * sqrt(8), 1e-3, "P-V de la coma (2·√8)");
}

static TsScope scope(double eps, int vanes)
{
    TsScope s;
    ts_scope_init(&s);
    s.aperture = 200; s.focal = 1200;
    s.obstruction = eps; s.vanes = vanes; s.vane_mm = 2;
    return s;
}

static void test_perfect(void)
{
    const int dp = 128, n = 1024;
    TsScope s = scope(0, 0);
    TsAberr a; ts_aberr_zero(&a);
    TsPupil p;
    CHECK(ts_pupil_make(&p, &s, &a, dp) == 0, "pupila");
    NEAR(p.rms, 0, 1e-9, "RMS de un telescopio perfecto");
    float *img = malloc(sizeof(float) * n * n);
    ts_psf(&p, 0, 0, n, img);
    NEAR(ts_peak(img, n), 1, 1e-4, "Strehl de un telescopio perfecto");
    NEAR(img[(n / 2) * n + n / 2], 1, 1e-4, "el pico está en el centro");
    /* el primer mínimo de Airy a 1,22 λ/D: la intensidad a lo largo de x, interpolada */
    double px = (double)dp / n, best = 1, rmin = 0;
    for (int i = 1; i < 30; i++) {
        double v = img[(n / 2) * n + n / 2 + i];
        if (v < best) { best = v; rmin = i * px; }
        if (v > best * 3 && best < 0.01) break;
    }
    NEAR(rmin, 1.22, 0.07, "primer anillo oscuro de Airy (λ/D)");
    /* energía encerrada en el primer anillo oscuro: 83,8 % */
    double ee[123];
    ts_encircled(img, n, dp, 1.22, 2, ee);
    NEAR(ee[1], 0.838, 0.01, "energía dentro del disco de Airy");
    /* MTF en ν = 0,5: (2/π)(acos 0,5 − 0,5·√0,75) = 0,3910 */
    double mx[101], my[101], mavg[101];
    ts_mtf(img, n, dp, 101, mx, my, mavg);
    NEAR(mx[0], 1, 1e-6, "MTF en 0");
    NEAR(mx[50], ts_mtf_clear(0.5), 0.01, "MTF en x a la mitad del corte");
    NEAR(my[50], ts_mtf_clear(0.5), 0.01, "MTF en y a la mitad del corte");
    NEAR(mavg[25], ts_mtf_clear(0.25), 0.01, "MTF media a un cuarto del corte");
    NEAR(mx[100], 0, 0.01, "MTF en la frecuencia de corte");
    free(img);
    ts_pupil_free(&p);
}

static void test_aberrated(void)
{
    const int dp = 128, n = 512;
    TsScope s = scope(0, 0);
    TsAberr a; ts_aberr_zero(&a);
    a.c[TS_AB_SPHERICAL] = 0.05;
    TsPupil p;
    ts_pupil_make(&p, &s, &a, dp);
    NEAR(p.rms, 0.05, 0.001, "RMS con 0,05 ondas de esférica");
    NEAR(p.pv, 0.05 * 1.5 * sqrt(5), 0.005, "P-V con 0,05 ondas de esférica");
    float *img = malloc(sizeof(float) * n * n);
    ts_psf(&p, 0, 0, n, img);
    double st = ts_peak(img, n);
    /* para aberraciones chicas el Strehl es cercano a Maréchal, exp(−(2π·0,05)²) = 0,906 */
    NEAR(st, ts_marechal(0.05), 0.012, "Strehl con 0,05 ondas RMS de esférica");
    /* λ/4 P-V de esférica (≈ 0,0745 RMS) da Strehl ≈ 0,80, el criterio de Rayleigh */
    ts_pupil_free(&p);
    a.c[TS_AB_SPHERICAL] = 0.25 / ts_term_pv(TS_AB_SPHERICAL, 0.85);
    ts_pupil_make(&p, &s, &a, dp);
    ts_psf(&p, 0, 0, n, img);
    NEAR(ts_peak(img, n), 0.80, 0.02, "Strehl con λ/4 P-V de esférica");
    /* el desenfoque: Strehl con W020 = 0,25 ondas P-V ≈ 0,80 también (el mismo criterio) */
    ts_pupil_free(&p);
    ts_aberr_zero(&a);
    ts_pupil_make(&p, &s, &a, dp);
    ts_psf(&p, 0.25, 0, n, img);
    NEAR(ts_peak(img, n), 0.80, 0.02, "Strehl con λ/4 de desenfoque");
    /* lejos del foco la imagen es un disco: radio geométrico 4·W020 λ/D */
    ts_psf(&p, 6, 0, n, img);
    double px = (double)dp / n, edge = 0;
    for (int i = n / 2; i < n; i++) if (img[(n / 2) * n + i] > 0.2 * img[(n / 2) * n + n / 2 + (int)(12 / px)]) edge = (i - n / 2) * px;
    NEAR(edge, 24, 1.5, "radio de la figura desenfocada (λ/D)");
    /* sin aberraciones, intra y extra son iguales; con esférica no */
    float *img2 = malloc(sizeof(float) * n * n);
    ts_psf(&p, -4, 0, n, img2);
    ts_psf(&p, 4, 0, n, img);
    double diff = 0;
    for (int k = 0; k < n * n; k++) diff += fabs(img[k] - img2[k]);
    CHECK(diff < 1e-3, "sin aberraciones, intra y extra deberían ser iguales (diferencia %g)", diff);
    ts_pupil_free(&p);
    a.c[TS_AB_SPHERICAL] = 0.1;
    ts_pupil_make(&p, &s, &a, dp);
    ts_psf(&p, -4, 0, n, img2);
    ts_psf(&p, 4, 0, n, img);
    diff = 0;
    for (int k = 0; k < n * n; k++) diff += fabs(img[k] - img2[k]);
    CHECK(diff > 0.05, "con esférica, intra y extra deberían diferir (diferencia %g)", diff);
    free(img); free(img2);
    ts_pupil_free(&p);
}

static void test_obstructed(void)
{
    const int dp = 128, n = 1024;
    TsScope s = scope(0.33, 4);
    TsAberr a; ts_aberr_zero(&a);
    TsPupil p;
    ts_pupil_make(&p, &s, &a, dp);
    /* área clara: π(1 − ε²) menos los cuatro brazos (2 mm sobre 200 mm de largo (1 − ε)·R cada uno) */
    double area = M_PI * (1 - 0.33 * 0.33) - 4 * (2.0 / 100) * (1 - 0.33);
    NEAR(p.sum / (dp * dp / 4.0), area, 0.01, "área clara de la pupila (en R²)");
    float *img = malloc(sizeof(float) * n * n);
    ts_psf(&p, 0, 0, n, img);
    NEAR(ts_peak(img, n), 1, 1e-4, "Strehl de un telescopio obstruido perfecto (normalizado a su pupila)");
    /* la obstrucción saca energía del disco: con ε = 0,33 queda ≈ 0,68 dentro de 1,22 λ/D (sin araña 0,70) */
    double ee[2];
    ts_encircled(img, n, dp, 1.22, 2, ee);
    CHECK(ee[1] > 0.6 && ee[1] < 0.74, "energía en el disco con obstrucción: %.3f", ee[1]);
    free(img);
    ts_pupil_free(&p);
}

static void test_scales(void)
{
    NEAR(ts_lambda_d_arcsec(550, 80), 1.418, 0.002, "λ/D de un 80 mm a 550 nm (″)");
    NEAR(ts_focus_shift_mm(5, 15, 550), 4.95, 0.001, "desplazamiento del enfocador, 5 ondas a f/15");
    NEAR(ts_plate_scale(1.45, 1200), 0.2492, 0.0005, "escala de placa del píxel de 1,45 µm a 1200 mm");
    NEAR(ts_nyquist_fratio(2.9, 550), 10.545, 0.01, "f/ de Nyquist para 2,9 µm a 550 nm");
}

static void test_profile(void)
{
    char dir[] = "/tmp/tsprofXXXXXX";
    if (!mkdtemp(dir)) return;
    char path[256];
    snprintf(path, sizeof path, "%s/profile.json", dir);
    FILE *f = fopen(path, "w");
    fputs("{\"format\":\"sculptor-profile\",\"version\":1,\"observer\":\"Yo\",\"future\":{\"a\":1},"
          "\"gear\":[{\"id\":\"t1\",\"kind\":\"telescope\",\"name\":\"Refractor 80/1200\",\"aperture\":80,\"focal\":1200}]}", f);
    fclose(f);
    SasProfile p;
    CHECK(sas_profile_load(&p, path) == 1, "leer el perfil");
    CHECK(p.ngear == 1 && p.gear[0].aperture == 80, "el telescopio del perfil");
    SasGear g; memset(&g, 0, sizeof g);
    snprintf(g.kind, sizeof g.kind, "telescope"); snprintf(g.name, sizeof g.name, "SCT 8");
    g.aperture = 203; g.focal = 2032; g.afov = g.factor = g.magnification = NAN;
    sas_profile_set_gear(&p, &g);
    CHECK(sas_profile_save(&p, path, "telescopium") == 1, "guardar el perfil");
    sas_profile_free(&p);
    sas_profile_load(&p, path);
    CHECK(p.ngear == 2 && !strcmp(p.source, "telescopium"), "dos telescopios y la app que lo cambió");
    sas_profile_free(&p);
    f = fopen(path, "r");
    char buf[4096]; size_t k = fread(buf, 1, sizeof buf - 1, f); buf[k] = 0; fclose(f);
    CHECK(strstr(buf, "\"future\"") != NULL, "las claves desconocidas se conservan");
    /* el de Android, versión 2: el lugar por defecto, y lo que hay dentro de un equipo o de un lugar no se pierde */
    f = fopen(path, "w");
    fputs("{\"format\":\"sculptor-profile\",\"version\":2,\"gear\":[{\"id\":\"t1\",\"kind\":\"telescope\",\"name\":\"R80\",\"aperture\":80,"
          "\"focal\":1200,\"motor\":true}],\"places\":[{\"id\":\"a\",\"name\":\"Rocha\",\"lat\":-34.48,\"lon\":-54.33},{\"id\":\"b\",\"name\":"
          "\"El Pinar\",\"lat\":-34.8,\"lon\":-55.9,\"elev\":20,\"tz\":\"America/Montevideo\",\"bortle\":5,\"default\":true}]}", f);
    fclose(f);
    sas_profile_load(&p, path);
    CHECK(p.nsites == 2 && p.current == 1 && p.sites[1].height == 20, "el lugar por defecto de places");
    g = p.gear[0]; g.focal = 1210;
    sas_profile_set_gear(&p, &g);
    CHECK(sas_profile_save(&p, path, "telescopium") == 1, "guardar el perfil de la versión 2");
    sas_profile_free(&p);
    f = fopen(path, "r"); k = fread(buf, 1, sizeof buf - 1, f); buf[k] = 0; fclose(f);
    CHECK(strstr(buf, "\"focal\": 1210, \"motor\": true}") && strstr(buf, "\"default\": true, \"bortle\": 5}")
          && strstr(buf, "\"version\": 2") && !strstr(buf, "sites"), "se escribe con los nombres de Android");
    unlink(path); rmdir(dir);
}

static void test_scopes(void)
{
    CHECK(ts_type_from_name("Celestron C8", 203, 2032) == TS_SCT, "C8 es un Schmidt-Cassegrain");
    CHECK(ts_type_from_name("Meade ETX90", 90, 1250) == TS_MAK, "ETX90 es un Maksutov");
    CHECK(ts_type_from_name("Dobson 10\"", 254, 1200) == TS_NEWTON, "un Dobson es newtoniano");
    CHECK(ts_type_from_name("ED 80", 80, 600) == TS_APO, "un ED es apocromático");
    CHECK(ts_type_from_name("Refractor 80/1200", 80, 1200) == TS_ACHRO, "un refractor sin más es acromático");
    CHECK(ts_type_from_name("Tubo 250", 250, 1250) == TS_NEWTON, "sin pistas, 250 mm f/5 es newtoniano");

    char dir[] = "/tmp/tsscopesXXXXXX";
    if (!mkdtemp(dir)) return;
    setenv("XDG_CONFIG_HOME", dir, 1);
    char path[300];
    snprintf(path, sizeof path, "%s/sculptor-astro-soft", dir);
    mkdir(path, 0755);
    snprintf(path, sizeof path, "%s/sculptor-astro-soft/profile.json", dir);
    FILE *f = fopen(path, "w");
    fputs("{\"format\":\"sculptor-profile\",\"version\":1,\"gear\":[{\"id\":\"e9\",\"kind\":\"telescope\","
          "\"name\":\"Meade ETX90\",\"aperture\":90,\"focal\":1250},{\"id\":\"oc\",\"kind\":\"eyepiece\",\"name\":\"25 mm\","
          "\"focal\":25,\"afov\":52}]}", f);
    fclose(f);
    TsScopes l;
    ts_scopes_load_all(&l);
    CHECK(l.n == 1 && l.s[0].type == TS_MAK && l.s[0].obstruction > 0.2, "el ETX del perfil entra como Maksutov");
    /* lo editamos: obstrucción propia, y la focal cambia también en el perfil */
    TsScope s = l.s[0];
    s.obstruction = 0.36; s.focal = 1300; s.pixel_um = 2.9;
    CHECK(ts_scopes_store(&l, &s) >= 0, "guardar el instrumento");
    /* uno nuevo: el perfil le da un id */
    TsScope n; ts_scope_init(&n);
    snprintf(n.name, sizeof n.name, "Newton 150"); n.aperture = 150; n.focal = 750; ts_scope_type_defaults(&n, TS_NEWTON);
    CHECK(ts_scopes_store(&l, &n) >= 0 && n.id[0], "un instrumento nuevo recibe un id del perfil");
    ts_scopes_free(&l);
    ts_scopes_load_all(&l);
    int ok = l.n == 2;
    for (int i = 0; i < l.n; i++) {
        if (!strcmp(l.s[i].id, "e9")) ok &= fabs(l.s[i].obstruction - 0.36) < 1e-9 && l.s[i].focal == 1300 && l.s[i].pixel_um == 2.9;
        else ok &= l.s[i].type == TS_NEWTON && !strcmp(l.s[i].name, "Newton 150");
    }
    CHECK(ok, "al volver a leer: los datos propios y los del perfil");
    SasProfile p;
    sas_profile_load(&p, path);
    int eyep = 0, f1300 = 0;
    for (int i = 0; i < p.ngear; i++) {
        if (!strcmp(p.gear[i].kind, "eyepiece")) eyep = p.gear[i].afov == 52;
        if (!strcmp(p.gear[i].id, "e9")) f1300 = p.gear[i].focal == 1300;
    }
    CHECK(p.ngear == 3 && eyep && f1300, "el perfil tiene los tres equipos, el ocular intacto y la focal nueva");
    sas_profile_free(&p);
    /* sacar uno del perfil: queda oculto, y no vuelve al leer */
    for (int i = 0; i < l.n; i++) if (!strcmp(l.s[i].id, "e9")) ts_scopes_hide(&l, i);
    ts_scopes_free(&l);
    ts_scopes_load_all(&l);
    CHECK(ts_scopes_visible(&l) == 1, "el sacado sigue afuera de la lista");
    ts_scopes_free(&l);
    sas_rmtree(dir);
    unsetenv("XDG_CONFIG_HOME");
}

static void test_studies(void)
{
    char dir[] = "/tmp/tsstudiesXXXXXX";
    if (!mkdtemp(dir)) return;
    setenv("XDG_DATA_HOME", dir, 1);
    TsScope sc; ts_scope_init(&sc);
    snprintf(sc.name, sizeof sc.name, "Refractor \"oscuro\" 80/1200");
    TsStudy a, b;
    ts_study_new(&a, TS_STUDY_SIM, &sc);
    snprintf(a.name, sizeof a.name, "Prueba: esférica");
    snprintf(a.notes, sizeof a.notes, "Línea 1\nLínea 2 con «comillas»");
    a.ab.c[TS_AB_SPHERICAL] = 0.07; a.ab.c[TS_AB_COMA] = 0.03; a.ab.angle[TS_AB_COMA] = 45;
    a.defocus = 6.5; a.lambda_nm = 656; a.strehl = 0.81;
    CHECK(ts_study_save(&a), "guardar un estudio");
    ts_study_new(&b, TS_STUDY_SIM, &sc);
    CHECK(strcmp(a.id, b.id) != 0, "dos estudios seguidos tienen ids distintos");
    ts_study_save(&b);
    TsStudies l;
    ts_studies_load(&l);
    CHECK(l.n == 2, "se leen los dos estudios (%d)", l.n);
    int k = ts_studies_find(&l, a.id);
    CHECK(k >= 0, "se encuentra el primero por su id");
    if (k >= 0) {
        TsStudy *r = &l.s[k];
        CHECK(!strcmp(r->name, a.name) && !strcmp(r->notes, a.notes) && !strcmp(r->scope.name, sc.name),
              "nombre, notas e instrumento, con comillas y saltos de línea");
        CHECK(fabs(r->ab.c[TS_AB_SPHERICAL] - 0.07) < 1e-12 && fabs(r->ab.angle[TS_AB_COMA] - 45) < 1e-12 &&
              r->defocus == 6.5 && r->lambda_nm == 656 && fabs(r->strehl - 0.81) < 1e-12, "las aberraciones y el resumen");
        CHECK(isnan(r->seeing), "un valor que no hay queda como NaN");
        ts_study_delete(r);
    }
    ts_studies_free(&l);
    ts_studies_load(&l);
    CHECK(l.n == 1, "después de borrar queda uno");
    ts_studies_free(&l);
    sas_rmtree(dir);
    unsetenv("XDG_DATA_HOME");
}

/* El catálogo de vidrios y el trazado de rayos contra valores de libro. */
static void test_raytrace(void)
{
    const TsGlass *bk7 = ts_glass_find("n-bk7"), *f2 = ts_glass_find("F2"), *fpl = ts_glass_find("S-FPL53"),
                  *caf = ts_glass_find("CaF2"), *k5 = ts_glass_find("K5");
    CHECK(bk7 && f2 && fpl && caf && k5, "vidrios del catálogo");
    if (!bk7 || !f2 || !fpl || !caf || !k5) return;
    NEAR(ts_glass_n(bk7, TS_LINE_d), 1.5168, 2e-5, "nd del N-BK7");
    NEAR(bk7->vd, 64.17, 0.03, "Vd del N-BK7");
    NEAR(ts_glass_n(f2, TS_LINE_d), 1.62004, 2e-5, "nd del F2");
    NEAR(fpl->vd, 94.94, 0.05, "Vd del S-FPL53");
    NEAR(ts_glass_n(caf, TS_LINE_d), 1.43385, 1e-4, "nd de la fluorita");
    NEAR(ts_glass_n(k5, TS_LINE_d), 1.52249, 1e-9, "nd de un clásico");
    NEAR((ts_glass_n(k5, TS_LINE_d) - 1) / (ts_glass_n(k5, TS_LINE_F) - ts_glass_n(k5, TS_LINE_C)), 59.48, 1e-6, "Vd de un clásico");

    char err[200];
    RtSystem s;
    double lam = TS_LINE_e, lmm = lam * 1e-3;
    /* espejo esférico 80/1200: W040 = y⁴/(4R³), Z11 = W040/(6√5) */
    rt_template(&s, RT_T_SPHERE, 80, 1200, "", "", err, sizeof err);
    RtWave w;
    RtParax P;
    rt_paraxial(&s, lam, &P);
    NEAR(P.efl, 1200, 1e-3, "focal del espejo");
    rt_wavefront(&s, 0, lam, P.focus_z, &w);
    NEAR(w.z[11], pow(40, 4) / (4 * pow(2400, 3)) / (6 * sqrt(5.0)) / lmm, 2e-4, "esférica del espejo esférico");
    /* paraboloide: sin esférica; la coma a 0,25°: W131 = θ y³/(4 f²) (tangencial), Z7 = W131/(3√8) */
    rt_template(&s, RT_T_NEWTON, 80, 1200, "", "", err, sizeof err);
    s.obstruction = 0;
    rt_paraxial(&s, lam, &P);
    rt_wavefront(&s, 0, lam, P.focus_z, &w);
    NEAR(w.z[11], 0, 2e-5, "el paraboloide no tiene esférica");
    double th = 0.25 * M_PI / 180, coma = th * pow(40, 3) / (4 * 1200.0 * 1200) / (3 * sqrt(8.0)) / lmm;
    rt_wavefront(&s, 1, lam, P.focus_z, &w);
    NEAR(fabs(w.z[7]), coma, 0.03 * coma, "coma del paraboloide");
    /* Cassegrain clásico: la coma de un paraboloide de la misma focal; Ritchey-Chrétien: sin coma */
    rt_template(&s, RT_T_CASS, 80, 1200, "", "", err, sizeof err);
    s.obstruction = 0;
    rt_paraxial(&s, lam, &P);
    NEAR(P.efl, 1200, 0.01, "focal del Cassegrain");
    rt_wavefront(&s, 1, lam, P.focus_z, &w);
    NEAR(fabs(w.z[7]), coma, 0.04 * coma, "coma del Cassegrain clásico");
    rt_template(&s, RT_T_RC, 80, 1200, "", "", err, sizeof err);
    s.obstruction = 0;
    rt_paraxial(&s, lam, &P);
    rt_wavefront(&s, 1, lam, P.focus_z, &w);
    CHECK(fabs(w.z[7]) < 2e-4 && fabs(w.z[11]) < 2e-4, "el Ritchey-Chrétien sin coma ni esférica");
    /* doblete acromático: focal, esférica, F y C juntos, espectro secundario de F/1800 aprox. */
    rt_template(&s, RT_T_DOUBLET, 80, 1200, "", "", err, sizeof err);
    RtSummary u;
    rt_summary(&s, &u);
    NEAR(u.par.efl, 1200, 0.05, "focal del doblete");
    rt_wavefront(&s, 0, lam, u.par.focus_z, &w);
    NEAR(w.z[11], 0, 1e-3, "doblete sin esférica");
    RtParax a, b;
    rt_paraxial(&s, TS_LINE_F, &a);
    rt_paraxial(&s, TS_LINE_C, &b);
    NEAR(a.focus_z, b.focus_z, 0.01, "F y C en el mismo foco");
    CHECK(u.sec_spectrum > 0.5 && u.sec_spectrum < 0.8, "espectro secundario del doblete (%.3f mm)", u.sec_spectrum);
    CHECK(u.strehl[0] > 0.99, "el doblete en verde");
    /* lente gruesa: la focal paraxial contra la fórmula del fabricante de lentes */
    rt_system_init(&s);
    s.aperture = 10;
    s.n = 2;
    memset(s.s, 0, sizeof s.s);
    s.s[0].r = 100; s.s[0].t = 5; snprintf(s.s[0].glass, sizeof s.s[0].glass, "N-BK7");
    s.s[1].r = -150; s.s[1].t = 100;
    rt_paraxial(&s, lam, &P);
    double n = ts_glass_n(bk7, lam), ph = (n - 1) * (1 / 100.0 + 1 / 150.0 + (n - 1) * 5 / (n * 100 * -150));
    NEAR(P.efl, 1 / ph, 1e-3, "focal de una lente gruesa");
    /* corrector Schmidt: a4 = 1/(4 (n − 1) R³) */
    rt_template(&s, RT_T_SCHMIDT, 200, 400, "", "", err, sizeof err);
    NEAR(s.s[1].a[0], 1 / (4 * (n - 1) * pow(800, 3)), 0.03 / (4 * (n - 1) * pow(800, 3)), "el asférico del corrector Schmidt");
    /* ida y vuelta por JSON */
    rt_template(&s, RT_T_SCT, 203, 2032, "", "", err, sizeof err);
    const char *tmp = "/tmp/telescopium-test-system.json";
    RtSystem r;
    CHECK(rt_system_save_file(tmp, &s) && rt_system_load_file(tmp, &r, err, sizeof err), "guardar y leer un sistema");
    CHECK(r.n == s.n && fabs(r.s[1].a[0] - s.s[1].a[0]) < 1e-18 && !strcmp(r.s[2].glass, "MIRROR") &&
          fabs(r.s[3].r - s.s[3].r) < 1e-6, "el sistema leído es el mismo");
    remove(tmp);
    static RtPlot pl;
    CHECK(rt_plot_compute(&pl, &s), "lo que se dibuja");
    NEAR(pl.sum.par.efl, 2032, 0.5, "focal del SCT");
    CHECK(pl.sum.strehl_poly > 0.95, "SCT corregido");
    rt_plot_free(&pl);
}

/* Los estudios de la versión 1 (la malla orientada como la imagen extrafocal) se leen en la convención nueva: espejo
 * en x de los Zernike (Z5, Z8 y Z10 cambian de signo) y de los ángulos de la simulación (−α, + 180°/m si m es impar). */
static void test_orientation_v1(void)
{
    const char *p = "/tmp/telescopium-test-v1.json";
    FILE *f = fopen(p, "w");
    if (!f) return;
    fputs("{\"format\":\"telescopium-study\",\"version\":1,\"kind\":\"startest\",\"id\":\"a\",\"name\":\"v1\","
          "\"simulation\":{\"aberrations\":{\"coma\":0.1,\"astigmatism\":0.1,\"trefoil\":0.1},"
          "\"angles\":{\"coma\":30,\"astigmatism\":30,\"trefoil\":30}},"
          "\"startest\":{\"result\":{\"parameters\":{\"Z5\":[0.01,0],\"Z6\":[0.02,0],\"Z7\":[0.03,0],\"Z8\":[0.04,0],"
          "\"Z10\":[0.05,0],\"Z11\":[0.06,0]}}}}", f);
    fclose(f);
    TsStudy st;
    int ok = ts_study_load(&st, p);
    CHECK(ok, "no se leyó el estudio de la versión 1");
    if (ok) {
        NEAR(ts_st_z(&st.st.res, 5), -0.01, 1e-12, "Z5 v1");
        NEAR(ts_st_z(&st.st.res, 6), 0.02, 1e-12, "Z6 v1");
        NEAR(ts_st_z(&st.st.res, 7), 0.03, 1e-12, "Z7 v1");
        NEAR(ts_st_z(&st.st.res, 8), -0.04, 1e-12, "Z8 v1");
        NEAR(ts_st_z(&st.st.res, 10), -0.05, 1e-12, "Z10 v1");
        NEAR(ts_st_z(&st.st.res, 11), 0.06, 1e-12, "Z11 v1");
        NEAR(st.ab.angle[TS_AB_COMA], 150, 1e-9, "ángulo de la coma v1");
        NEAR(st.ab.angle[TS_AB_ASTIG], -30, 1e-9, "ángulo del astigmatismo v1");
        NEAR(st.ab.angle[TS_AB_TREFOIL], 30, 1e-9, "ángulo del trébol v1");
        /* el mismo frente de onda que antes: W_v1(θ) = W(π − θ) */
        for (int k = 0; k < 3; k++) {
            int t = (int[]){ TS_AB_ASTIG, TS_AB_COMA, TS_AB_TREFOIL }[k];
            NEAR(ts_term(t, 0.7, M_PI - 0.4, st.ab.angle[t], 0.85), ts_term(t, 0.7, 0.4, 30, 0.85), 1e-9, "término espejado");
        }
    }
    remove(p);
}

/* El ajuste del star test con las imágenes de ejemplo: 80 mm f/15, píxel 1,45 µm, 540 nm, canal verde, escala fija.
 * startest-android (Python), con Z5–Z11, Z22 y Z37, da RMS 0,041 λ, Strehl 0,937, residuo 0,0231. Desde que el ajuste
 * suma Z12–Z17 (el astigmatismo secundario se pasaba, amplificado, al primario: ver docs/validacion-roddier.md) da
 * RMS 0,042 λ, Strehl 0,933 y residuo 0,0216: el astigmatismo y la coma cambian unos nm. */
static void test_startest(int quick)
{
    /* la estrella artificial: paraboloide de 660 mm y 120 mm a 13 m da −271,6 nm de W040 (trazado exacto de rayos en
     * Roddier Test), −20,2 nm de Z11 */
    NEAR(ts_st_distance_sa_nm(120, 660, 13), -20.2, 0.05, "esférica de la estrella artificial");
    NEAR(ts_st_distance_sa_nm(120, 660, 0), 0, 1e-12, "sin estrella artificial");
    TsImage e, i;
    char err[200];
    int a = ts_png_read("tests/data/baader_extrafocal_4w.png", TS_CH_G, &e, err, sizeof err);
    int b = ts_png_read("tests/data/baader_intrafocal_4w.png", TS_CH_G, &i, err, sizeof err);
    CHECK(!a && !b, "no se leyeron las imágenes de ejemplo: %s", err);
    if (a || b) return;
    CHECK(e.w == 512 && e.h == 512 && e.maxval == 255, "PNG %dx%d", e.w, e.h);
    TsStOpts o;
    ts_st_opts_default(&o);
    o.aperture = 80; o.focal = 1200; o.pixel_um = 1.45; o.lambda_nm = 540;
    if (quick) { o.max_nfev = 8; o.nstarts = 1; }
    TsStResult r;
    int ok = ts_st_fit(&e, &i, &o, &r, NULL, NULL, NULL);
    CHECK(!ok && r.ok, "el ajuste falló: %s", r.err);
    CHECK(r.bin == 2 && r.crop == 192, "bin %d recorte %d", r.bin, r.crop);
    NEAR(r.disk_extra, 255, 3, "disco extra (px)");
    NEAR(r.disk_intra, 270, 3, "disco intra (px)");
    NEAR(r.w20e0, 5.71, 0.05, "W20 extra inicial");
    if (!quick) {
        NEAR(r.p[0], 6.450, 0.03, "W20 extra");
        NEAR(r.p[1], 6.847, 0.03, "W20 intra");
        NEAR(ts_st_z(&r, 7), 0.0248, 0.003, "Z7");
        NEAR(ts_st_z(&r, 6), -0.0251, 0.003, "Z6");
        NEAR(r.all.rms, 0.041, 0.003, "RMS");
        NEAR(r.all.strehl, 0.937, 0.01, "Strehl");
        NEAR(r.nocoma.strehl, 0.956, 0.01, "Strehl sin coma");
        NEAR(r.residual, 0.0216, 0.001, "residuo");
        CHECK(r.rms_lo < r.all.rms + 0.002 && r.rms_hi > r.all.rms - 0.002, "rango RMS %.4f–%.4f", r.rms_lo, r.rms_hi);
        CHECK(r.nwarn == 0, "%d avisos (el primero %d)", r.nwarn, r.nwarn ? r.warn[0].code : 0);
    }
    CHECK(r.mex && r.dex, "faltan las imágenes del ajuste");
    if (!quick) {
        /* las mismas aberraciones como las de una simulación: el mismo RMS en el mejor foco */
        TsAberr ab;
        ts_startest_to_aberr(&r, 1, &ab);
        TsScope sc;
        ts_scope_init(&sc);
        TsPupil pu;
        ts_pupil_make(&pu, &sc, &ab, 256);
        NEAR(pu.rms, r.all.rms, 0.003, "RMS de la pupila con las aberraciones del ajuste");
        ts_pupil_free(&pu);
        NEAR(ab.c[TS_AB_COMA], hypot(0.0248, 0.0027), 0.003, "coma");
        NEAR(ab.angle[TS_AB_COMA], atan2(0.0248, -0.0027) * 180 / M_PI, 6, "ángulo de la coma");
    }
    /* el estudio: el resultado y las imágenes, guardados y leídos */
    {
        char dir[] = "/tmp/ts_st_XXXXXX";
        if (mkdtemp(dir)) {
            setenv("XDG_DATA_HOME", dir, 1);
            TsStudy s, t;
            ts_study_new(&s, TS_STUDY_STARTEST, NULL);
            snprintf(s.st.extra, sizeof s.st.extra, "/fotos/extra.png");
            s.st.pixel_um = 1.45; s.st.barlow = 2; s.st.channel = TS_CH_R;
            s.st.done = 1;
            s.st.res = r;
            s.st.res.dex = s.st.res.din = s.st.res.mex = s.st.res.min = NULL;
            CHECK(ts_study_save(&s), "no se guardó el star test");
            CHECK(ts_startest_save_images(&s, &r), "no se guardaron las imágenes del ajuste");
            char p[1100];
            ts_study_paths(&s, p, NULL, NULL, sizeof p);
            CHECK(ts_study_load(&t, p), "no se leyó el star test");
            CHECK(t.kind == TS_STUDY_STARTEST && t.st.done && !strcmp(t.st.extra, "/fotos/extra.png") && t.st.channel == TS_CH_R,
                  "star test leído distinto");
            NEAR(ts_startest_pixel(&t), 0.725, 1e-9, "píxel equivalente");
            NEAR(t.st.res.all.strehl, r.all.strehl, 1e-9, "Strehl leído");
            NEAR(t.st.res.p[9 + 2], r.p[9 + 2], 1e-9, "Z7 leído");
            CHECK(t.st.res.nwarn == r.nwarn && t.st.res.crop == r.crop, "avisos o recorte leídos");
            CHECK(ts_startest_load_images(&t, &t.st.res) && t.st.res.mex && t.st.res.mex[100] == r.mex[100], "imágenes leídas");
            ts_st_result_free(&t.st.res);
            ts_study_delete(&s);
            sas_rmtree(dir);
            unsetenv("XDG_DATA_HOME");
        }
    }
    ts_st_result_free(&r);
    ts_image_free(&e);
    ts_image_free(&i);
}

/* Un SER sintético: un disco que se mueve y un cuadro sin estrella; apilado, queda centrado y sin ese cuadro. */
static void test_ser(void)
{
    const char *path = "/tmp/ts_test.ser";
    int w = 64, h = 48, n = 12;
    FILE *f = fopen(path, "wb");
    unsigned char hdr[178] = { 0 };
    memcpy(hdr, "LUCAM-RECORDER", 14);
    int vals[] = { 0, 0, 0, w, h, 16, n };  /* LuID, color, little-endian, ancho, alto, bits, cuadros (desde el byte 14) */
    for (int k = 0; k < 7; k++) memcpy(hdr + 14 + 4 * k, &vals[k], 4);
    fwrite(hdr, 1, 178, f);
    for (int t = 0; t < n; t++) {
        double cx = 30 + 3 * sin(t), cy = 22 + 2 * cos(t);
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                double v = 100 + (t == 5 ? 0 : 3000 * (hypot(x - cx, y - cy) < 6));
                unsigned short u = (unsigned short)v;
                fwrite(&u, 2, 1, f);
            }
    }
    for (int t = 0; t < n; t++) { long long ts = 638000000000000000LL + t * 330000LL; fwrite(&ts, 8, 1, f); }
    fclose(f);
    TsSer s;
    char err[200];
    if (ts_ser_open(&s, path, 0, err, sizeof err)) { CHECK(0, "SER: %s", err); return; }
    CHECK(s.n == n && s.w == w && s.bpp == 2, "SER %d cuadros %dx%d", s.n, s.w, s.h);
    CHECK(s.t && fabs(s.t[3] - 0.099) < 1e-6, "marcas de tiempo");
    TsImage out;
    TsStackInfo info;
    if (ts_stack_ser(&s, TS_CH_G, 1.0, &out, &info, NULL, NULL, NULL, err, sizeof err)) { CHECK(0, "apilado: %s", err); ts_ser_close(&s); return; }
    CHECK(info.used == n - 1, "se usaron %d cuadros", info.used);
    double S = 0, X = 0, Y = 0, bg = out.px[0];
    for (int y = 0; y < h; y++)
        for (int x = 0; x < w; x++) { double v = out.px[y * w + x] - bg; if (v > 0) { S += v; X += v * x; Y += v * y; } }
    NEAR(X / S, w / 2.0, 0.3, "centro x del apilado");
    NEAR(Y / S, h / 2.0, 0.3, "centro y del apilado");
    ts_image_free(&out);
    ts_ser_close(&s);
    unlink(path);
}

/* El seeing: la constante del G-tilt, las estrellas y un video sintético (como el de las pruebas de seeing-android):
 * un Airy (80 mm, 540 nm, 0,25″/px) que salta con un movimiento gaussiano conocido en cada cuadro, a 15 fps. */
static void test_seeing(void)
{
    NEAR(ts_tilt_K(0.08, 540e-9), 0.1706, 0.0005, "K del G-tilt (Kolmogorov)");
    CHECK(ts_tilt_var_unit(0.08, 540e-9, 25) < ts_tilt_var_unit(0.08, 540e-9, 0), "L0 finito baja la varianza");
    const TsBrightStar *a = ts_star_by_name("Proción"), *b = ts_star_by_name("alf Eri"), *c = ts_star_by_name("Sirio");
    CHECK(a && !strcmp(a->name, "Procyon") && b && !strcmp(b->name, "Achernar") && c && !strcmp(c->name, "Sirius"), "estrellas por nombre");
    double alt, az;
    ts_star_altaz(37.9546, 89.2641, 2461000.5, 40, -3.7, &alt, &az);
    NEAR(alt, 40, 1.2, "altura de la Polar desde la latitud 40");

    const char *path = "/tmp/ts_seeing.ser";
    int w = 96, h = 96, n = 300;
    FILE *f = fopen(path, "wb");
    unsigned char hdr[178] = { 0 };
    memcpy(hdr, "LUCAM-RECORDER", 14);
    int vals[] = { 0, 0, 0, w, h, 8, n };
    for (int k = 0; k < 7; k++) memcpy(hdr + 14 + 4 * k, &vals[k], 4);
    fwrite(hdr, 1, 178, f);
    double lod = 540e-9 / 0.08 * 206264.806 / 0.25, sigma = 2.0;
    unsigned long long seed = 99;
    double sx = 0, sy = 0;
    unsigned char *img = malloc((size_t)w * h);
    for (int t = 0; t < n; t++) {
        /* normales por Box–Muller */
        double u1, u2;
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; u1 = ((seed >> 11) + 0.5) / 9007199254740992.0;
        seed = seed * 6364136223846793005ULL + 1442695040888963407ULL; u2 = ((seed >> 11) + 0.5) / 9007199254740992.0;
        double dx = sigma * sqrt(-2 * log(u1)) * cos(2 * M_PI * u2), dy = sigma * sqrt(-2 * log(u1)) * sin(2 * M_PI * u2);
        sx += dx * dx; sy += dy * dy;
        for (int y = 0; y < h; y++)
            for (int x = 0; x < w; x++) {
                double r = hypot(x - w / 2.0 - dx, y - h / 2.0 - dy) / lod * M_PI + 1e-9;
                double v = 8 + 180 * pow(2 * j1(r) / r, 2) + ((x * 7 + y * 13 + t * 5) % 5 - 2) * 0.6;
                img[y * w + x] = (unsigned char)(v < 0 ? 0 : v > 255 ? 255 : lround(v));
            }
        fwrite(img, 1, (size_t)w * h, f);
    }
    free(img);
    for (int t = 0; t < n; t++) { long long ts = 638000000000000000LL + (long long)llround(t * 1e7 / 15.0); fwrite(&ts, 8, 1, f); }
    fclose(f);
    double inj = sqrt(0.5 * (sx + sy) / n) * 0.25;
    TsSer s;
    char err[200];
    if (ts_ser_open(&s, path, 0, err, sizeof err)) { CHECK(0, "SER: %s", err); return; }
    TsFrames fr;
    ts_frames_from_ser(&fr, &s);
    TsSeeOpts o;
    ts_see_opts_default(&o);
    o.D_mm = 80; o.lambda_nm = 540; o.scale_as = 0.25; o.exp_ms = 2; o.altitude = 60;
    TsSeeResult r;
    int ok = ts_see_run(&fr, &o, &r, NULL, NULL, NULL);
    CHECK(!ok && r.ok, "el análisis falló: %s", r.err);
    if (r.ok) {
        CHECK(r.nvalid == n, "%d cuadros válidos", r.nvalid);
        NEAR(r.fps, 15.0, 0.01, "fps de las marcas de tiempo");
        NEAR(r.sigma_used / inj, 1.0, 0.12, "el movimiento inyectado vuelve");
        CHECK(r.eps_500 > 0.3 && isfinite(r.eps_500z) && r.eps_500z < r.eps_500, "seeing %.2f″ (cenit %.2f″)", r.eps_500, r.eps_500z);
        CHECK(r.v_limit && isnan(r.V) && r.r0_B_lo <= 1.02 * r.r0_B && r.r0_B_hi >= 0.98 * r.r0_B, "a 15 fps V no se determina y se da el rango");
        CHECK(r.plot.nv == n && r.plot.nstack > 0 && r.plot.npsd > 0, "lo que se dibuja");
        /* el estudio: guardar y leer */
        char dir[] = "/tmp/ts_see_XXXXXX";
        if (mkdtemp(dir)) {
            setenv("XDG_DATA_HOME", dir, 1);
            TsStudy st, rd;
            ts_study_new(&st, TS_STUDY_SEEING, NULL);
            snprintf(st.see.video, sizeof st.see.video, "%s", path);
            st.see.exp_ms = 2;
            st.see.done = 1;
            st.see.res = r;
            memset(&st.see.res.plot, 0, sizeof st.see.res.plot);
            CHECK(ts_study_save(&st) && ts_seeing_save_plot(&st, &r.plot), "no se guardó el seeing");
            char p[1100];
            ts_study_paths(&st, p, NULL, NULL, sizeof p);
            CHECK(ts_study_load(&rd, p) && rd.see.done, "no se leyó el seeing");
            NEAR(rd.see.res.eps_500, r.eps_500, 1e-9, "seeing leído");
            CHECK(rd.see.res.nwarn == r.nwarn && isnan(rd.see.res.V) && rd.see.exp_ms == 2, "avisos y opciones leídos");
            TsSeePlot pl;
            CHECK(ts_seeing_load_plot(&rd, &pl) && pl.nv == n && pl.nstack == r.plot.nstack && pl.x[10] == r.plot.x[10], "lo que se dibuja, leído");
            ts_see_plot_free(&pl);
            ts_study_delete(&st);
            sas_rmtree(dir);
            unsetenv("XDG_DATA_HOME");
        }
    }
    ts_see_result_free(&r);
    ts_ser_close(&s);
    unlink(path);
}

/* La ficha: los valores de libro de un refractor de 80 mm y de un newtoniano obstruido. */
static void test_sheet(void)
{
    TsScope r;
    ts_scope_init(&r);
    ts_scope_type_defaults(&r, TS_ACHRO);
    r.aperture = 80; r.focal = 1200; r.pixel_um = 1.45;
    TsSheetIn in;
    ts_sheet_in_default(&in);
    TsSheet o;
    ts_sheet_compute(&r, &in, &o);
    NEAR(o.dawes, 1.45, 0.001, "Dawes 80 mm");
    NEAR(o.rayleigh, 1.73, 0.01, "Rayleigh 80 mm a 550 nm");
    NEAR(o.first_zero, 1.2197, 0.002, "primer cero de Airy (λ/D)");
    NEAR(o.ee_core, 0.838, 0.003, "energía en el disco de Airy");
    NEAR(o.ring1, 0.0175, 0.0005, "brillo del primer anillo");
    NEAR(o.airy_um, 1.2197 * 0.55 * 15, 0.05, "radio del disco de Airy en el foco (µm)");
    NEAR(o.T, pow(0.995, 4), 1e-9, "transmisión del doblete totalmente multicapa");
    NEAR(o.mlim_vis, 6 + 5 * log10(80 / 7.0) + 2.5 * log10(pow(0.995, 4) * 0.99), 1e-6, "magnitud límite visual");
    NEAR(o.ca_index, 15 / (80 / 25.4), 1e-6, "índice CA");
    CHECK(o.ca_grade == 4, "un 80 mm f/15 cumple Conrady");
    CHECK(ts_ca_grade(3.2) == 3 && ts_ca_grade(3.05) == 2 && ts_ca_grade(2.8) == 1 && ts_ca_grade(1.6) == 0,
          "los criterios de color");
    CHECK(o.mag_max == 160 && o.mag_doubles == 240 && o.mag_extreme == 320, "aumentos máximos");
    CHECK(ts_coat_find(TS_LENS_COATS, TS_NLENSCOAT, 0.998) == 5 && ts_coat_find(TS_LENS_COATS, TS_NLENSCOAT, 0.97) == -1,
          "los tratamientos por el valor");
    NEAR(o.cam_scale, 1.45e-3 * 206264.806 / 1200, 1e-6, "escala con la SV205");
    NEAR(o.moon_km, 1.45 / 206264.806 * 384400, 0.01, "detalle lunar (km)");
    CHECK(o.mlim_ccd[0] < o.mlim_ccd[1] && o.mlim_ccd[1] < o.mlim_ccd[2], "más exposición, más magnitud");
    CHECK(o.mlim_ccd[2] > 15 && o.mlim_ccd[2] < 21, "magnitud límite a 300 s: %.1f", o.mlim_ccd[2]);
    NEAR(ts_mtf_annular(0.3, 0), 2 / M_PI * (acos(0.3) - 0.3 * sqrt(1 - 0.09)), 1e-9, "MTF de una abertura libre");
    NEAR(ts_mtf_annular(0.0, 0.33), 1.0, 1e-9, "MTF en 0");
    NEAR(ts_mtf_annular(1.0, 0.33), 0.0, 1e-9, "MTF en el corte");
    TsScope n;
    ts_scope_init(&n);
    ts_scope_type_defaults(&n, TS_NEWTON);
    n.aperture = 200; n.focal = 1000; n.obstruction = 0.33; n.vanes = 4; n.vane_mm = 1.5;
    TsSheet q;
    ts_sheet_compute(&n, &in, &q);
    CHECK(q.ee_core < 0.75 && q.ring1 > 0.04 && q.first_zero < 1.2, "la obstrucción: EE %.3f, anillo %.3f, cero %.3f",
          q.ee_core, q.ring1, q.first_zero);
    CHECK(ts_mtf_annular(0.3, 0.33) < ts_mtf_annular(0.3, 0) && ts_mtf_annular(0.8, 0.33) > ts_mtf_annular(0.8, 0),
          "la obstrucción baja la MTF en frecuencias medias y la sube en las altas");
    NEAR(q.T, 0.89 * 0.89, 1e-9, "dos espejos de aluminio");
    NEAR(q.coma_field_mm, 125 / 90.0, 1e-9, "campo sin coma de un f/5");
}


/* El simulador al estilo de Aberrator: superficie, turbulencia, color */
static void test_aberrator(void)
{
    int quick = getenv("TS_QUICK") != NULL;
    TsScope sc;
    ts_scope_init(&sc);
    TsAberr a;
    TsPupil p;
    /* la zona: un anillo de alto h tiene P-V ≈ h */
    ts_aberr_zero(&a);
    a.zone_h = 0.2;
    CHECK(ts_pupil_make(&p, &sc, &a, 128) == 0, "pupila con zona");
    NEAR(p.pv, 0.2, 0.02, "P-V de una zona de 0,2");
    ts_pupil_free(&p);
    /* la rugosidad: el RMS pedido, y Maréchal */
    ts_aberr_zero(&a);
    a.rough_rms = 0.04;
    CHECK(ts_pupil_make(&p, &sc, &a, 128) == 0, "pupila rugosa");
    NEAR(p.rms, 0.04, 0.002, "RMS de la rugosidad");
    ts_pupil_free(&p);
    /* las corrientes del tubo: sin inclinación (la imagen no se corre) */
    ts_aberr_zero(&a);
    a.tube_pv = 0.5;
    CHECK(ts_pupil_make(&p, &sc, &a, 128) == 0, "pupila con corrientes");
    double mx = 0, my = 0, w = 0;
    for (int j = 0; j < 128; j++)
        for (int i = 0; i < 128; i++) {
            double am = p.amp[j * 128 + i], x = (i + 0.5 - 64) / 64, y = (j + 0.5 - 64) / 64;
            mx += am * x * p.wave[j * 128 + i]; my += am * y * p.wave[j * 128 + i]; w += am;
        }
    CHECK(fabs(mx / w) < 1e-3 && fabs(my / w) < 1e-3, "corrientes sin inclinación (%.2g, %.2g)", mx / w, my / w);
    CHECK(p.rms > 0.05, "las corrientes deforman el frente (RMS %.3f)", p.rms);
    ts_pupil_free(&p);

    /* r0 y seeing */
    NEAR(ts_r0_mm(1.0), 101.1, 0.2, "r0 para 1″ a 500 nm (mm)");
    NEAR(ts_r0_at(100, 1000), 229.7, 0.2, "r0 a 1 µm");
    /* la pantalla: función de estructura 6,88 (r/r0)^(5/3) a ±8 % entre 2 y 32 píxeles */
    int dp = 128, nsc = quick ? 12 : 60;
    float *scr = malloc(sizeof(float) * dp * dp);
    double acc[5] = { 0 };
    long cnt[5] = { 0 };
    for (int seed = 1; seed <= nsc; seed++) {
        CHECK(ts_kolmo_screen(scr, dp, 1000, 100, seed, NULL, 0) == 0, "pantalla");
        for (int li = 0, lag = 2; li < 5; li++, lag *= 2)
            for (int j = 0; j < dp; j += 2)
                for (int i = 0; i + lag < dp; i++) {
                    double v = (scr[j * dp + i + lag] - scr[j * dp + i]) * 2 * M_PI / 500;
                    acc[li] += v * v;
                    cnt[li]++;
                }
    }
    for (int li = 0, lag = 2; li < (quick ? 2 : 5); li++, lag *= 2) {
        double r = lag * 1000.0 / dp, th = 6.88 * pow(r / 100, 5.0 / 3), ratio = acc[li] / cnt[li] / th;
        CHECK(fabs(ratio - 1) < (quick ? 0.2 : 0.08), "función de estructura a %.0f mm: %.3f de la teórica", r, ratio);
    }
    free(scr);
    /* exposición larga: la FWHM de una abertura grande es el seeing */
    {
        TsScope big;
        ts_scope_init(&big);
        big.aperture = 1000;
        big.focal = 8000;
        TsPupil q;
        CHECK(ts_pupil_make(&q, &big, NULL, 128) == 0, "pupila grande");
        int n = 1024;
        float *img = malloc(sizeof(float) * n * n);
        CHECK(ts_psf(&q, 0, 0, n, img) == 0, "psf");
        CHECK(ts_atm_blur(img, n, 128, 1000, ts_r0_at(ts_r0_mm(1.0), 500), 0) == 0, "exposición larga");
        double pk = 0;
        for (int x = 0; x < n; x++) if (img[n / 2 * n + x] > pk) pk = img[n / 2 * n + x];
        int wpx = 0;
        for (int x = 0; x < n; x++) if (img[n / 2 * n + x] > pk / 2) wpx++;
        double fwhm = wpx * 128.0 / n * ts_lambda_d_arcsec(500, 1000);
        NEAR(fwhm, 1.0, 0.06, "FWHM de la exposición larga con 1″ de seeing");
        free(img);
        ts_pupil_free(&q);
    }

    /* el color: el espectro y el doblete trazado */
    TsSpectrum sp;
    ts_spectrum(TS_SPEC_VISUAL, 550, &sp);
    CHECK(sp.n == TS_NLAM, "nueve colores");
    double sr = 0, sg = 0, sb = 0;
    for (int i = 0; i < sp.n; i++) { sr += sp.rgb[i][0]; sg += sp.rgb[i][1]; sb += sp.rgb[i][2]; }
    CHECK(sr > 0 && sg > 0 && sb > 0, "el blanco tiene los tres canales");
    if (!quick) {
        TsDesign d;
        char err[160];
        sc.type = TS_ACHRO;
        CHECK(ts_design(&sc, "", "", TS_SPEC_VISUAL, &sp, &d, err, sizeof err) == 0, "doblete trazado: %s", err);
        NEAR(d.sec_spectrum, 0.67, 0.02, "espectro secundario del 80/1200 N-BK7/F2 (mm)");
        CHECK(d.z[0][0] < -1 && fabs(d.z[4][0]) < 0.05, "el violeta desenfocado, el verde en foco (Z4 %.2f, %.3f)", d.z[0][0],
              d.z[4][0]);
        sc.type = TS_NEWTON;
        sc.aperture = 200;
        CHECK(ts_design(&sc, "", "", TS_SPEC_VISUAL, &sp, &d, err, sizeof err) == 0, "newton trazado: %s", err);
        double mxz = 0;
        for (int i = 0; i < sp.n; i++) for (int k = 0; k < 4; k++) if (fabs(d.z[i][k]) > mxz) mxz = fabs(d.z[i][k]);
        CHECK(mxz < 0.005, "un newtoniano no tiene color ni esférica (%.4f)", mxz);
    }
}

int main(void)
{
    int quick = getenv("TS_QUICK") != NULL;
    test_terms();
    test_perfect();
    test_aberrated();
    test_obstructed();
    test_scales();
    test_profile();
    test_scopes();
    test_studies();
    test_orientation_v1();
    test_raytrace();
    test_aberrator();
    test_ser();
    test_startest(quick);
    test_seeing();
    test_sheet();
    printf("%d pruebas, %d fallas\n", total, fails);
    return fails != 0;
}
