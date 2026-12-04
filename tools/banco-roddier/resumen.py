# Banco de pruebas del star test de Telescopium con el generador y el análisis de Roddier Test 2.14
# (F. G. M. Mauri, GPL-2.0-or-later, https://zenodo.org/records/24588505). Ese programa no viene acá: se baja aparte
# y se indica su carpeta RoddierApp con RODDIER_APP. Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
# Resumen en Markdown: resumen.py [CLAVE_ANTES CLAVE_DESPUÉS] (por defecto antes y despues)
import os, sys
import json, glob, math, statistics as st
W=550.0
TER=[5,6,7,8,9,10,11,22]
# Desde la versión 2 de los estudios Telescopium usa la orientación de Roddier Test. Las versiones anteriores daban el
# espejo en x (Z5, Z8, Z10 con el signo cambiado): ESPEJO=1 para compararlas.
SIGN={5:-1,6:1,7:1,8:-1,9:1,10:-1,11:1,22:1} if os.environ.get('ESPEJO', '0') == '1' else {j: 1 for j in (5,6,7,8,9,10,11,22)}
def err(z,t,sign):
    d=[((z.get(str(j), z.get(j)) or 0)*(SIGN[j] if sign else 1)-t[str(j)])*W for j in TER]
    return math.sqrt(sum(x*x for x in d)/len(d))
KA, KD = (sys.argv[1], sys.argv[2]) if len(sys.argv) > 2 else ('antes', 'despues')
rows=[json.load(open(f)) for f in sorted(glob.glob(os.path.join(os.environ.get('BANCO', 'banco'), '*/result.json')))]
print("| Telescopio | ondas | r0 | ×aberr | RMS real | Mauri | antes | después | Strehl real | Mauri | antes | después | error Zernike Mauri / antes / después (nm) |")
print("|---|---|---|---|---|---|---|---|---|---|---|---|---|")
agg={}
for r in sorted(rows,key=lambda r:(r['tel'],r['wd'],r['r0'],r['scale'],r['seed'])):
    t=r['truth']; m=r['mauri']; a=r.get(KA,{}); d=r.get(KD,{})
    eM=err(m['z'],t['z'],False); eA=err(a['z'],t['z'],True) if a.get('z') else float('nan'); eD=err(d['z'],t['z'],True) if d.get('z') else float('nan')
    f=lambda x: f"{x*W:.1f}" if x is not None else "—"
    g=lambda x: f"{x:.3f}" if x is not None else "—"
    print(f"| {r['tel']} | {r['wd']:g} | {r['r0']/10:g} cm | {r['scale']:g} | {t['rms']*W:.1f} | {f(m['rms'])} | {f(a.get('rms'))} | {f(d.get('rms'))} | {t['strehl']:.3f} | {g(m['strehl'])} | {g(a.get('strehl'))} | {g(d.get('strehl'))} | {eM:.1f} / {eA:.1f} / {eD:.1f} |")
    k='≤12' if r['wd']<=12 else str(int(r['wd']))
    agg.setdefault(k,[]).append((eM,eA,eD,abs(m['rms']-t['rms'])*W,abs((a.get('rms') or 9)-t['rms'])*W,abs((d.get('rms') or 9)-t['rms'])*W,
                                 abs(m['strehl']-t['strehl']),abs((a.get('strehl') or 0)-t['strehl']),abs((d.get('strehl') or 0)-t['strehl'])))
print()
for k,v in agg.items():
    md=lambda i: st.median([x[i] for x in v]); mx=lambda i: max(x[i] for x in v)
    print(f"{k} ondas ({len(v)} casos): error Zernike mediana M {md(0):.1f} A {md(1):.1f} D {md(2):.1f} nm; máx M {mx(0):.1f} A {mx(1):.1f} D {mx(2):.1f};"
          f" |ΔRMS| mediana M {md(3):.1f} A {md(4):.1f} D {md(5):.1f} nm, máx M {mx(3):.1f} A {mx(4):.1f} D {mx(5):.1f};"
          f" |ΔStrehl| mediana M {md(6):.3f} A {md(7):.3f} D {md(8):.3f}, máx M {mx(6):.3f} A {mx(7):.3f} D {mx(8):.3f}")
