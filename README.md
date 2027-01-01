# Telescopium

<img src="docs/banner.png" alt="Telescopium: la pantalla con la que arranca" width="600">

*Telescope optics simulation, star test, diffraction and atmospheric seeing*

**Telescopium** es la app sobre **el telescopio y la atmósfera**, para el escritorio (GNU/Linux, BSD y Windows):
simular la óptica de cualquier telescopio (como Aberrator), armar sistemas ópticos con trazado de rayos, analizar el
star test con imágenes reales y medir el seeing. Sirve para refractores acromáticos y apocromáticos, newtonianos,
Cassegrain, Ritchey-Chrétien, Schmidt-Cassegrain y Maksutov, con su obstrucción central y su araña. El nombre es el de
la constelación austral de Lacaille, de la misma tanda que **Sculptor**.

Es parte de la suite [Sculptor Observatorium](https://github.com/sculptor-astro-soft/observatorium) de Sculptor Astro
Soft, que reúne los programas de escritorio. Caracteriza el instrumento que usan las demás apps de la familia. Tiene
versión para Android: **Star Test Analyzer** (`startest-android`) y **Seeing Analyzer** (`seeing-android`). Está
pensada para aficionados y para estudiantes de liceo y de los primeros años de facultad. Está escrita en C con GTK2 y
Cairo.

**Página oficial:** [sculptor-astro.net/escritorio/telescopium.html](https://sculptor-astro.net/escritorio/telescopium.html)

![Telescopium 0.1 en desarrollo: el star test de un refractor de 80 mm f/15 con 0,08 ondas RMS de esférica, junto al mismo telescopio perfecto](docs/captura.png)

![La estrella en foco de un Maksutov de 90 mm con esférica y coma, en escala logarítmica, y su perfil](docs/captura-foco.png)

## Qué hace (versión 0.1, en desarrollo)

- **Estudios:** cada trabajo es un estudio que se guarda solo, agrupado por tipo en el panel izquierdo
  (*Simulaciones ópticas*, *Star tests*, *Seeing*, *Sistemas ópticos*), con su miniatura, su nombre y sus notas (F2).
  **Archivo → Nuevo** abre una *Simulación de difracción*, una *Prueba de star test*, una *Medición de seeing* o un
  *Sistema óptico*.
  Cada estudio se **exporta en PDF** (Ctrl+P): un informe A4 con los datos, los números y las vistas.

- **Prueba de star test con imágenes reales:** una imagen extrafocal y una intrafocal (PNG de 8 o 16 bits, JPG, TIFF,
  FITS) o un **video SER** corto de cada lado, que se apila como en la app Star Test (centrado por centroide y
  correlación, afuera los cuadros malos). El ajuste es el de startest-android pasado a C: recuperación de fase con
  diversidad de foco, las dos imágenes juntas con las mismas aberraciones (Z5 a Z11, Z22 y Z37 de Noll), el
  desenfoque y el centrado de cada una, el desenfoque del seeing y la gamma de la cámara. Da el **Strehl**, el
  **RMS** y el **P-V** en el mejor foco (como λ/n), **sin la coma**, que suele ser de colimación y no de la óptica
  (como en WinRoddier; el valor con coma se muestra al lado), los coeficientes con su incertidumbre formal, y los avisos de la app (saturación,
  muestreo, desenfoque desparejo, parámetros en el límite…). La vista **Ajuste** (6) muestra cada imagen, el modelo y
  la diferencia, con los perfiles radiales; el frente de onda, el star test, la MTF y la energía encerrada salen del
  telescopio con las aberraciones medidas. El análisis corre aparte (se puede seguir usando la ventana o cancelarlo)
  y con las imágenes de ejemplo de la app da lo mismo que el script de Python (Strehl 0,937 con coma, 0,969 sin coma)
  en 4 s en lugar de 20. **Estudio → Simular con las aberraciones medidas** abre una simulación con ellas, para
  mover cada una y ver qué cambia.

- **Medición de seeing con un video corto de una estrella:** un SER (o una carpeta de cuadros) grabado con
  exposiciones de pocos milisegundos. Es el análisis de seeing-android (seeing_tau0.py 2.5) pasado a C: la estrella
  seguida cuadro a cuadro, afuera los cuadros sin estrella, los saltos del seguimiento y la oscilación del principio;
  la deriva quitada por tramos; el eje de menor movimiento si la montura agrega movimiento en una dirección (o el
  perpendicular a la deriva sin seguimiento); rechazo a 3 sigma. El **r₀** sale de comparar la varianza del movimiento
  con un modelo de la turbulencia (G-tilt de von Kármán con escala externa L₀, la exposición, la deriva quitada y el
  pasa-altos, con el mismo tratamiento que los datos), y también por la fórmula clásica, por la función de estructura
  temporal (que da la **velocidad del viento V** y **τ₀**) y por la MTF de los apilados. Da el **seeing a 500 nm y al
  cenit** (con la estrella, el lugar del perfil y la hora del video se calcula la altura; sin seguimiento, la escala se
  calibra con la deriva sidérea), **Antoniadi y Pickering**, el Strehl instantáneo y los picos del espectro
  (vibraciones). La vista es un tablero: el movimiento, la dispersión, la función de estructura, el espectro, los
  apilados y el Strehl; el informe PDF tiene tres páginas. Con un video sintético de r₀ = 7 cm y V = 8 m/s da lo
  mismo que el script de Python (r₀ 6,95 cm, V 7,7 m/s) en 4 s en lugar de 16.

![Una medición de seeing: el movimiento sin la deriva, la dispersión, la función de estructura con el modelo, el espectro, los apilados y el Strehl instantáneo](docs/captura-seeing.png)

- **Instrumentos:** los telescopios del **perfil del observador compartido** de la familia
  (`~/.config/sculptor-astro-soft/profile.json`) aparecen solos, con el tipo adivinado por el nombre («SCT»,
  «Mak», «ETX», «Dobson», «ED»…). A cada uno se le da el tipo, la obstrucción central, la araña (de 0 a 4 brazos,
  grosor y ángulo) y la cámara con su píxel. Lo nuevo se agrega también al perfil, para las otras apps. Sin perfil,
  hay tres ejemplos.
- **La pupila:** abertura, obstrucción y brazos de la araña, muestreados con antialias (una araña de 1 mm se ve igual
  que una de 3, solo que más fina).
- **Aberraciones de Zernike** (normalizadas de Noll): desenfoque, esférica, zonas (esférica de 2.º orden), esférica
  de 3.er orden, astigmatismo, coma y trébol con su orientación, y **borde caído** desde un radio a elección. Se dan en **ondas RMS**
  o en **ondas P-V** de cada término, a gusto.
- **La estrella**, por difracción de Fraunhofer (FFT de la pupila):
  - **en foco**, con su perfil por el centro en escala logarítmica contra el de la pupila perfecta (se ven los
    anillos y las espigas de la araña);
  - **el star test**: intrafocal, en foco y extrafocal a ±N ondas de desenfoque (y cuántos milímetros son en el
    enfocador), al lado del mismo telescopio sin aberraciones;
  - **el frente de onda**, en colores o como **interferograma** con franjas de inclinación;
  - **la MTF** (promedio y cortes en x e y), contra la pupila perfecta y la abertura sin obstrucción;
  - **la energía encerrada**, con los radios del 50 y del 80 %;
  - **Ronchi y Foucault**: la red de Ronchi a los dos lados del foco (líneas por mm y cuántas sobre la pupila) y la
    cuchilla de Foucault en el foco, con rayos geométricos, junto a la óptica perfecta.

    ![Ronchi y Foucault de un newtoniano 200/1200 con esférica y una zona](docs/captura-ronchi.png)
- **Como en Aberrator**, además de los términos de Zernike:
  - **errores de la superficie**: una **zona** (un anillo levantado o hundido, con su radio y su ancho), **rugosidad**
    al azar (RMS y tamaño de las ondulaciones) y **corrientes en el tubo** (aire tibio contra una pared);
  - **luz blanca**: nueve longitudes de onda con la sensibilidad del ojo (CIE 1931) o de una **cámara color**, y la
    imagen **en color**; con el **objetivo trazado con rayos** según el tipo (el mismo trazador de los sistemas
    ópticos), un acromático muestra su espectro secundario según el par de vidrios, un apocromático su residuo, y un
    Schmidt-Cassegrain o un Maksutov el color de su corrector. El Strehl pasa a ser el policromático;
  - **atmósfera**: el seeing en segundos de arco, como **un cuadro instantáneo** (una pantalla de fase de Kolmogorov,
    con «otro cuadro» o la tecla T), una **exposición larga** o una **larga recentrada** como un apilado planetario;
    en foco y en el star test;
  - **estrellas dobles**: separación, diferencia de magnitud y ángulo de posición, con la caída de brillo entre las
    dos y los límites de Rayleigh, Dawes y Sparrow.

![Un acromático 102/660 en luz blanca: el color del star test y la estrella en foco](docs/captura-color.png)
- **Características del instrumento** (Instrumentos → *Características…*, o la tecla C): la ficha de una página con
  todo lo que se puede calcular de un telescopio, en la ventana y en PDF. **Resolución** (Rayleigh, Dawes, Sparrow),
  disco de Airy, primer cero, energía en el disco y primer anillo según la obstrucción; **la luz que junta** respecto
  del ojo, con la obstrucción, la araña y lo que deja cada espejo y cada superficie de vidrio según su tratamiento
  (sin tratar, tratada, multicapa, totalmente multicapa, alta transmisión como el UHTC; aluminio, aluminio
  mejorado, plata, dieléctrico) y el diagonal en visual; **magnitud límite visual** y **con la cámara** a 1, 30 y
  300 s (réflex, CMOS color o monocromo); aumentos mínimo, resolutivo, máximo habitual (2 por mm), para **dobles**
  (3 por mm) y extremo (4 por mm), con una tabla de oculares; muestreo de la cámara y el f/ de Nyquist; el **detalle
  mínimo en la Luna y en los planetas**; en los acromáticos, el **índice CA** con el criterio que cumple (Conrady,
  Rutten y van Venrooij, Sidgwick, PSF policromática); el campo sin coma de los newtonianos; **la figura de
  difracción ideal**, **la MTF ideal** con y sin obstrucción y la energía encerrada. Cómo se calcula cada cosa, en
  el botón Ayuda de la ventana.

![La ficha de un refractor de 80 mm f/15](docs/captura-ficha.png)

- **Sistemas ópticos con trazado de rayos** (Estudio → Nuevo → *Sistema óptico*): se arranca de una plantilla —
  lente simple, doblete cementado, doblete con aire (Fraunhofer), doblete ED, espejo esférico, Newton, Cassegrain
  clásico, Ritchey-Chrétien, Dall-Kirkham, Schmidt-Cassegrain, Maksutov-Cassegrain (Gregory) o cámara Schmidt— que
  se arma y **se resuelve** para la abertura y la focal pedidas (la esférica, el color y, donde se puede, la coma; la
  zona neutra de los correctores Schmidt), y queda una **tabla de superficies editable**: radio, cónica, asféricos,
  espesor, vidrio y semidiámetro. Se ven **el corte con los rayos**, los **diagramas de puntos a través del foco y en
  el campo** con el disco de Airy y cada color, la **aberración longitudinal** por zona, **el foco contra la longitud
  de onda** (el espectro secundario), los **abanicos de rayos** y **el frente de onda** con sus Zernike, el RMS y el
  Strehl por color y policromático (con la sensibilidad del ojo). Un botón pasa ese frente de onda al simulador
  (**Simular difracción**). El **catálogo de vidrios** trae Schott y Ohara con sus fórmulas de dispersión (de
  refractiveindex.info, CC0), la fluorita, clásicos con plomo por nd y Vd, y los vidrios propios
  (`~/.config/telescopium/vidrios.txt`). Informe en PDF de dos páginas y `telescopium --system`.

![Un doblete 80/1200: el corte, los puntos, la longitudinal y el foco contra λ](docs/captura-sistema.png)

- **Números:** razón de **Strehl** (y la estimación de Maréchal), P-V y RMS del frente de onda, λ/D en segundos de
  arco, escala de placa de la cámara y muestreo (píxeles por λ/D, el f/ que pide Nyquist).
- **Línea de comandos** sin ventana: el informe, cualquier vista en PNG y las curvas en CSV.
- Presentación, ícono, barra de herramientas, visión nocturna (V o F12), pantalla completa (P o F11), F1 con las
  teclas y los cuatro idiomas de la familia (Preferencias → Idioma).

## Instalar

| Sistema | Cómo |
|---|---|
| **Windows** 7, 8, 8.1, 10 y 11 | el instalador, desde la [página oficial](https://sculptor-astro.net/escritorio/telescopium.html) ([más abajo](#windows-7-8-81-10-y-11)), o [compilándolo](#windows-7-8-81-10-y-11) |
| **GNU/Linux**: Slackware, Debian, Ubuntu, Fedora… | [con la suite](#con-la-suite) (`./install.sh telescopium`) o [compilando](#gnulinux) |
| **BSD**: FreeBSD (y GhostBSD), NetBSD | [con la suite](#con-la-suite) o [compilando con `gmake`](#bsd) |

### Windows 7, 8, 8.1, 10 y 11

Para Windows 7 en adelante (7, 8, 8.1, 10 y 11, de 32 o 64 bits), el instalador compilado se consigue en la
[página oficial](https://sculptor-astro.net/escritorio/telescopium.html); no se publica en este repositorio.

- **`telescopium-win7-setup.exe`**, el instalador: instala en «Archivos de programa\Sculptor Observatorium\Telescopium»,
  con un acceso en la carpeta **Sculptor Observatorium** del menú Inicio y, si se elige, en el escritorio. Trae todo lo
  que necesita (GTK 2 y las demás bibliotecas): no hay que instalar nada más. Está en español, inglés, francés y
  portugués, según el idioma de Windows.
- **`telescopium-win7-i686.zip`**, la versión portable: se descomprime en cualquier carpeta y se abre
  `bin\telescopium.exe`; no instala nada.

El código para armar los dos está en este repositorio (es parte del código fuente, como pide la GPL): ver «Para
armarlo desde Linux», más abajo. La acción `.github/workflows/windows.yml` los compila con cada cambio en main y en
cada PR solo para comprobar que no se rompen; no publica nada. La versión para Windows **está en desarrollo**.

Se desinstala desde «Agregar o quitar programas» (o «Aplicaciones», en Windows 10 y 11), con la misma regla que en
Linux: borra solo Telescopium, pregunta si se borran también tus archivos (`%LOCALAPPDATA%\telescopium`; por
omisión se conservan) y nunca toca lo que comparten todas las apps (`%LOCALAPPDATA%\sculptor-astro-soft`). Sin
preguntas: `uninstall.exe /S` conserva tus archivos y `uninstall.exe /S /PURGE` los borra; `telescopium-win7-setup.exe
/S` instala sin preguntas.

**Para armarlo desde Linux**, con MinGW-w64 y la pila de GTK 2 para Windows 7 de
[observatorium/windows](https://github.com/sculptor-astro-soft/observatorium/tree/main/windows) (ahí están los
paquetes que hacen falta):

```sh
sh ../observatorium/windows/build-deps.sh       # la pila, en observatorium (unos 8 minutos, una vez)
sh windows/make-installer.sh ../observatorium   # dist/telescopium-win7-i686.zip y dist/telescopium-win7-setup.exe
```

El instalador se arma con NSIS (`sudo apt install nsis`) a partir de `windows/installer.nsi`. `make windows
WINROOT=…` compila solo el programa y las pruebas (`build-win/`).

Para instalar varias apps de una vez está el instalador de toda la suite (se eligen cuáles), también desde el
[sitio de Sculptor Astro Soft](https://sculptor-astro.net/escritorio/suite.html).

### Con la suite

En Linux y en los BSD, Telescopium se puede instalar sola o junto con las demás apps con el instalador de
[Sculptor Observatorium](https://github.com/sculptor-astro-soft/observatorium):

```sh
git clone https://github.com/sculptor-astro-soft/observatorium.git
cd observatorium
./install.sh telescopium          # solo Telescopium; sin nombres, todas las apps
```

### Compilar desde el código

```sh
make            # el programa
make test       # las pruebas del núcleo, sin GTK
make asan       # las mismas con AddressSanitizer y UBSan
make install    # en /usr/local; PREFIX=/usr para /usr, DESTDIR para armar paquetes
```

Hace falta GTK 2.24 (con Cairo y Pango), gettext (`msgfmt`) y un compilador de C99, libpng (para los PNG de 16 bits; viene con GTK) y pthreads.
No usa la red.

Una simulación con una sola longitud de onda (ocho FFT, cuatro de ellas de 1024×1024) usa unos 30 MB y tarda unas
décimas de segundo; con luz blanca son nueve longitudes de onda, repartidas entre los núcleos (medio segundo con
dos) y unos 30 MB más por núcleo. Al mover un control se recalcula solo lo que cambió.

**Si falta algo**, `make` lo avisa antes de compilar y dice qué paquete instalar. Para comprobarlo a mano:

```sh
pkg-config --modversion gtk+-2.0      # tiene que decir 2.24.x
msgfmt --version                      # viene con gettext
```

Las pruebas (`make test`) no necesitan GTK: alcanza con un compilador de C.

#### GNU/Linux

**Slackware 15.0** (también de 32 bits): en una instalación completa está todo.

**Debian y Ubuntu:** GTK 2 sigue en los repositorios (Debian 12 y 13, Ubuntu 22.04 y 24.04).

```sh
sudo apt install build-essential pkg-config libgtk2.0-dev gettext git libpng-dev
git clone https://github.com/sculptor-astro-soft/telescopium.git
cd telescopium
make
make test
sudo make install          # o ./telescopium sin instalar
```

**Fedora:** `sudo dnf install gcc make pkgconf-pkg-config gtk2-devel gettext git libpng-devel`

#### BSD

**FreeBSD** (y GhostBSD), con GNU make:

```sh
pkg install gtk2 png pkgconf gettext-tools gmake git
git clone https://github.com/sculptor-astro-soft/telescopium.git
cd telescopium
gmake
gmake test
gmake install              # en /usr/local
```

**NetBSD**, con los paquetes de pkgsrc (`pkgin`) y GNU make. GTK y gettext quedan en `/usr/pkg`, y el
Makefile los busca ahí solo:

```sh
pkgin install gtk2+ png pkg-config gettext-tools gmake git
git clone https://github.com/sculptor-astro-soft/telescopium.git
cd telescopium
gmake
gmake test
gmake install              # en /usr/local, como root (su, sudo o doas)
```

**OpenBSD y DragonFly:** lo mismo, con GTK 2 de sus paquetes (en OpenBSD, `pkg_add gtk+2 gettext-tools gmake git`) y
`gmake`.

### Desinstalar

```sh
./uninstall.sh                                   # desde el código fuente
/usr/local/share/telescopium/uninstall.sh    # sin el código: make install deja una copia
```

Borra **solo Telescopium**: el programa, sus datos, las traducciones, la entrada del menú, el ícono y la documentación.
Después **pregunta si se borran también tus archivos de Telescopium** (`~/.local/share/telescopium`, `~/.config/telescopium`,
`~/.cache/telescopium`); por omisión se conservan. Si hace falta, pide `sudo` (o `doas`, en los BSD) solo; los archivos
que borra son los del usuario que lo llamó.

**Nunca toca lo que comparten todas las apps** (`~/.config/sculptor-astro-soft`: el idioma y el perfil del
observador). Eso se ofrece borrar solo al desinstalar la suite entera, con `observatorium/uninstall.sh`.

Busca solo dónde está instalada (si no, en `/usr/local`); para otro lugar, `--prefix`. Sin preguntas: `--purge` borra
también tus archivos y `--keep-data` los conserva; `--dry-run` muestra lo que borraría. `make uninstall` borra solo
lo instalado.

## Uso

### Línea de comandos

```
telescopium --list                                  # los instrumentos
telescopium --sim --instrument Refractor --spherical 0.25 --pv
                                                    # λ/4 P-V de esférica: Strehl 0,80 (Rayleigh)
telescopium --sim --aperture 200 --focal 1200 --type newtonian --coma 0.05 --coma-angle 30 \
            --view startest --star-defocus 6 --png startest.png
telescopium --sim --instrument C8 --astigmatism 0.06 --view wavefront --interferogram --png franjas.png
telescopium --sim --instrument C8 --mtf mtf.csv --ee energia.csv
telescopium --sim --instrument Refractor --spherical 0.07 --pdf informe.pdf --title "Mi refractor"
telescopium --sim --type achromat --aperture 102 --focal 660 --light visual --traced --view startest --png color.png
                                                    # el star test en luz blanca, con el color del doblete
telescopium --sim --instrument C8 --seeing 1.5 --exposure short --frame 3 --double 0.9,0.5,60 --view focus --png doble.png
telescopium --sim --type newtonian --aperture 200 --focal 1200 --spherical 0.12 --zone 0.1,0.75 --view ronchi --png ronchi.png
telescopium --startest extra.png intra.png --instrument Refractor --pixel 1.45 --pdf startest.pdf --save
                                                    # el star test: los números, el informe y el estudio
telescopium --seeing achernar.ser --instrument Refractor --pixel 1.45 --exp 4 --star Achernar --pdf seeing.pdf --save
                                                    # el seeing (la altura, con el lugar del perfil y la hora del SER)
telescopium --sheet --instrument Refractor --pixel 1.45 --pdf ficha.pdf
                                                    # las características del instrumento
telescopium --system --template ed-doublet --aperture 102 --focal 714 --pdf ed102.pdf
                                                    # un sistema óptico (trazado de rayos): el informe
telescopium --system --template rc --aperture 200 --focal 1600 --field 0.3 --view spots --png puntos.png
telescopium --system --template doublet --glasses K5,F4 --save doblete.json   # y después: --system doblete.json
telescopium --startest extra.ser intra.ser --pixel 2.9 --barlow 2 --channel green --png ajuste.png
telescopium --startest extra.ser intra.ser --type newtonian --star-distance 25 --pdf banco.pdf
                                                    # con una estrella artificial a 25 m
```

`telescopium --help` muestra todas las opciones.

## Datos y archivos

```
~/.config/sculptor-astro-soft/profile.json   el perfil compartido, el mismo de Android: los telescopios
                                             (nombre, abertura y focal) y el lugar por defecto
~/.config/telescopium/instruments.json       lo que solo usa Telescopium: tipo, obstrucción, araña, cámara,
                                             espejos y superficies de vidrio con su tratamiento
~/.config/telescopium/desktop.ini            preferencias, la vista y el último estudio abierto
~/.config/telescopium/vidrios.txt            los vidrios propios: «NOMBRE nd Vd» o «NOMBRE sellmeier B1 C1 B2 C2 B3 C3»
~/.local/share/telescopium/estudios/         los estudios: <id>.json, su miniatura <id>.png y, si hace falta,
                                             una carpeta <id>/ con lo que produce
```

En Windows, lo mismo va a `%LOCALAPPDATA%\telescopium` (los estudios en `estudios\`) y lo compartido a
`%LOCALAPPDATA%\sculptor-astro-soft`.

El idioma se elige una vez para todas las apps de la suite y se guarda en `~/.config/sculptor-astro-soft/`.

## Unidades

- Las aberraciones están en **ondas** de la longitud de onda de trabajo (550 nm si no se cambia). En RMS, cada término
  de Zernike con coeficiente 1 tiene RMS 1 sobre la pupila sin obstruir; en P-V, el coeficiente es el pico a valle
  del término (λ/4 P-V de esférica son 0,0745 RMS).
- El desenfoque del star test es el término clásico W₀₂₀·ρ² en ondas P-V, que es lo que se mueve el enfocador:
  Δz = 8·N²·λ·W₀₂₀ (5 ondas a f/15 en 550 nm son 4,95 mm).
- La imagen se normaliza al pico de la imagen perfecta de la misma pupila: el máximo en foco es la razón de Strehl
  (la obstrucción y la araña, que no son aberraciones, se ven en la MTF y en la energía encerrada).

## Hoja de ruta

- **Planetas simulados:** Júpiter, Saturno, Marte y la Luna sintéticos, o una imagen propia, vistos con distintas
  aberturas, aberraciones y seeing.
- **Máscaras de enfoque y colimación** (Hartmann, Bahtinov, tri-Bahtinov, Carey, Scheiner, abertura fuera de eje…)
  diseñadas para el telescopio, con el plano en PDF a escala 1:1, DXF, SVG y STL para cortar o imprimir.
- **Catálogo de marcas y modelos** de telescopios, para crear el instrumento desde ahí.
- **Star test:** el método «donut» (cada imagen por separado) y la comparación con un frente de onda de referencia.
- **Seeing:** V y τ₀ salen de un solo video cuando la cámara da bastantes cuadros por segundo (≳ 8/D: 100 fps con
  80 mm); el modo de dos exposiciones de la app Android queda afuera, porque Telescopium no maneja la cámara.

El detalle está en [`docs/DISENO.md`](docs/DISENO.md).

## Créditos

- Polinomios de Zernike normalizados según R. J. Noll, «Zernike polynomials and atmospheric turbulence», JOSA 66,
  207 (1976). Criterio de Maréchal y razón de Strehl según Born y Wolf, *Principles of Optics*, cap. 9. El star test
  como lo cuenta H. R. Suiter, *Star Testing Astronomical Telescopes* (Willmann-Bell, 1994). La idea de la
  simulación (y de la superficie, la atmósfera, las dobles y el Ronchi), de *Aberrator* 3 de Cor Berrevoets.
- Los vidrios de Schott y Ohara (catálogos Zemax de los fabricantes) y la fluorita (Malitson 1963), de la base de
  datos de refractiveindex.info (M. Polyanskiy, dominio público CC0); `tools/vidrios/generar.py` arma
  `core/glass_data.c`. Las convenciones del trazado de rayos, las de OSLO y Zemax; los ejemplos de diagramas de
  puntos, de V. Sacek, *Notes on amateur telescope optics* (telescope-optics.net).
- Las pantallas de turbulencia, por FFT con subarmónicos (Lane, Glindemann y Dainty 1992; Johansson y Gavel 1994;
  J. D. Schmidt, *Numerical simulation of optical wave propagation*, 2010); la exposición larga, con la MTF de
  Fried (1966). Las funciones de igualación del color, CIE 1931.
- FFT 2D de Photometria (por Planetographia); lector de JSON de Uranographia; perfil del observador compartido de
  Ephemerides.
- Fuentes de la presentación: Marcellus SC y EB Garamond (SIL Open Font License, ver `data/fonts`).
- Módulos comunes de la familia (iguales en todas las apps): `src/splash.*` y `src/splash_img.h` (el medallón de
  `art/splash/`, compilado con `tools/png2c.py`), `src/i18n.*` y `core/gettext.h`, `src/app_icon.*` y
  `src/app_icon_img.h` (el ícono: el dibujo del medallón sin el anillo, `art/icon/`), `src/sculptor_icons.*` (la
  barra), `core/profile.*` y `core/json.*` (el perfil compartido).
- El medallón es un refractor en corte con los rayos hasta el foco y, debajo, el disco de Airy en relieve; se dibuja
  en `uranographia/tools/splash_art.py`.

## Autor

**MSc. Santiago Roland**, astrónomo, [Sculptor Astro Soft](https://sculptor-astro.net).

Para el desarrollo de esta aplicación se utilizó la asistencia de herramientas de inteligencia artificial.

## Licencia

GNU General Public License, versión 3 o posterior (ver [`LICENSE`](LICENSE)). © 2026 Santiago Roland, Sculptor Astro Soft.
