# Telescopium — diseño (3-dic-2026)

App de escritorio de Sculptor Astro Soft sobre **el telescopio y la atmósfera**: evaluar el star test, simular la
óptica (como Aberrator) y medir el seeing, para **cualquier telescopio** (refractores acromáticos y apocromáticos,
newtonianos, Cassegrain, Ritchey-Chrétien, Schmidt-Cassegrain, Maksutov), con su obstrucción y su araña. Producto
«Sculptor Telescopium», paquete `sculptor-telescopium`, comando y repo `telescopium`. Hermana de escritorio de
`startest-android` y `seeing-android`; parte de la suite **Sculptor Observatorium**.

Repo: `sculptor-astro-soft/telescopium` (público). Descripción:
> Telescope optics and atmospheric seeing for amateurs and students: star test analysis, optical simulation and
> seeing measurement, for any telescope. C + GTK2, GPL v3

---

## 0. Decisiones (3-dic-2026)

- **Medallón**: un refractor en corte (doblete crown + flint, tubo con diafragmas, portaocular) con los rayos hasta
  el foco y más allá; debajo, el disco de Airy de ese foco **en relieve**, una malla oblicua con los anillos como
  crestas. **Sin texto**, como todos los medallones. Se dibuja en `uranographia/tools/splash_art.py`
  (`telescopium()`); quedan las variantes `telescopium-b` (el mismo refractor con las figuras intra, foco y extra
  calculadas) y `telescopium-c` (un Cassegrain, con la sombra del secundario y la araña).
- **Presentación** (3-dic): como en toda la familia, debajo del nombre va solo el texto descriptivo, sin frase corta en
  itálica: «Telescope optics simulation, star test, diffraction and atmospheric seeing».
- **Licencia**: GPL v3 o posterior, como la familia.
- **Unidades**: aberraciones en ondas de la longitud de onda de trabajo, como coeficientes de Zernike normalizados
  de Noll (RMS 1 por término sobre la pupila sin obstruir), con la opción de escribirlas como el P-V de cada término.
- **Orientación** (desde la versión 2 de los estudios): los ángulos, los coeficientes y el mapa del frente de onda
  como en la imagen intrafocal, con x a la derecha e y hacia arriba: la convención de los bancos interferométricos
  (DFTFringe, Zygo) y de Roddier Test. La malla de cálculo (fase exp(+2πiW), filas hacia abajo) está orientada como la
  imagen extrafocal, por eso θ = atan2(y, −x) y el mapa se dibuja girado 180°. Los estudios de la versión 1 se
  convierten al leerlos (espejo en x).
  El desenfoque del star test aparte, como W₀₂₀ (ondas P-V, lo que mueve el enfocador: Δz = 8·N²·λ·W₀₂₀).
- **Normalización**: cada imagen se divide por el pico de la imagen perfecta **de la misma pupila**; el máximo en
  foco es el Strehl de las aberraciones. Lo que hacen la obstrucción y la araña se ve en la MTF y la energía
  encerrada, contra la abertura sin obstruir.
- **Instrumentos**: el nombre, la abertura y la focal viven en el perfil compartido
  (`~/.config/sculptor-astro-soft/profile.json`, `core/profile.*`, el mismo de Ephemerides); el tipo, la obstrucción,
  la araña y la cámara, en `~/.config/telescopium/instruments.json`, por el id del equipo. Un telescopio nuevo se
  agrega al perfil. «Sacar de la lista» no lo borra del perfil (lo usan las otras apps): queda oculto en Telescopium.
- **Grillas**: pupila de 128 píxeles; en foco, FFT de 1024 (1/8 de λ/D por píxel); fuera de foco, de 512 (1/4 de
  λ/D, figuras de hasta 12 ondas). Unos 30 MB y unas décimas de segundo; al mover un control se recalcula solo lo que
  cambió (la longitud de onda no recalcula nada: todo está en ondas y en λ/D).

- **Estudios** (3-dic, pedido del usuario): cada trabajo es un *estudio* de un tipo —simulación de difracción,
  prueba de star test, medición de seeing, y otros más adelante— guardado en
  `~/.local/share/telescopium/estudios/<id>.json` (con su miniatura y una carpeta para lo que produzca). El panel
  izquierdo los agrupa por tipo; «Nuevo» ofrece los tipos; cada uno se exporta a PDF con Cairo (A4). El estudio
  guarda una copia del instrumento, así no cambia si después se edita el instrumento.
- **Star test y seeing en C** (3-dic): los análisis de `startest-android` (`startest_fit.py`) y `seeing-android`
  (`seeing_tau0.py`) se portan a C, sin Python: FFT, Levenberg–Marquardt con cotas, J0/J1/Jn de la libm. Se validan
  contra los scripts de Python con los mismos datos.
- **El star test portado** (`core/stfit.c`): el método clásico de `startest_fit.py` tal cual —preparación (fondo de
  la mediana del borde, centroide, recorte, diámetro del disco), modelo |FFT{P·e^{2πiW}}|² con la malla en potencia
  de 2, desenfoque gaussiano como `scipy.ndimage` (borde reflejado, truncado a 4σ), brillo y fondo lineales,
  regularización 0,02·a, cotas y escalas de `least_squares`, inicios de Z11 en ±0,05, Strehl en el mejor foco por
  sección áurea en ±0,6 ondas, incertidumbres con s²·(JᵀJ)⁺·4π(σ²+1) y Monte Carlo para el 68 %, los mismos avisos—.
  Lo único distinto es cómo se calcula: solo las filas con pupila y las columnas del recorte en la FFT, los mapas de
  Zernike guardados para la escala fija y las columnas del jacobiano en hasta 4 hilos. Con las imágenes de ejemplo de
  la app (en `tests/data`) da los mismos números que Python (W20 6,45/6,85, Z7 0,029, RMS 0,041, Strehl 0,937,
  residuo 0,0231) en 4 s contra 20. Los SER se apilan como `startest_stack.py`; el lector de SER (`core/ser.c`, con
  Bayer, marcas de tiempo y el `.roi.csv` de la app) es el que va a usar el seeing.
- **Cifras principales sin coma**, siempre (pedido del 3-dic): la coma de un star test casi siempre es de colimación y
  no un defecto de la óptica, y así se compara con WinRoddier. El frente de onda, la MTF y las figuras del telescopio
  medido también van sin coma; la tabla del resultado muestra igual las tres (sin coma, sin coma ni astigmatismo, con
  coma).
- **El seeing portado** (`core/seeing.c`): seeing_tau0.py 2.5 sin el modo de dos exposiciones ni el GIF. El modelo
  G-tilt se integra igual (60 000 frecuencias, 501 separaciones, J0 y J2 = 2J1/z − J0 de la libm, en hasta 4 hilos).
  Sin pasa-altos, la varianza esperada después de quitar la deriva se calcula exacta (n·c(0) − Σ qᵀCq con la base
  polinómica de cada tramo) en lugar del Monte Carlo de Python; con pasa-altos, Monte Carlo de 300 series. Los
  apilados se desplazan con Lanczos-3 (Python usa splines cúbicos) y el espectro usa segmentos de 2ⁿ. Con un video
  sintético (r₀ 7 cm, V 8 m/s, 4000 cuadros a 100 fps) da r₀ B 6,95 cm, C 6,85 cm, V 7,7 m/s, como Python; también
  igual con 15 fps (V sin determinar y el rango), con pasa-altos y con saltos y oscilación al principio. Los avisos
  quedan en el estudio en el idioma en que se analizó.
- **λ/n primero**: el RMS y el P-V se dan como λ/36, λ/5,3 (como se los nombra), con las ondas debajo o entre
  paréntesis.
- **Informes claros para la impresora**: sin fondo oscuro ni logo en el membrete; el nombre del estudio sobre una raya
  dorada, las cifras principales en tarjetas, tablas con columnas alineadas.
- **El star test y la simulación comparten las vistas:** al ajuste le corresponde un `TsAberr` (astigmatismo, coma y
  trébol con su ángulo; esférica de 3.er orden agregada para Z37), y el frente de onda, el star test, la MTF y la
  energía encerrada se dibujan con el mismo motor. La vista nueva *Ajuste* es solo de los star tests.

## 1. Hoja de ruta

- **0.1** — simulador: instrumentos, pupila, Zernike, PSF, figuras intra/extrafocal, Strehl, MTF y energía
  encerrada; presentación, i18n, ícono y barra de la familia; línea de comandos.
- **Estudios**, **star test** y **seeing** portados de las apps Android (pedido del 3-dic; antes que lo demás).
- **0.2** — cromatismo (focos por longitud de onda, mezcla en V o RGB, espectro secundario de un acromático según el
  par de vidrios, residuo de un apocromático) y turbulencia (pantallas de fase de Kolmogorov con r₀ dado, cuadros de
  exposición corta y larga); planetas y dobles simulados con ese telescopio y ese seeing: cómo se ve un planeta con distintos diámetros y
  poderes de resolución, con y sin seeing, con cromatismo, esférica, etc.; todo el paquete descriptivo de una
  óptica (MTF y demás). **Presets** de telescopios con distintas características para comparar.
- **0.3** — análisis del star test con imágenes reales: **hecho** (adelantado con los estudios). Pendiente: el método
  «donut» de la app (cada imagen por separado) y comparar con un frente de onda de referencia.
- **0.4** — seeing con videos cortos de estrella: **hecho** (adelantado con los estudios, port de seeing_tau0.py 2.5).
  Pendiente: el modo de dos exposiciones (método E, V y τ₀ con cámaras lentas), el GIF, AVI, y un registro de noches
  comparable entre instrumentos.

## 2. Código

```
core/   sin GTK, probado con make test
  optics.*    pupila, términos de Zernike y borde caído, PSF por FFT, MTF, energía encerrada, escalas
  scopes.*    los instrumentos: perfil compartido + instruments.json
  studies.*   los estudios (JSON), con el star test y sus imágenes ajustadas (<id>/ajuste.bin)
  image.*     imagen de un canal; PNG de 8/16 bits (libpng) y FITS
  ser.*       videos SER;  ststack.*  apilado del star test
  stfit.*     el ajuste del star test (de startest_fit.py)
  seeing.*    la medición del seeing (de seeing_tau0.py): seguimiento, deriva, modelo G-tilt, métodos A–D
  fft.*       FFT 2D de Photometria;  json.* de Uranographia;  profile.* de Ephemerides
src/
  sim.*       una simulación completa, con lo calculado la vez anterior para no repetirlo
  draw.*      las seis vistas con Cairo y Pango (las usan la ventana, --png y los PDF)
  report.*    los informes en PDF;  studies_ui.c  la lista de estudios
  startest_ui.c, seeing_ui.c  los paneles del star test y del seeing, con el análisis en otro hilo
  imgload.*   abrir imágenes, SER y carpetas de cuadros;  sttext.*  textos compartidos (avisos, renglones, fechas)
  app.c       la ventana;  dialogs.c  el instrumento, preferencias, teclas, acerca de
  cli.*       --sim, --startest, --seeing, --list
  tp_icons.*  los íconos de la barra
  splash.*, i18n.*, app_icon.*, sculptor_icons.*   módulos comunes de la familia
```

## 3. Pruebas (`make test`)

Cada término de Zernike tiene RMS 1 y media 0; los P-V de esférica (1,5·√5), desenfoque, astigmatismo y coma; el
telescopio perfecto da Strehl 1, el primer anillo oscuro a 1,22 λ/D, 83,8 % de la energía dentro del disco de Airy
y la MTF de la abertura circular; λ/4 P-V de esférica o de desenfoque da Strehl 0,80; para aberraciones chicas el
Strehl coincide con Maréchal; la figura desenfocada tiene radio 4·W₀₂₀ λ/D; sin aberraciones intra y extra son
iguales y con esférica no; el área de una pupila con obstrucción y araña; las escalas (λ/D, enfocador, escala de
placa, Nyquist); el perfil compartido y los instrumentos (tipo por el nombre, guardar, volver a leer, sacar); los
estudios (guardar, leer, borrar). El star test con las imágenes de ejemplo contra los números de Python, sus
aberraciones como `TsAberr` (el mismo RMS en la pupila), guardar y leer el resultado y las imágenes; un SER
sintético (cabecera, marcas de tiempo, un cuadro sin estrella) apilado y centrado. `make asan` corre el ajuste corto.
