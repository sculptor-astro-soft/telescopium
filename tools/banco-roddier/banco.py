# Banco de pruebas del star test de Telescopium con el generador y el análisis de Roddier Test 2.14
# (F. G. M. Mauri, GPL-2.0-or-later, https://zenodo.org/records/24588505). Ese programa no viene acá: se baja aparte
# y se indica su carpeta RoddierApp con RODDIER_APP. Copyright (C) 2026 Sculptor Astro Soft. GPL v3 o posterior.
# Casos sintéticos del generador independiente (testbench/generate.py), analizados con Roddier Test (analyze_pair)
# y con telescopium --startest.
# uso: RODDIER_APP=… banco.py TEL_INDEX WAVES SEED [r0_mm] [scale]
import sys, os, json, re, subprocess, time, math
APP=os.environ['RODDIER_APP']
OUT=os.environ.get('BANCO', 'banco')
TS=os.environ.get('TELESCOPIUM', './telescopium')
sys.path.insert(0, APP); sys.path.insert(0, APP+'/testbench')
import numpy as np
from astropy.io import fits
import roddier_core as core
import generate as gen
TELS = {
 0: ('Refractor 80/1200 f/15', 80, 1200, 0.0, 2.9, 1, 'refr'),
 1: ('Achromat 102/1500 f/15', 102, 1500, 0.0, 3.75, 1, 'refr'),
 2: ('Refractor 80/480 f/6', 80, 480, 0.0, 2.9, 1, 'refr'),
 3: ('Maksutov 127/1500 f/11.8', 127, 1500, 0.30, 2.9, 1, 'mak'),
 4: ('SCT 203/2032 f/10', 203, 2032, 0.34, 2.9, 1, 'sct'),
 5: ('Newton 200/1200 f/6', 200, 1200, 0.22, 2.9, 1, 'newton'),
}
TERMS=[5,6,7,8,9,10,11,22]
ti, wd, seed = int(sys.argv[1]), float(sys.argv[2]), int(sys.argv[3])
r0 = float(sys.argv[4]) if len(sys.argv)>4 else 100.0
scale = float(sys.argv[5]) if len(sys.argv)>5 else 1.0
tel = TELS[ti]
tag = f'{ti}_{wd:g}_{seed}_{r0:g}_{scale:g}'
d = os.path.join(OUT, tag); os.makedirs(d, exist_ok=True)
cp = d+'/case.npy'
t0=time.time()
if os.path.exists(cp): case=np.load(cp,allow_pickle=True).item()
else:
    case=gen.generate_case(tel, wd, seed, r0_mm=r0, scale=scale, binning=1, max_px=10**6); np.save(cp,case,allow_pickle=True)
tg=time.time()-t0
# la verdad, en la grilla del análisis de Mauri
p=dict(core.DEFAULT_PARAMS, D_mm=case['D'], F_mm=case['F'], pixel_um=case['pix_eff'], pix_um=case['pix_eff'],
       lam_nm=case['lam_nm'], band_nm=case['band'], eps=case['eps'])
t0=time.time()
try:
    r=core.analyze_pair(case['intra']['stack'], case['extra_img']['stack'], p, log=lambda *a:None,
                        blocks=(case['intra']['blocks'], case['extra_img']['blocks']))
    ok=True
except Exception as e:
    ok=False; err=str(e)
tm=time.time()-t0
if not ok: sys.exit('Roddier Test no pudo analizar el caso: ' + err)
g=r['g']   # la verdad, proyectada en la grilla del análisis
Wt=np.where(g.pupil, gen.wavefront(case['coeff'], case['extra'], g.rho, g.theta), 0.0)
Wt=g.remove(Wt,[1,2,3,4]); at=g.coeff(Wt)
Wt_nc=g.remove(Wt,[7,8])
truth=dict(rms=float(Wt[g.pupil].std()), rms_nc=float(Wt_nc[g.pupil].std()),
           strehl=float(core.strehl_psf(g.pupil,Wt)), strehl_nc=float(core.strehl_psf(g.pupil,Wt_nc)),
           z={j: float(at[j-1]) for j in TERMS})
out=dict(tag=tag, tel=tel[0], wd=wd, seed=seed, r0=r0, scale=scale, d_px=case['d_px'], pix=case['pix_eff'],
         fwhm_px=case['fwhm_px'], gen_s=tg, truth=truth)
if ok:
    out['mauri']=dict(s=tm, rms=float(r['rms']), strehl=float(r['strehl']), z={j: float(r['a'][j-1]) for j in TERMS},
                      ez={j: float(r['errors']['a'][j-1]) for j in TERMS} if r.get('errors') else None, status=r['status'])
else: out['mauri']=dict(error=err)
# Telescopium: las pilas a FITS, dadas vuelta porque FITS va de abajo arriba: Telescopium las ve como la matriz
for side,key in (('intra','intra'),('extra','extra_img')):
    a=np.clip(case[key]['stack'],0,None).astype(np.float32)*1000
    fits.PrimaryHDU(np.flipud(a)).writeto(f'{d}/{side}.fits', overwrite=True)
t0=time.time()
cmd=[TS,'--startest',f'{d}/extra.fits',f'{d}/intra.fits','--aperture',str(case['D']),
     '--focal',str(case['F']),'--obstruction',str(case['eps']),'--pixel',str(case['pix_eff']),'--lambda','550']
pr=subprocess.run(cmd,capture_output=True,text=True,env=dict(os.environ))
ts=time.time()-t0
o=pr.stdout+pr.stderr
open(d+'/telescopium.txt','w').write(o)
z={}
for m in re.finditer(r'Z(\d+)\s+([+-]\d+\.\d+) ±', o): z[int(m.group(1))]=float(m.group(2))
def grab(lbl):
    m=re.search(lbl+r':\s+Strehl ([\d.]+)\s+RMS ([\d.]+)',o); return (float(m.group(1)),float(m.group(2))) if m else (None,None)
sc,rc=grab('Con coma'); sn,rn=grab('Sin coma')
out['telescopium']=dict(s=ts, z=z, strehl=sc, rms=rc, strehl_nc=sn, rms_nc=rn,
                        warnings=[l for l in o.splitlines() if l.startswith('Aviso')])
json.dump(out, open(d+'/result.json','w'), indent=1)
print(json.dumps(out)[:3000])
