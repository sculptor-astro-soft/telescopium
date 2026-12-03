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

## 1. Hoja de ruta

- **0.1** — simulador: instrumentos, pupila, Zernike, PSF, figuras intra/extrafocal, Strehl, MTF y energía
  encerrada; presentación, i18n, ícono y barra de la familia; línea de comandos.
- **Estudios**, **star test** y **seeing** portados de las apps Android (pedido del 3-dic; antes que lo demás).
- **0.2** — cromatismo (focos por longitud de onda, mezcla en V o RGB, espectro secundario de un acromático según el
  par de vidrios, residuo de un apocromático) y turbulencia (pantallas de fase de Kolmogorov con r₀ dado, cuadros de
  exposición corta y larga); planetas y dobles simulados con ese telescopio y ese seeing: cómo se ve un planeta con distintos diámetros y
  poderes de resolución, con y sin seeing, con cromatismo, esférica, etc.; todo el paquete descriptivo de una
  óptica (MTF y demás). **Presets** de telescopios con distintas características para comparar.
- **0.3** — análisis del star test con imágenes reales: imágenes o videos intra/extrafocales, promedio de cuadros,
  perfil radial, comparación lado a lado con las figuras simuladas, ajuste de Zernike (al menos esférica, coma y
  astigmatismo), P-V, RMS y Strehl. FITS de Photometria.
- **0.4** — seeing con videos cortos de estrella en foco: FWHM por cuadro y movimiento del centroide, r₀ y seeing en
  segundos de arco corregido por la PSF propia del telescopio; registro con fecha, sitio, altura de la estrella e
  instrumento, comparable entre noches e instrumentos. Lector de SER/AVI de Planetographia.

## 2. Código

```
core/   sin GTK, probado con make test
  optics.*    pupila, términos de Zernike y borde caído, PSF por FFT, MTF, energía encerrada, escalas
  scopes.*    los instrumentos: perfil compartido + instruments.json
  fft.*       FFT 2D de Photometria;  json.* de Uranographia;  profile.* de Ephemerides
src/
  sim.*       una simulación completa, con lo calculado la vez anterior para no repetirlo
  draw.*      las cinco vistas con Cairo y Pango (las usan la ventana y --png)
  app.c       la ventana;  dialogs.c  el instrumento, preferencias, teclas, acerca de
  cli.*       --sim, --list
  tp_icons.*  los íconos de la barra
  splash.*, i18n.*, app_icon.*, sculptor_icons.*   módulos comunes de la familia
```

## 3. Pruebas (`make test`)

Cada término de Zernike tiene RMS 1 y media 0; los P-V de esférica (1,5·√5), desenfoque, astigmatismo y coma; el
telescopio perfecto da Strehl 1, el primer anillo oscuro a 1,22 λ/D, 83,8 % de la energía dentro del disco de Airy
y la MTF de la abertura circular; λ/4 P-V de esférica o de desenfoque da Strehl 0,80; para aberraciones chicas el
Strehl coincide con Maréchal; la figura desenfocada tiene radio 4·W₀₂₀ λ/D; sin aberraciones intra y extra son
iguales y con esférica no; el área de una pupila con obstrucción y araña; las escalas (λ/D, enfocador, escala de
placa, Nyquist); el perfil compartido y los instrumentos (tipo por el nombre, guardar, volver a leer, sacar).
