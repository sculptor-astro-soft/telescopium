# Telescopium — óptica del telescopio y seeing: star test, simulación óptica y medición del seeing.
# GTK 2.24 + Cairo. Compila en Slackware 15.0 (también 32 bits) y en cualquier Linux o BSD con GTK 2.24.
#
#   make            programa
#   make test       pruebas del núcleo (no necesitan GTK)
#   make asan       pruebas con AddressSanitizer y UBSan
#   make install    PREFIX=/usr/local, DESTDIR para paquetes

PREFIX    ?= /usr/local
DATADIR   ?= $(PREFIX)/share/telescopium
LOCALEDIR ?= $(PREFIX)/share/locale
DESTDIR   ?=
CC        ?= cc
CFLAGS    ?= -O2 -g
CFLAGS    += -std=gnu99 -Wall -Wextra -Wno-unused-parameter
# Videos de más de 2 GB también en sistemas de 32 bits (los de seeing, en la 0.4).
CPPFLAGS  += -D_FILE_OFFSET_BITS=64 -D_LARGEFILE_SOURCE
LDLIBS    += -lm

# Sin los archivos de desarrollo de GTK 2, pkg-config no devuelve nada y el compilador se detiene en
# «glib.h: No such file or directory». Se avisa antes, solo si se compila el programa (las pruebas no usan GTK).
ifneq ($(if $(MAKECMDGOALS),$(filter all telescopium install,$(MAKECMDGOALS)),si),)
ifneq ($(shell pkg-config --exists gtk+-2.0 2>/dev/null && echo si),si)
$(error Faltan pkg-config o los archivos de desarrollo de GTK 2 (gtk+-2.0). Debian/Ubuntu: sudo apt install build-essential pkg-config libgtk2.0-dev libpng-dev gettext ; Fedora: sudo dnf install gcc make pkgconf-pkg-config gtk2-devel gettext ; Slackware 15: vienen con gtk+2)
endif
ifeq ($(shell command -v msgfmt 2>/dev/null),)
$(error Falta msgfmt para compilar las traducciones. Debian/Ubuntu: sudo apt install gettext ; Fedora: sudo dnf install gettext ; Slackware 15: paquete gettext-tools)
endif
endif

GTK_CFLAGS := $(shell pkg-config --cflags gtk+-2.0)
GTK_LIBS   := $(shell pkg-config --libs gtk+-2.0)
# libpng: para los PNG de 16 bits (gdk-pixbuf los baja a 8). Viene con GTK en todas partes.
PNG_CFLAGS := $(shell pkg-config --cflags libpng 2>/dev/null)
PNG_LIBS   := $(or $(shell pkg-config --libs libpng 2>/dev/null),-lpng)
CPPFLAGS   += $(PNG_CFLAGS)
LDLIBS     += $(PNG_LIBS) -lpthread

# Idiomas: el texto de las fuentes está en español; po/<idioma>.po lo traduce.
LINGUAS = en fr pt
MO      = $(LINGUAS:%=locale/%/LC_MESSAGES/telescopium.mo)
I18N    = -DGETTEXT_PACKAGE='"telescopium"' -DLOCALEDIR='"$(LOCALEDIR)"'

APP  = telescopium
# core/: sin GTK. fft viene de Photometria (por Planetographia), json de Uranographia, profile de Ephemerides
# (el perfil del observador compartido); optics y scopes son propios.
CORE = core/fft.o core/json.o core/jsonw.o core/profile.o core/optics.o core/turb.o core/chroma.o core/scopes.o core/studies.o \
       core/image.o core/ser.o core/ststack.o core/stfit.o core/seeing.o core/sheet.o core/glass.o core/glass_data.o core/raytrace.o core/rttemplates.o core/rtio.o core/rtplot.o
SRC  = src/settings.o src/sim.o src/draw.o src/report.o src/cli.o src/dialogs.o src/splash.o src/app_icon.o src/about.o src/sculptor_icons.o \
       src/tp_icons.o src/studies_ui.o src/imgload.o src/sttext.o src/startest_ui.o src/seeing_ui.o src/sheet_ui.o src/system_ui.o src/simextra_ui.o src/i18n.o src/app.o

all: $(APP) $(MO)

$(APP): $(CORE) $(SRC)
	$(CC) $(CFLAGS) $(LDFLAGS) -o $@ $^ $(GTK_LIBS) $(LDLIBS)

core/%.o: core/%.c core/*.h
	$(CC) $(CPPFLAGS) $(CFLAGS) $(I18N) -c -o $@ $<

src/%.o: src/%.c src/*.h core/*.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -Wno-deprecated-declarations -DDATADIR='"$(DATADIR)"' $(I18N) $(GTK_CFLAGS) -c -o $@ $<

locale/%/LC_MESSAGES/telescopium.mo: po/%.po
	@mkdir -p $(dir $@)
	msgfmt -c -o $@ $<

# po/telescopium.pot desde las fuentes, y las traducciones al día con él
pot:
	xgettext --from-code=UTF-8 -k_ -kN_ -kC_:1c,2 -kngettext:1,2 --add-comments=TRANSLATORS: --package-name=Telescopium \
	  --msgid-bugs-address=https://github.com/sculptor-astro-soft/telescopium/issues -o po/telescopium.pot core/*.c src/*.c
update-po: pot
	for l in $(LINGUAS); do msgmerge -q --backup=none -U po/$$l.po po/telescopium.pot; msgattrib --no-obsolete -o po/$$l.po po/$$l.po; done

tests/test_core: tests/test_core.c $(CORE:.o=.c) core/*.h
	$(CC) $(CPPFLAGS) $(CFLAGS) -o $@ tests/test_core.c $(CORE:.o=.c) $(LDLIBS)

test: tests/test_core
	./tests/test_core

asan:
	$(CC) $(CPPFLAGS) -std=gnu99 -O1 -g -fsanitize=address,undefined -fno-omit-frame-pointer \
	    -o tests/test_core_asan tests/test_core.c $(CORE:.o=.c) $(LDLIBS)
	TS_QUICK=1 ./tests/test_core_asan

# Sin «install -D» (GNU): así también anda con el install de los BSD.
SHARE = $(DESTDIR)$(PREFIX)/share
install: $(APP) $(MO)
	mkdir -p $(DESTDIR)$(PREFIX)/bin $(DESTDIR)$(DATADIR)/themes $(DESTDIR)$(DATADIR)/fonts \
	  $(SHARE)/applications $(SHARE)/doc/telescopium
	install -m 755 $(APP) $(DESTDIR)$(PREFIX)/bin/$(APP)
	install -m 644 data/themes/classic.gtkrc data/themes/night.gtkrc $(DESTDIR)$(DATADIR)/themes/
	install -m 644 data/fonts/* $(DESTDIR)$(DATADIR)/fonts/
	for l in $(LINGUAS); do mkdir -p $(DESTDIR)$(LOCALEDIR)/$$l/LC_MESSAGES; \
	  install -m 644 locale/$$l/LC_MESSAGES/telescopium.mo $(DESTDIR)$(LOCALEDIR)/$$l/LC_MESSAGES/; done
	install -m 644 telescopium.desktop $(SHARE)/applications/
	# El ícono de la app (el dibujo del medallón, art/icon), en el tema hicolor.
	for s in 16 22 24 32 48 64 128 256; do if [ -f art/icon/telescopium-$$s.png ]; then \
	  mkdir -p $(SHARE)/icons/hicolor/$${s}x$${s}/apps; \
	  install -m 644 art/icon/telescopium-$$s.png $(SHARE)/icons/hicolor/$${s}x$${s}/apps/telescopium.png; fi; done
	mkdir -p $(SHARE)/icons/hicolor/scalable/apps
	install -m 644 art/icon/telescopium.svg $(SHARE)/icons/hicolor/scalable/apps/
# si ya hay una caché de íconos en este PREFIX, se rehace: con una caché vieja el menú no ve el ícono nuevo
	if [ -z "$(DESTDIR)" ] && { [ -f $(PREFIX)/share/icons/hicolor/index.theme ] || \
	     [ -f $(PREFIX)/share/icons/hicolor/icon-theme.cache ]; }; then \
	  gtk-update-icon-cache -q -f -t $(PREFIX)/share/icons/hicolor || true; fi
	install -m 644 README.md docs/DISENO.md $(SHARE)/doc/telescopium/
	install -m 755 uninstall.sh $(DESTDIR)$(DATADIR)/uninstall.sh

# Solo lo instalado, sin preguntar (para los paquetes); ./uninstall.sh además ofrece borrar los archivos del usuario.
uninstall:
	rm -f $(DESTDIR)$(PREFIX)/bin/$(APP) $(SHARE)/applications/telescopium.desktop
	for l in $(LINGUAS); do rm -f $(DESTDIR)$(LOCALEDIR)/$$l/LC_MESSAGES/telescopium.mo; done
	for s in 16 22 24 32 48 64 128 256; do rm -f $(SHARE)/icons/hicolor/$${s}x$${s}/apps/telescopium.png; done
	rm -f $(SHARE)/icons/hicolor/scalable/apps/telescopium.svg
	rm -rf $(DESTDIR)$(DATADIR) $(SHARE)/doc/telescopium
	if [ -z "$(DESTDIR)" ] && { [ -f $(PREFIX)/share/icons/hicolor/index.theme ] || \
	     [ -f $(PREFIX)/share/icons/hicolor/icon-theme.cache ]; }; then \
	  gtk-update-icon-cache -q -f -t $(PREFIX)/share/icons/hicolor || true; fi

clean:
	rm -rf locale
	rm -f $(APP) core/*.o src/*.o tests/test_core tests/test_core_asan

# Redibuja los PNG del medallón, art/icon, src/app_icon_img.h y src/splash_img.h desde art/splash/telescopium.svg
# (el medallón se dibuja en uranographia/tools/splash_art.py; necesita rsvg-convert).
art:
	rsvg-convert -w 168 -h 168 art/splash/telescopium.svg -o art/splash/telescopium-168.png
	rsvg-convert -w 336 -h 336 art/splash/telescopium.svg -o art/splash/telescopium-336.png
	python3 tools/png2c.py art/splash/telescopium-168.png src/splash_img.h
	python3 tools/app_icon.py art/splash/telescopium.svg telescopium art/icon && mv art/icon/app_icon_img.h src/

.PHONY: art all test asan install uninstall clean pot update-po
