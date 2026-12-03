/* Telescopium — la ventana principal.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#ifndef TS_APP_H
#define TS_APP_H

#include <gtk/gtk.h>
#include "settings.h"
#include "sim.h"
#include "../core/scopes.h"
#include "../core/studies.h"

typedef struct {
    Settings st;
    Sim sim;
    TsScopes scopes;
    int cur;                         /* instrumento elegido en la lista */
    TsStudies studies;
    int cur_study;                   /* el estudio abierto (índice en studies), −1 si ninguno */
    GtkTreeStore *study_store;
    GtkWidget *study_view, *right_nb;
    guint save_pending;
    GtkWidget *win, *menubar, *toolbar, *statusbar, *info_label;
    GtkWidget *left_nb, *right_box, *area;
    GtkActionGroup *actions;
    GtkUIManager *ui;
    GtkListStore *scope_store;
    GtkWidget *scope_view;
    /* controles de la derecha */
    GtkWidget *ab_spin[TS_AB_N], *ab_angle[TS_AB_N], *ab_pv_label[TS_AB_N], *units_combo, *tde_start;
    GtkWidget *defocus_spin, *defocus_mm, *lambda_spin, *stretch_combo, *gamma_spin, *zoom_spin;
    GtkWidget *interf_check, *fringes_spin, *xy_check;
    guint pending;                   /* el cálculo pendiente (para no recalcular a cada tecla) */
    int filling, full;
    char rc_default[8][512];
    int n_rc_default;
} App;

void app_apply_theme(App *a);
void app_status(App *a, const char *fmt, ...) __attribute__((format(printf, 2, 3)));
void app_fill_scopes(App *a);
void app_select_scope(App *a, int i);

/* app.c: pasa a los controles lo que hay en a->st y a->sim.scope, y recalcula */
void app_sim_to_ui(App *a);
void app_title(App *a);
TsStudy *app_study(App *a);

/* studies_ui.c: la lista de estudios (panel izquierdo) */
GtkWidget *studies_panel_new(App *a);
void studies_fill(App *a);
void studies_open(App *a, int i);
void studies_new(App *a, int kind);
void studies_rename(App *a);
void studies_duplicate(App *a);
void studies_delete(App *a);
void studies_export_pdf(App *a);
void studies_after_sim(App *a);      /* la simulación terminó: guardar el estudio y su miniatura */
void studies_scope_changed(App *a);  /* se eligió otro instrumento para el estudio abierto */

/* dialogs.c */
int  ts_study_dialog(App *a, TsStudy *s);   /* nombre y notas; 1 si se aceptó */
void ts_prefs_dialog(App *a);
void ts_keys_dialog(App *a);
void ts_about_dialog(App *a);
/* El editor de un instrumento: 1 si se aceptó (y s quedó cambiado). */
int  ts_scope_dialog(App *a, TsScope *s, const char *title);

#endif
