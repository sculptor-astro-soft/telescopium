# Banco de pruebas del star test de Telescopium con el generador y el análisis de Roddier Test 2.14
# (F. G. M. Mauri, GPL-2.0-or-later, https://zenodo.org/records/24588505). Ese programa no viene acá: se baja aparte
# y se indica su carpeta RoddierApp con RODDIER_APP. Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
# solo_telescopium.py BINARIO CLAVE: vuelve a correr Telescopium en todos los casos del banco y guarda el resultado bajo CLAVE
import sys, os, json, re, subprocess, glob, time
from concurrent.futures import ThreadPoolExecutor
binp, key = sys.argv[1], sys.argv[2]
def one(f):
    d=os.path.dirname(f); r=json.load(open(f))
    D,F=[float(x) for x in re.findall(r'(\d+)/(\d+)', r['tel'])[0]]
    eps={'Mak':0.30,'SCT':0.34,'New':0.22}.get(r['tel'][:3],0.0)
    t0=time.time()
    o=subprocess.run([binp,'--startest',f'{d}/extra.fits',f'{d}/intra.fits','--aperture',str(D),'--focal',str(F),'--obstruction',str(eps),
                      '--pixel',str(r['pix']),'--lambda','550'],capture_output=True,text=True,env=dict(os.environ)).stdout
    z={int(m.group(1)):float(m.group(2)) for m in re.finditer(r'Z(\d+)\s+([+-]\d+\.\d+) ±',o)}
    def grab(l):
        m=re.search(l+r':\s+Strehl ([\d.]+)\s+RMS ([\d.]+)',o); return (float(m.group(1)),float(m.group(2))) if m else (None,None)
    sc,rc=grab('Con coma'); sn,rn=grab('Sin coma')
    return f, dict(s=time.time()-t0, z=z, strehl=sc, rms=rc, strehl_nc=sn, rms_nc=rn, warnings=[l for l in o.splitlines() if l.startswith('Aviso')])
files=sorted(glob.glob(os.path.join(os.environ.get('BANCO', 'banco'), '*/result.json')))
with ThreadPoolExecutor(2) as ex:
    for f,res in ex.map(one, files):
        r=json.load(open(f)); r[key]=res; json.dump(r,open(f,'w'),indent=1)
print(len(files))
