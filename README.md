# Telescopium

*Telescope optics simulation, star test, diffraction and atmospheric seeing*

**Telescopium** es la app de [Sculptor Astro Soft](https://github.com/sculptor-astro-soft) sobre **el telescopio y
la atmósfera**, para el escritorio Unix: simular la óptica de cualquier telescopio (como Aberrator), analizar el
star test con imágenes reales y medir el seeing. Sirve para refractores acromáticos y apocromáticos, newtonianos,
Cassegrain, Ritchey-Chrétien, Schmidt-Cassegrain y Maksutov, con su obstrucción central y su araña. Es la hermana
de escritorio de **Star Test Analyzer** (`startest-android`) y **Seeing Analyzer** (`seeing-android`), y forma
parte de la suite **Sculptor Observatorium**: caracteriza el instrumento que usan las demás apps de la familia.

Está pensada para aficionados y para estudiantes de liceo y de los primeros años de facultad. Está escrita en C con
GTK2 y Cairo; compila en Slackware 15.0 (también de 32 bits) y en cualquier Linux o BSD con GTK 2.24.

El nombre es el de la constelación austral de Lacaille, de la misma tanda que **Sculptor**.

## Estado: la presentación

Por ahora están la **presentación** (el medallón, el nombre y la descripción), el ícono y los
módulos comunes de la familia, con una ventana vacía. El simulador (instrumentos, pupila con obstrucción y araña,
aberraciones de Zernike, la estrella en foco y fuera de foco, MTF, energía encerrada y Strehl) llega en la **0.1**;
después, en la 0.2 el cromatismo y la turbulencia, en la 0.3 el star test con imágenes reales y en la 0.4 el seeing.

## Compilar

```
make            # programa
make install    # PREFIX=/usr/local; DESTDIR para paquetes. Sin «install -D»: anda con el install de los BSD
```

Hace falta GTK 2.24 (con Cairo y Pango), gettext (`msgfmt`) y un compilador de C99. En Slackware 15.0 está todo.

### Debian y Ubuntu

GTK 2 sigue en los repositorios (Debian 12 y 13, Ubuntu 22.04 y 24.04). Hacen falta el compilador, `pkg-config`,
los archivos de desarrollo de GTK 2 (que traen también los de GLib, Cairo, Pango y Fontconfig) y `gettext`, que
compila las traducciones. Telescopium no usa la red.

```sh
sudo apt install build-essential pkg-config libgtk2.0-dev gettext git
git clone https://github.com/sculptor-astro-soft/telescopium.git
cd telescopium
make
sudo make install          # o ./telescopium sin instalar
```

Si falta algo, `make` lo avisa antes de compilar y dice qué paquete instalar. Para comprobarlo a mano:

```sh
pkg-config --modversion gtk+-2.0      # tiene que decir 2.24.x
msgfmt --version                      # viene con gettext
```

En Fedora: `sudo dnf install gcc make pkgconf-pkg-config gtk2-devel gettext`.

## Créditos

- Fuentes de la presentación: Marcellus SC y EB Garamond (SIL Open Font License, ver `data/fonts`).
- Módulos comunes de la familia (iguales en todas las apps): `src/splash.*` y `src/splash_img.h` (el medallón de
  `art/splash/`, compilado con `tools/png2c.py`), `src/i18n.*` y `core/gettext.h`, `src/app_icon.*` y
  `src/app_icon_img.h` (el ícono: el dibujo del medallón sin el anillo, `art/icon/`) y `src/sculptor_icons.*` (la
  barra).
- El medallón es un refractor en corte con los rayos hasta el foco y, debajo, el disco de Airy en relieve; se dibuja
  en `uranographia/tools/splash_art.py`.

## Licencia

GNU General Public License, versión 3 o posterior (`LICENSE`). © 2026 Sculptor Astro Soft.
