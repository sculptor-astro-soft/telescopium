# El star test contra Roddier Test 2.14

Diciembre de 2026. Comparación del ajuste del star test de Telescopium con
**Roddier Test 2.14** de Francesco G. M. Mauri (GPL-2.0-or-later,
[Zenodo 24588505](https://zenodo.org/records/24588505)), que hace el test de Roddier (sensado de curvatura con un
lazo cerrado y un modelo de difracción) y trae un banco de pruebas con un generador de imágenes **independiente** de
su análisis: desenfoque con el camino óptico exacto, 6 longitudes de onda en 100 nm de banda, seeing con perfil de
Kolmogorov, turbulencia residual con las varianzas de Noll, integración en el píxel, ruido de fotones, 4 % de
diferencia entre el desenfoque intra y el extra y estrellas descentradas. Las aberraciones verdaderas son las
típicas de cada óptica: esférica, astigmatismo, coma, trébol, **astigmatismo secundario (Z12, Z13)** y esférica
secundaria; en los espejos, además, una zona y un borde caído.

Los scripts están en `tools/banco-roddier/` (Roddier Test se baja aparte).

## Los casos

57 casos: refractores 80/1200 f/15, 102/1500 f/15 y 80/480 f/6, Maksutov 127/1500 (obstrucción 0,30),
SCT 203/2032 (0,34) y Newton 200/1200 (0,22); desenfoques de 6, 10, 20 y 28 ondas; tres juegos de aberraciones
(Strehl 0,87 a 0,98), seeing r0 = 10 cm (y 5 cm, y sin seeing), y aberraciones triplicadas (Strehl 0,80).
Cada caso se analiza con Roddier Test y con `telescopium --startest`, antes y después del cambio de esta rama.

## Resultados

Error de los coeficientes: RMS de la diferencia con la verdad en Z5–Z11 y Z22, en nm a 550 nm.

| Desenfoque | Casos | Error Zernike (mediana / máx.) | \|ΔRMS\| (mediana / máx.) | \|ΔStrehl\| (mediana / máx.) |
|---|---|---|---|---|
| 6 y 10 ondas, Roddier Test | 45 | 0,4 / 2,1 nm | 0,3 / 3,0 nm | 0,001 / 0,024 |
| 6 y 10 ondas, Telescopium **antes** | 45 | 5,2 / 9,9 nm | 5,6 / 16,8 nm | 0,023 / 0,144 |
| 6 y 10 ondas, Telescopium **después** | 45 | **0,4 / 3,2 nm** | **0,4 / 5,4 nm** | **0,002 / 0,022** |
| 20 ondas, Roddier Test | 6 | 0,3 / 0,7 nm | 0,3 / 1,1 nm | 0,001 / 0,004 |
| 20 ondas, Telescopium después | 6 | 0,6 / 9,5 nm | 0,5 / 23 nm | 0,002 / 0,135 |
| 28 ondas, Roddier Test | 6 | 0,3 / 0,4 nm | 0,3 / 0,7 nm | 0,001 / 0,002 |
| 28 ondas, Telescopium después | 6 | 11 / 91 nm | 34 / 209 nm | 0,24 / 0,83 |

Por término, en 6 y 10 ondas (mediana del error absoluto, nm): la coma, el trébol, la esférica y la esférica
secundaria ya salían bien antes (0,1–0,3 nm, como Roddier Test). **El astigmatismo no**: 9 a 11 nm de mediana y
hasta 27 nm. Después: 0,5–0,6 nm.

### La causa

El ajuste (el mismo de startest-android) tenía Z5–Z11, Z22 y Z37. Sin el **astigmatismo secundario** en el
modelo, el ajuste lo pasa al primario **amplificado unas 2,8 veces**: 5,5 nm de Z12 solo, sin nada más, salen como
15,5 nm de Z6 (y Z13 como Z5). Con el astigmatismo secundario típico de un buen telescopio (2–5 nm), el astigmatismo
y el Strehl quedaban mal aunque todo lo demás estuviera bien. El seeing no tiene que ver: el mismo error aparece
sin turbulencia.

**El cambio:** el ajuste suma Z12–Z17 (astigmatismo secundario, cuadrifolio, coma secundaria). Cuesta un 25 % más
de tiempo. En las imágenes de ejemplo del 80/1200 (las de las pruebas) el astigmatismo pasa de 21 a 25 nm a
45°/0°, la coma de 29 a 25 nm y el Strehl sin coma de 0,969 a 0,956, con un residuo menor (0,0231 → 0,0216).
**startest-android tiene el mismo problema** y conviene llevarle el mismo cambio.

### Lo que queda

- **Desenfoque grande.** Telescopium está hecho para 1–12 ondas (lo avisa). A 20 ondas anda salvo con
  obstrucción grande; a 28 ondas falla (la malla del modelo no alcanza). Roddier Test recomienda 28 ondas y anda
  de 8 a 40.
- **Los datos reales de Roddier Test** (refractor 120/660 f/5,5 con estrella artificial a 16 m, píxel 7,5 µm,
  41 ondas) quedan fuera del rango de Telescopium: muestreo λN/píxel 0,4 y desenfoque grande. Roddier Test da lo que
  dice su documentación: RMS 77,7 ± 2,6 nm, coma 50, astigmatismo 42, esférica −27 y secundaria +25 nm.
- **La estrella artificial a distancia finita** no está en Telescopium (Roddier Test corrige la focal y, en espejos,
  la esférica que agrega).
- **Orientación.** Hasta la versión 1 de los estudios los coeficientes de Telescopium eran el espejo en x de los de
  Roddier Test (Z5, Z8 y Z10 con el signo cambiado). Desde la versión 2 Telescopium usa la convención de Roddier
  Test y de los bancos interferométricos (DFTFringe, Zygo): **como la imagen intrafocal, con y hacia arriba**, con el
  mapa del frente de onda orientado igual. Con esa convención los 57 casos dan los mismos errores sin cambiar ningún
  signo (mediana 0,4 nm a 6–10 ondas); los estudios viejos se convierten al leerlos.
- **Tiempo:** con dos procesos a la vez, unos 4 s por caso Roddier Test y 14 s Telescopium a 6–10 ondas.
- **Una advertencia sobre el banco:** el generador es independiente en la física, pero lo escribió el mismo autor
  que el análisis de Roddier Test, así que su ventaja en estos casos puede ser algo optimista. Para Telescopium el
  generador sí es totalmente ajeno.
