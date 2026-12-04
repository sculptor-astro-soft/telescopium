# Banco de pruebas con Roddier Test

Compara `telescopium --startest` con la verdad (y con Roddier Test 2.14) en imágenes sintéticas del generador
independiente de Roddier Test. Resultados y conclusiones: `docs/validacion-roddier.md`.

Necesita Roddier Test 2.14 (https://zenodo.org/records/24588505, GPL-2.0-or-later) descomprimido aparte y
`numpy scipy astropy` (no hace falta su ventana).

```
export RODDIER_APP=/ruta/Roddier_Test_2.14/RoddierApp BANCO=/tmp/banco TELESCOPIUM=./telescopium
python3 tools/banco-roddier/banco.py 0 10 0            # telescopio 0 (80/1200 f/15), 10 ondas, semilla 0
python3 tools/banco-roddier/banco.py 3 10 0 50 3       # Maksutov, r0 = 5 cm, aberraciones triplicadas
python3 tools/banco-roddier/solo_telescopium.py ./telescopium despues   # otra versión sobre los mismos casos
python3 tools/banco-roddier/resumen.py telescopium despues              # tabla en Markdown
```

Los telescopios (0–5) están en `banco.py`. Cada caso queda en `$BANCO/<caso>/` (las pilas en FITS, la salida de
Telescopium y `result.json`). Telescopium usa la orientación de Roddier Test (como la imagen
intrafocal, y hacia arriba). Las versiones anteriores daban el espejo en x (Z5, Z8 y Z10 con el signo cambiado):
para compararlas, `ESPEJO=1 resumen.py …`.
