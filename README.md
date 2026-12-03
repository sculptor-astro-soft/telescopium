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

![Telescopium 0.1 en desarrollo: el star test de un refractor de 80 mm f/15 con 0,08 ondas RMS de esférica, junto al mismo telescopio perfecto](docs/captura.png)

![La estrella en foco de un Maksutov de 90 mm con esférica y coma, en escala logarítmica, y su perfil](docs/captura-foco.png)

## Estado (0.1 en desarrollo): el simulador

- **Estudios:** cada trabajo es un estudio que se guarda solo, agrupado por tipo en el panel izquierdo
  (*Simulaciones ópticas*, *Star tests*, *Seeing*), con su miniatura, su nombre y sus notas (F2). **Archivo → Nuevo**
  abre una *Simulación de difracción*; la *Prueba de star test* y la *Medición de seeing* llegan en los próximos
  pasos. Cada estudio se **exporta en PDF** (Ctrl+P): un informe A4 con los datos, los números y las vistas.

- **Instrumentos:** los telescopios del **perfil del observador compartido** de la familia
  (`~/.config/sculptor-astro-soft/profile.json`) aparecen solos, con el tipo adivinado por el nombre («SCT»,
  «Mak», «ETX», «Dobson», «ED»…). A cada uno se le da el tipo, la obstrucción central, la araña (de 0 a 4 brazos,
  grosor y ángulo) y la cámara con su píxel. Lo nuevo se agrega también al perfil, para las otras apps. Sin perfil,
  hay tres ejemplos.
- **La pupila:** abertura, obstrucción y brazos de la araña, muestreados con antialias (una araña de 1 mm se ve igual
  que una de 3, solo que más fina).
- **Aberraciones de Zernike** (normalizadas de Noll): desenfoque, esférica, zonas (esférica de 2.º orden),
  astigmatismo, coma y trébol con su orientación, y **borde caído** desde un radio a elección. Se dan en **ondas RMS**
  o en **ondas P-V** de cada término, a gusto.
- **La estrella**, por difracción de Fraunhofer (FFT de la pupila):
  - **en foco**, con su perfil por el centro en escala logarítmica contra el de la pupila perfecta (se ven los
    anillos y las espigas de la araña);
  - **el star test**: intrafocal, en foco y extrafocal a ±N ondas de desenfoque (y cuántos milímetros son en el
    enfocador), al lado del mismo telescopio sin aberraciones;
  - **el frente de onda**, en colores o como **interferograma** con franjas de inclinación;
  - **la MTF** (promedio y cortes en x e y), contra la pupila perfecta y la abertura sin obstrucción;
  - **la energía encerrada**, con los radios del 50 y del 80 %.
- **Números:** razón de **Strehl** (y la estimación de Maréchal), P-V y RMS del frente de onda, λ/D en segundos de
  arco, escala de placa de la cámara y muestreo (píxeles por λ/D, el f/ que pide Nyquist).
- **Línea de comandos** sin ventana: el informe, cualquier vista en PNG y las curvas en CSV.
- Presentación, ícono, barra de herramientas, visión nocturna (V o F12), pantalla completa (P o F11), F1 con las
  teclas y los cuatro idiomas de la familia (Preferencias → Idioma).

Lo que viene:
- **0.2** — cromatismo (focos por longitud de onda, mezcla en V o RGB, espectro secundario de un acromático, residuo
  de un apocromático) y turbulencia (pantallas de fase de Kolmogorov con r₀); planetas y dobles simulados.
- **0.3** — análisis del star test con imágenes reales: ajuste de Zernike, P-V, RMS y Strehl.
- **0.4** — seeing con videos cortos de estrella: FWHM y movimiento por cuadro, r₀ y seeing en segundos de arco.

La hoja de ruta está en [`docs/DISENO.md`](docs/DISENO.md).

## Línea de comandos

```
telescopium --list                                  # los instrumentos
telescopium --sim --instrument Refractor --spherical 0.25 --pv
                                                    # λ/4 P-V de esférica: Strehl 0,80 (Rayleigh)
telescopium --sim --aperture 200 --focal 1200 --type newtonian --coma 0.05 --coma-angle 30 \
            --view startest --star-defocus 6 --png startest.png
telescopium --sim --instrument C8 --astigmatism 0.06 --view wavefront --interferogram --png franjas.png
telescopium --sim --instrument C8 --mtf mtf.csv --ee energia.csv
telescopium --sim --instrument Refractor --spherical 0.07 --pdf informe.pdf --title "Mi refractor"
```

`telescopium --help` muestra todas las opciones.

## Unidades

- Las aberraciones están en **ondas** de la longitud de onda de trabajo (550 nm si no se cambia). En RMS, cada término
  de Zernike con coeficiente 1 tiene RMS 1 sobre la pupila sin obstruir; en P-V, el coeficiente es el pico a valle
  del término (λ/4 P-V de esférica son 0,0745 RMS).
- El desenfoque del star test es el término clásico W₀₂₀·ρ² en ondas P-V, que es lo que se mueve el enfocador:
  Δz = 8·N²·λ·W₀₂₀ (5 ondas a f/15 en 550 nm son 4,95 mm).
- La imagen se normaliza al pico de la imagen perfecta de la misma pupila: el máximo en foco es la razón de Strehl
  (la obstrucción y la araña, que no son aberraciones, se ven en la MTF y en la energía encerrada).

## Datos

```
~/.config/sculptor-astro-soft/profile.json   el perfil compartido: los telescopios (nombre, abertura y focal)
~/.config/telescopium/instruments.json       lo que solo usa Telescopium: tipo, obstrucción, araña, cámara
~/.config/telescopium/desktop.ini            preferencias, la vista y el último estudio abierto
~/.local/share/telescopium/estudios/         los estudios: <id>.json, su miniatura <id>.png y, si hace falta,
                                             una carpeta <id>/ con lo que produce
```

## Compilar

```
make            # programa
make test       # pruebas del núcleo, sin GTK
make asan       # las mismas con AddressSanitizer y UBSan
make install    # PREFIX=/usr/local; DESTDIR para paquetes. Sin «install -D»: anda con el install de los BSD
```

Hace falta GTK 2.24 (con Cairo y Pango), gettext (`msgfmt`) y un compilador de C99. En Slackware 15.0 está todo.
Hay un SlackBuild en `slackware/`. Una simulación entera (ocho FFT, cuatro de ellas de 1024×1024) usa unos 30 MB y tarda unas
décimas de segundo; al mover un control se recalcula solo lo que cambió.

### Debian y Ubuntu

GTK 2 sigue en los repositorios (Debian 12 y 13, Ubuntu 22.04 y 24.04). Hacen falta el compilador, `pkg-config`,
los archivos de desarrollo de GTK 2 (que traen también los de GLib, Cairo, Pango y Fontconfig) y `gettext`, que
compila las traducciones. Telescopium no usa la red.

```sh
sudo apt install build-essential pkg-config libgtk2.0-dev gettext git
git clone https://github.com/sculptor-astro-soft/telescopium.git
cd telescopium
make
make test
sudo make install          # o ./telescopium sin instalar
```

Si falta algo, `make` lo avisa antes de compilar y dice qué paquete instalar. Para comprobarlo a mano:

```sh
pkg-config --modversion gtk+-2.0      # tiene que decir 2.24.x
msgfmt --version                      # viene con gettext
```

Las pruebas (`make test`) no necesitan GTK: alcanza con `build-essential`.

En Fedora: `sudo dnf install gcc make pkgconf-pkg-config gtk2-devel gettext`.

## Créditos

- Polinomios de Zernike normalizados según R. J. Noll, «Zernike polynomials and atmospheric turbulence», JOSA 66,
  207 (1976). Criterio de Maréchal y razón de Strehl según Born y Wolf, *Principles of Optics*, cap. 9. El star test
  como lo cuenta H. R. Suiter, *Star Testing Astronomical Telescopes* (Willmann-Bell, 1994). La idea de la
  simulación, de *Aberrator* de Cor Berrevoets.
- FFT 2D de Photometria (por Planetographia); lector de JSON de Uranographia; perfil del observador compartido de
  Ephemerides.
- Fuentes de la presentación: Marcellus SC y EB Garamond (SIL Open Font License, ver `data/fonts`).
- Módulos comunes de la familia (iguales en todas las apps): `src/splash.*` y `src/splash_img.h` (el medallón de
  `art/splash/`, compilado con `tools/png2c.py`), `src/i18n.*` y `core/gettext.h`, `src/app_icon.*` y
  `src/app_icon_img.h` (el ícono: el dibujo del medallón sin el anillo, `art/icon/`), `src/sculptor_icons.*` (la
  barra), `core/profile.*` y `core/json.*` (el perfil compartido).
- El medallón es un refractor en corte con los rayos hasta el foco y, debajo, el disco de Airy en relieve; se dibuja
  en `uranographia/tools/splash_art.py`.

## Licencia

GNU General Public License, versión 3 o posterior (`LICENSE`). © 2026 Sculptor Astro Soft.
