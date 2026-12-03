/* Telescopium — la ventana, todavía vacía: la presentación y los módulos de la familia. El simulador llega en la 0.1.
 * Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior. */
#include "version.h"
#include "splash.h"
#include "splash_img.h"
#include "app_icon.h"
#include "i18n.h"

#include <stdio.h>
#include <string.h>

int main(int argc, char **argv)
{
    i18n_init(LOCALEDIR);
    for (int i = 1; i < argc; i++)
        if (!strcmp(argv[i], "--version")) { printf("Sculptor Telescopium %s\n", TS_VERSION); return 0; }
    gtk_init(&argc, &argv);
    app_icon_init();                 /* antes de la primera ventana, la presentación incluida */
    const SplashText st = { "Telescopium", "Optics and seeing, tested and measured",
        N_("Óptica del telescopio y seeing: el star test, la simulación de la óptica de cualquier telescopio y la "
           "medición del seeing."), TS_VERSION };
    splash_show(splash_png, sizeof splash_png, &st);
    splash_step(0.5, _("Armando la ventana…"));
    GtkWidget *win = gtk_window_new(GTK_WINDOW_TOPLEVEL);
    gtk_window_set_title(GTK_WINDOW(win), "Sculptor Telescopium");
    gtk_window_set_default_size(GTK_WINDOW(win), 640, 400);
    g_signal_connect(win, "destroy", G_CALLBACK(gtk_main_quit), NULL);
    gtk_container_add(GTK_CONTAINER(win), gtk_label_new(_("Telescopium está en preparación: el simulador llega en la 0.1.")));
    splash_close();
    gtk_widget_show_all(win);
    gtk_main();
    return 0;
}
