#!/usr/bin/env python3
# Genera core/glass_data.c con los vidrios de Schott y Ohara (y la fluorita) de la base de refractiveindex.info
# (https://github.com/polyanskiy/refractiveindex.info-database, dominio público, CC0), más los vidrios clásicos dados
# por nd y Vd.  uso: generar.py RUTA/refractiveindex.info-database > core/glass_data.c
# Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
import sys, os, glob, math, yaml
base = os.path.join(sys.argv[1], 'database', 'data')
ent = []
def add(name, cat, path):
    d = yaml.safe_load(open(path))
    f = None
    for x in d.get('DATA', []):
        t = x.get('type', '')
        if t in ('formula 1', 'formula 2', 'formula 3'):
            f = x; break
    if not f: return
    kind = int(f['type'].split()[1])
    c = [float(v) for v in str(f['coefficients']).split()]
    lo, hi = [float(v) for v in str(f['wavelength_range']).split()]
    pr = d.get('PROPERTIES', {}) or {}
    ent.append((name, cat, kind, c, lo, hi))
for cat, folder in ((0, 'specs/schott/optical'), (0, 'specs/schott/obsolete'), (1, 'specs/ohara/optical')):
    for p in sorted(glob.glob(os.path.join(base, folder, '*.yml'))):
        n = os.path.basename(p)[:-4]
        if n == 'about': continue
        add(n, cat, p)
add('CaF2', 3, os.path.join(base, 'main/CaF2/nk/Malitson.yml'))

def n_of(e, lam):
    name, cat, kind, c, lo, hi = e
    l2 = lam * lam
    if kind == 1:
        s = 1 + c[0]
        for i in range(1, len(c) - 1, 2): s += c[i] * l2 / (l2 - c[i + 1] ** 2)
    elif kind == 2:
        s = 1 + c[0]
        for i in range(1, len(c) - 1, 2): s += c[i] * l2 / (l2 - c[i + 1])
    else:
        s = c[0]
        for i in range(1, len(c) - 1, 2): s += c[i] * lam ** c[i + 1]
    return math.sqrt(s)

print('/* glass_data.c — generado por tools/vidrios/generar.py: no editar a mano.\n'
      ' * Schott y Ohara (catálogos Zemax de los fabricantes) y la fluorita (Malitson 1963), de la base de\n'
      ' * refractiveindex.info (dominio público, CC0). */\n#include "glass.h"\n')
print('const TsGlass TS_GLASS_DATA[] = {')
for e in ent:
    name, cat, kind, c, lo, hi = e
    nd = n_of(e, 0.5875618); nF = n_of(e, 0.4861327); nC = n_of(e, 0.6562725)
    vd = (nd - 1) / (nF - nC)
    cc = ', '.join('%.10g' % v for v in c)
    print('    { "%s", %d, %d, %d, { %s }, %.3f, %.3f, %.6f, %.3f },' % (name, cat, kind, len(c), cc, lo, hi, nd, vd))
print('};\nconst int TS_GLASS_NDATA = (int)(sizeof TS_GLASS_DATA / sizeof *TS_GLASS_DATA);')
