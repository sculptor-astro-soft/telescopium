/* Telescopium — textos del star test (ver sttext.h). Los avisos son los de startest-android.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "sttext.h"
#include "i18n.h"

#include <math.h>
#include <stdio.h>
#include <string.h>

const char *st_zname(int noll)
{
    switch (noll) {
    case 5: return _("astigmatismo 45°");
    case 6: return _("astigmatismo 0°");
    case 7: return _("coma en y");
    case 8: return _("coma en x");
    case 9: return _("trébol en y");
    case 10: return _("trébol en x");
    case 11: return _("esférica");
    case 12: return _("astigmatismo 2.º 0°");
    case 13: return _("astigmatismo 2.º 45°");
    case 14: return _("cuadrifolio 0°");
    case 15: return _("cuadrifolio 22,5°");
    case 16: return _("coma 2.ª en x");
    case 17: return _("coma 2.ª en y");
    case 22: return _("esférica 2.ª (zonas)");
    case 37: return _("esférica 3.ª");
    default: return "";
    }
}

static const char *which(const char *w)
{
    return !strcmp(w, "extra") ? _("extrafocal") : !strcmp(w, "intra") ? _("intrafocal") : w;
}

void st_warning_text(const TsStWarn *w, double lambda_nm, char *out, size_t n)
{
    switch (w->code) {
    case STW_BOUNDS:
        snprintf(out, n, _("Parámetros del ajuste en el límite de sus cotas (%s): el ajuste no es fiable."), w->what);
        break;
    case STW_RESIDUAL:
        snprintf(out, n, _("Residuo alto (%.3f): no te fíes del Strehl hasta mejorar la escala, el desenfoque o la fotometría."), w->a);
        break;
    case STW_SATURATED:
        snprintf(out, n, _("La imagen %s parece saturada: bajá la ganancia o la exposición."), which(w->what));
        break;
    case STW_DISK_MISMATCH:
        snprintf(out, n, _("%s: el desenfoque medido (%.2f mm) no coincide con el tamaño del disco (%.2f mm, %.2f×); el ajuste "
                           "partió del disco. Revisá el píxel, la Barlow o la lectura del enfocador."),
                 which(w->what), w->a, w->b, w->c);
        break;
    case STW_CROP_SMALL:
        snprintf(out, n, _("%s: la imagen es casi del tamaño del disco; dejá margen alrededor."), which(w->what));
        break;
    case STW_UNEQUAL:
        snprintf(out, n, _("El desenfoque extra e intrafocal difiere en %.0f %% (%.2f mm contra %.2f mm): tomá las dos imágenes a la "
                           "misma distancia del foco y llegá al foco siempre desde el mismo lado (holgura)."), w->a, w->b, w->c);
        break;
    case STW_SAMPLING_LOW:
        snprintf(out, n, _("Muestreo bajo (λN/píxel = %.2f < 1): el RMS puede salir ~10 %% mayor; usá más amplificación (Barlow) si podés."), w->a);
        break;
    case STW_SAMPLING_TIGHT:
        snprintf(out, n, _("Muestreo justo (λN/píxel = %.2f): suele andar, pero con ruido real conviene más amplificación."), w->a);
        break;
    case STW_DEFOCUS_RANGE:
        snprintf(out, n, _("Desenfoque de %.1f ondas (%s) fuera del rango útil (1 a 40 ondas): con menos el patrón no se separa "
                           "bien y con más el disco es enorme y débil."), w->a, which(w->what));
        break;
    case STW_DISTANCE_SA:
        snprintf(out, n, _("Estrella artificial a %.4g m: la esférica que agrega la distancia no se calcula para este tipo de "
                           "telescopio (unos %.0f nm RMS en un espejo parabólico de la misma focal) y queda en la medida. "
                           "Alejala o medí a dos distancias."), w->b, w->a);
        break;
    case STW_COMA: {
        double nm = w->a;
        snprintf(out, n, _("La coma es grande (%.0f nm RMS, λ/%.0f): el telescopio puede estar descolimado o con flexión. Eso no "
                           "implica mala óptica: colimá y repetí la prueba antes de juzgarla."), nm, nm > 0 ? lambda_nm / nm : 0);
        break;
    }
    default: snprintf(out, n, "?"); break;
    }
}

void st_headline(const TsStudy *s, char *out, size_t n)
{
    const TsStResult *r = &s->st.res;
    const TsStStats *h = ts_startest_headline(s);
    snprintf(out, n, _("<b>Strehl %.3f</b> sin coma (%.3f con coma)   ·   RMS λ/%.0f   ·   P-V λ/%.1f   ·   residuo %.4f"),
             h->strehl, r->all.strehl, h->rms > 0 ? 1 / h->rms : 0, h->pv > 0 ? 1 / h->pv : 0, r->residual);
}

void study_name(const TsStudy *s, char *out, size_t n)
{
    const char *k = TS_STUDY_NAMES[s->kind];
    size_t kl = strlen(k);
    static const char *const SEP = " — ", *const NONE = "sin instrumento";
    if (!s->name[0]) { snprintf(out, n, "%s", _(k)); return; }
    if (!strncmp(s->name, k, kl) && (!s->name[kl] || !strncmp(s->name + kl, SEP, strlen(SEP)))) {
        const char *rest = s->name + kl;
        if (*rest && !strcmp(rest + strlen(SEP), NONE)) snprintf(out, n, "%s%s%s", _(k), SEP, _(NONE));
        else snprintf(out, n, "%s%s", _(k), rest);
        return;
    }
    snprintf(out, n, "%s", s->name);
}

void see_headline(const TsStudy *s, char *out, size_t n)
{
    const TsSeeResult *r = &s->see.res;
    char z[80] = "", t[80] = "";
    if (isfinite(r->eps_500z)) snprintf(z, sizeof z, _(" (%.2f″ al cenit)"), r->eps_500z);
    if (isfinite(r->tau0_500)) snprintf(t, sizeof t, _("   ·   V %.1f m/s, τ0 %.1f ms"), r->V, 1000 * r->tau0_500);
    snprintf(out, n, _("<b>Seeing %.2f″</b> a 500 nm%s   ·   r0 %.1f cm   ·   Antoniadi %s   ·   Pickering %d%s"), r->eps_500, z,
             100 * r->r0_500, ts_antoniadi_roman(r->antoniadi), r->pickering, t);
}

void jd_text(double jd, char *out, size_t n)
{
    if (!(jd > 0)) { if (n) out[0] = 0; return; }
    double z = floor(jd + 0.5), f = jd + 0.5 - z, a = z;
    if (z >= 2299161) { double al = floor((z - 1867216.25) / 36524.25); a = z + 1 + al - floor(al / 4); }
    double b = a + 1524, c = floor((b - 122.1) / 365.25), d = floor(365.25 * c), e = floor((b - d) / 30.6001);
    int day = (int)(b - d - floor(30.6001 * e)), month = (int)(e < 14 ? e - 1 : e - 13), year = (int)(month > 2 ? c - 4716 : c - 4715);
    int mins = (int)lround(f * 1440);
    if (mins >= 1440) mins = 1439;
    snprintf(out, n, "%04d-%02d-%02d %02d:%02d UTC", year, month, day, mins / 60, mins % 60);
}
