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
- **El seeing portado** (`core/seeing.c`): seeing_tau0.py 2.5 sin el modo de dos exposiciones (afuera a propósito) ni
  el GIF. El modelo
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
- **La ficha del instrumento** (`core/sheet.c`, pedido del 3-dic): todo lo que se puede calcular de un telescopio, en
  una ventana que muestra la misma página A4 del PDF (una sola, pedido del usuario: los supuestos van a la Ayuda de
  la ventana). Cada instrumento guarda sus **espejos** con la reflectividad y sus **superficies de vidrio** con la
  transmisión; el tratamiento se elige de una lista (vidrio: sin tratar 95,5 %, tratada 97,5 %, totalmente tratada
  98,5 %, multicapa 99 %, totalmente multicapa 99,5 %, alta transmisión 99,8 % como el del Kasai Jscope 80L;
  espejos: aluminio 89 %, mejorado 94 %, plata 97 %, dieléctrico 99 %) o se pone a mano, y el nombre se busca por el
  valor (no se guarda aparte). El tipo propone 0 espejos y 4 superficies en un doblete, 2 espejos en un newtoniano,
  2 + 2 en un SCT o un Maksutov. El diagonal (dieléctrico 99 %, aluminio mejorado 94 %, aluminio 89 %, prisma
  96 %) y el tipo de cámara (réflex 35 %/3 e⁻, CMOS color 50 %/2 e⁻, monocromo 75 %/1,5 e⁻) son del observador.
  **Color de los acromáticos**: el índice CA = (f/#)/D(pulgadas) se califica de 0 a 4 por el criterio más exigente
  que cumple (PSF policromática 2,72, Sidgwick 3,0, Rutten y van Venrooij 3,15, Conrady 4,65; un 80 mm f/15 cumple
  Conrady). **Aumentos**: máximo habitual 2 por mm, para dobles cerradas 3 por mm y extremo 4 por mm (pedido del
  usuario: los observadores de dobles los exigen más que la regla de 0,5 mm). La tarjeta de la cámara es a 30 s. Fórmulas: Rayleigh 1,22 λ/D, Dawes 116/D, Sparrow 0,947 λ/D; la figura de Airy y la MTF con
  obstrucción, analíticas; la luz con el área libre (obstrucción y araña) por la transmisión; magnitud límite visual
  = m₀ + 5 log(D/pupila) + 2,5 log(área libre · T) (+1 el ojo entrenado), sin aumento óptimo ni color del cielo;
  la cámara, con 1000 fotones/s/cm²/Å de una estrella de V = 0 en 1500 Å, la estrella medida en 0,68 FWHM del perfil
  con seeing y el cielo y el ruido de lectura en esa área; detalle mínimo = Dawes por la distancia (la Luna, también
  con el seeing). El índice CA (N sobre la abertura en pulgadas) y el campo sin coma (N³/90 mm) son reglas prácticas
  y se muestran solo en los acromáticos y los newtonianos. Lo que el observador cambia (cielo, pupila, cámara,
  exposiciones) queda en `[sheet]` de desktop.ini.

- **Sistemas ópticos con trazado de rayos** (pedido del 4-dic): tipo de estudio nuevo «Sistema óptico».
  - Trazado secuencial (`core/raytrace.c`) con superficies cónicas y asféricas (r⁴ … r¹⁰), lentes y espejos, con las
    convenciones de OSLO y Zemax; objeto en el infinito y pupila de entrada en la primera superficie. La intersección
    se busca por Newton; la refracción y la reflexión, en forma vectorial.
  - El frente de onda: el camino óptico hasta la esfera de referencia centrada en el rayo principal sobre el plano
    imagen y que pasa por la pupila de salida; ajuste de mínimos cuadrados con Noll 1 … 37 (con obstrucción); el
    Strehl es |⟨e^{2πiW}⟩|². W > 0 es adelantado: la esférica de un espejo esférico sale positiva (subcorregida),
    como en el star test.
  - El mejor foco maximiza el Strehl ponderado por color (los pesos del ojo: e 1, F 0,14, C 0,06, g 0,02), con un
    recorrido más los focos paraxiales de cada color y sección áurea.
  - Plantillas que se resuelven con mínimos cuadrados amortiguados (`rt_optimize`): el doblete (focal, Z11 = 0 y F = C;
    con aire, además coma = 0), el Cassegrain (K2 para Z11 = 0), el Dall-Kirkham (K1), el Ritchey-Chrétien (K1 y K2
    para esférica y coma nulas), el Maksutov-Gregory (R1, R2 = mancha, primario: focal, Z11 y color) y los correctores
    Schmidt (a4 y a6 para Z11 = Z22 = 0, con la zona neutra en 0,866: c = −2,25 a4 R²).
  - Comprobado contra el libro (pruebas): la esférica de un espejo esférico (W040 = y⁴/4R³), la coma de un paraboloide
    (W131 = θy³/4f²) y la del Cassegrain clásico (la misma), el RC sin coma, la focal de una lente gruesa, el a4 de
    un corrector Schmidt (1/(4(n − 1)R³)), un doblete N-BK7/F2 con espectro secundario de F/1800.
  - Vidrios: Schott y Ohara de refractiveindex.info (CC0) compilados en `core/glass_data.c` (566), la fluorita, diez
    clásicos con plomo por nd y Vd (dispersión de un vidrio normal: la forma de N-BK7 y F2 interpolada por Vd) y los
    del usuario en `~/.config/telescopium/vidrios.txt`.

- **El simulador como Aberrator** (pedido del 4-dic, segundo PR):
  - Errores de la superficie en `TsAberr` (además de Zernike), en ondas del frente de onda y sin pistón ni
    inclinación: **zona** gaussiana (alto P-V, radio, medio ancho), **rugosidad** (ruido blanco suavizado con una
    gaussiana de tamaño dado, normalizado al RMS pedido; semilla), **corrientes del tubo** (exp(−((1 − ρcos(θ − φ))/0,32)²)).
  - **La luz** (`core/chroma.c`): una λ, o nueve de 420 a 660 nm cada 30 con CIE 1931 (brillo ȳ, color XYZ → sRGB
    lineal) o tres gaussianas de cámara (465/35, 535/40, 610/40 nm). Por cada λ: el frente de onda en ondas de esa λ
    (las aberraciones son un camino fijo: × λ0/λ), la PSF, el remuestreo a la escala angular de λ0 (× (λ0/λ)² para
    conservar la energía) y la suma con los pesos. Todo normalizado al pico de la imagen perfecta con la misma luz:
    el Strehl es el policromático. Las longitudes de onda se reparten entre los núcleos (hasta 4 hilos); con dos
    núcleos, ~0,5 s por cambio.
  - **El objetivo trazado**: la plantilla del tipo (acromático → doblete, apo → doblete ED, newtoniano, Cassegrain,
    RC, SCT, Maksutov) armada para la abertura y la focal con `rt_template`, el plano imagen en el mejor foco para
    esa luz, y en cada λ Z4, Z11, Z22 y Z37. Se guarda mientras no cambien el telescopio, los vidrios o la luz (armar
    un ED tarda unos segundos).
  - **La atmósfera** (`core/turb.c`): r0 = 0,98·λ/seeing a 500 nm, ∝ λ^(6/5). Un cuadro: pantalla FFT de 4D con tres
    niveles de subarmónicos; el espectro de las celdas cerca del origen se promedia sobre la celda (y en los
    subarmónicos, la media entre el centro y la celda) porque el valor del centro deja la pantalla un 10–15 % más
    suave; así la función de estructura queda a ±4 % de 6,88 (r/r0)^(5/3) de 2 píxeles a D (prueba). Sin inclinación
    (el cuadro centrado). Exposición larga: la OTF × exp(−3,44 (λf/r0)^(5/3)); recentrada, × (1 − (λf/D)^(1/3)) en el
    exponente (Fried). La FWHM de 1 m con 1″ da 1,0″ (prueba).
  - **Dobles**: la misma imagen corrida (isoplanática), centrado el par; la caída entre picos por la línea que las
    une: 27 % en el límite de Rayleigh, 3 % en Dawes, 0 en Sparrow.
  - **Ronchi y Foucault** (vista 7): rayos geométricos con las pendientes del frente de onda (el de la λ de trabajo,
    con el diseño): x = −x̂·δ/(2N) − 2Nλ ∂W/∂x̂; la red pasa o no según la línea, la cuchilla en el foco deja pasar
    Φ(x/σ) con σ = 0,42 λN. δ se elige para ver N líneas sobre la pupila.
  - Las condiciones (`TsCond`) se guardan en el estudio (`simulation.conditions`, `simulation.surface`) y en
    desktop.ini; `--sim` tiene `--zone`, `--roughness`, `--tube`, `--light`, `--traced`, `--glasses`, `--seeing`,
    `--exposure`, `--frame`, `--double`, `--ronchi` y `--view ronchi`. El primer comando de la línea manda: `--sim
    --seeing 1.5` es la turbulencia simulada, no la medición.

## 1. Hoja de ruta

- **0.1** — simulador: instrumentos, pupila, Zernike, PSF, figuras intra/extrafocal, Strehl, MTF y energía
  encerrada; presentación, i18n, ícono y barra de la familia; línea de comandos.
- **Estudios**, **star test** y **seeing** portados de las apps Android (pedido del 3-dic; antes que lo demás).
- **Características del instrumento**: **hecho** (la ficha). Siguen: un **catálogo de marcas y modelos** (abertura,
  focal, sistema óptico, obstrucción, espejos y vidrios) para crear el instrumento desde ahí, y el **detalle
  planetario esperado**: Júpiter y Saturno sintéticos vistos con la figura de difracción del instrumento y con seeing.
- **0.2** — **hecho el 4-dic**: cromatismo, turbulencia, dobles, superficie y Ronchi (arriba). Falta: los planetas.
  El pedido original: cromatismo (focos por longitud de onda, mezcla en V o RGB, espectro secundario de un acromático según el
  par de vidrios, residuo de un apocromático) y turbulencia (pantallas de fase de Kolmogorov con r₀ dado, cuadros de
  exposición corta y larga); planetas y dobles simulados con ese telescopio y ese seeing: cómo se ve un planeta con distintos diámetros y
  poderes de resolución, con y sin seeing, con cromatismo, esférica, etc.; todo el paquete descriptivo de una
  óptica (MTF y demás). **Presets** de telescopios con distintas características para comparar.
- **0.3** — análisis del star test con imágenes reales: **hecho** (adelantado con los estudios). Pendiente: el método
  «donut» de la app (cada imagen por separado) y comparar con un frente de onda de referencia.
- **0.4** — seeing con videos cortos de estrella: **hecho** (adelantado con los estudios, port de seeing_tau0.py 2.5).
  **El modo de dos exposiciones (método E) queda afuera** (3-dic, con el usuario): Telescopium no maneja la cámara, y
  con una cámara rápida (≳ 8/D fps) V y τ₀ ya salen del método C con un solo video. Pendiente: el GIF, AVI y un
  registro de noches comparable entre instrumentos.

## 2. Código

```
core/   sin GTK, probado con make test
  optics.*    pupila, términos de Zernike y borde caído, PSF por FFT, MTF, energía encerrada, escalas
  scopes.*    los instrumentos: perfil compartido + instruments.json
  studies.*   los estudios (JSON), con el star test y sus imágenes ajustadas (<id>/ajuste.bin)
  image.*     imagen de un canal; PNG de 8/16 bits (libpng) y FITS
  ser.*       videos SER;  ststack.*  apilado del star test
  stfit.*     el ajuste del star test (de startest_fit.py)
  sheet.*     las características del instrumento (resolución, luz, magnitudes límite, aumentos, muestreo)
  turb.*      la turbulencia simulada: pantallas de Kolmogorov y la MTF atmosférica
  chroma.*    la luz blanca (ojo y cámara) y el objetivo trazado por color
  raytrace.*  el trazado de rayos: superficies, foco, puntos, longitudinal, abanicos, frente de onda, optimización
  rttemplates.c  las plantillas resueltas;  rtio.*  los sistemas en JSON;  rtplot.*  lo que se dibuja de un sistema
  glass.*     el catálogo de vidrios (glass_data.c lo genera tools/vidrios/generar.py)
  seeing.*    la medición del seeing (de seeing_tau0.py): seguimiento, deriva, modelo G-tilt, métodos A–D
  fft.*       FFT 2D de Photometria;  json.* de Uranographia;  profile.* de Ephemerides
src/
  sim.*       una simulación completa, con lo calculado la vez anterior para no repetirlo
  draw.*      las siete vistas (con Ronchi y Foucault) con Cairo y Pango (las usan la ventana, --png y los PDF)
  report.*    los informes en PDF y la ficha del instrumento;  studies_ui.c  la lista de estudios
  sheet_ui.c  la ventana de las características del instrumento
  startest_ui.c, seeing_ui.c  los paneles del star test y del seeing, con el análisis en otro hilo
  imgload.*   abrir imágenes, SER y carpetas de cuadros;  sttext.*  textos compartidos (avisos, renglones, fechas)
  app.c       la ventana;  dialogs.c  el instrumento, preferencias, teclas, acerca de
  cli.*       --sim, --startest, --seeing, --sheet, --system, --list
  system_ui.c el panel de los sistemas ópticos, la tabla de superficies y el catálogo de vidrios
  simextra_ui.c  superficie y tubo, luz y objetivo, atmósfera, objeto y Ronchi en el panel del simulador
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
