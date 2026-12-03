/* Telescopium — pruebas del núcleo (sin GTK): make test.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "../core/optics.h"
#include "../core/profile.h"
#include "../core/scopes.h"
#include "../core/studies.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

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
    char cmd[400];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd)) {}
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
    char cmd[300];
    snprintf(cmd, sizeof cmd, "rm -rf %s", dir);
    if (system(cmd)) {}
    unsetenv("XDG_DATA_HOME");
}

int main(void)
{
    test_terms();
    test_perfect();
    test_aberrated();
    test_obstructed();
    test_scales();
    test_profile();
    test_scopes();
    test_studies();
    printf("%d pruebas, %d fallas\n", total, fails);
    return fails != 0;
}
