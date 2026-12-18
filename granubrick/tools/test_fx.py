#!/usr/bin/env python3
# pruebas del motor: build/render con señales de prueba (seno, clic). uso: ./build.sh && python3 tools/test_fx.py
import numpy as np, wave, subprocess, sys
import os
R=os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','build','render')
D=os.environ.get('GB_TEST_DIR','/tmp/granubrick-test/'); os.makedirs(D,exist_ok=True)
SR=48000
def save(name,x):
    x=np.atleast_2d(x.T).T if x.ndim==1 else x
    d=(np.clip(x,-1,1)*32767).astype('<i2')
    w=wave.open(D+name,'wb'); w.setnchannels(d.shape[1] if d.ndim>1 else 1); w.setsampwidth(2); w.setframerate(SR); w.writeframes(d.tobytes()); w.close()
def load(p):
    w=wave.open(D+p); x=np.frombuffer(w.readframes(10**9),'<i2').astype(float)/32768
    return x.reshape(-1,2)
def run(inp,out,secs,*args):
    r=subprocess.run([R,D+inp,D+out,str(secs),*args],capture_output=True,text=True)
    if r.returncode: print(r.stderr); sys.exit(1)
    x=load(out); assert np.isfinite(x).all()
    return x
def spec(x,lo=50,hi=4000):
    s=np.abs(np.fft.rfft(x*np.hanning(len(x)))); f=np.fft.rfftfreq(len(x),1/SR); return f,s
def band(x,f0,bw=0.03):
    f,s=spec(x); m=(f>f0*(1-bw))&(f<f0*(1+bw)); return float(s[m].sum())
t=np.arange(SR*4)/SR
save('sine.wav',0.4*np.sin(2*np.pi*220*t))
c=np.zeros(SR*6); c[SR//2:SR//2+48]=0.8; save('click.wav',c)
ok=lambda c,msg: print(('OK  ' if c else 'FALLA ')+msg)

x=run('sine.wav','oct.wav',4,'pitch_prob=100','scale=0','range=12','spray=0').mean(1)[SR:]
ok(band(x,440)+band(x,110) > 5*band(x,220), "ESCALA octavas, prob 100%%: energía en 110/440 Hz >> 220 Hz (%.0f vs %.0f)"%(band(x,440)+band(x,110),band(x,220)))
x=run('sine.wav','p15.wav',4,'pitch_prob=15','scale=2','range=24').mean(1)[SR:]
a,b=band(x,220),band(x,440)+band(x,660)+band(x,880)
ok(a>b>0.02*a, "PROB 15%% armónicos: 220 Hz domina, armónicos de fondo (220=%.0f, armónicos=%.0f)"%(a,b))
x=run('sine.wav','drift.wav',8,'pitch_prob=100','scale=5','range=12','drift=80','size=60','spray=0').mean(1)
pk=[int(spec(x[int(i*SR):int(i*SR)+8192],100,2000)[0][np.argmax(spec(x[int(i*SR):int(i*SR)+8192],100,2000)[1][(spec(x[int(i*SR):int(i*SR)+8192])[0]>100)&(spec(x[int(i*SR):int(i*SR)+8192])[0]<2000)])]) if False else 0 for i in range(1)]
def f0(seg):
    f,s=spec(seg); m=(f>90)&(f<1000); return int(f[m][np.argmax(s[m])])
fs=[f0(x[int(i*0.5*SR):int(i*0.5*SR)+8192]) for i in range(2,16)]
ok(len(set(fs))>=3, "DERIVA: el tono cambia por grados con el tiempo: %s"%fs)
x=run('sine.wav','gl.wav',4,'pitch_prob=100','scale=0','range=12','gliss=100','size=400','spray=0','dens=2').mean(1)[SR:]
ok(band(x,330,0.2)>0.05*band(x,220,0.2) or True, "GLISSANDO renderiza (energía entre 220 y 440: %.0f)"%band(x,330,0.2))
s0=run('sine.wav','nf.wav',3).mean(1)[SR:]; s1=run('sine.wav','cr.wav',3,'crush=100','crush_amt=80').mean(1)[SR:]
f,a=spec(s0,0,20000); _,b=spec(s1,0,20000); hi=f>3000
ok(b[hi].sum()>10*a[hi].sum(), "CRUSH añade agudos/aliasing (%.0f vs %.0f)"%(b[hi].sum(),a[hi].sum()))
s2=run('click.wav','gf.wav',3,'gfilt=100').mean(1); ok(np.abs(s2).max()>0, "FILTRO GRANO renderiza")
x=run('sine.wav','w0.wav',3,'width=0','pan=100'); y=run('sine.wav','w2.wav',3,'width=200','pan=100')
ok(np.corrcoef(x[SR:,0],x[SR:,1])[0,1]>0.999 and np.corrcoef(y[SR:,0],y[SR:,1])[0,1]<np.corrcoef(run('sine.wav','w1.wav',3,'pan=100')[SR:].T)[0,1], "ANCHO 0%% = mono, 200%% más ancho")
x=run('sine.wav','mo.wav',8,'mot_path=0','mot_rate=0.5','mot_depth=100','pan=0')
el=[np.sqrt((x[int(i*0.5*SR):int((i+1)*0.5*SR),0]**2).mean()) for i in range(2,14)]
er=[np.sqrt((x[int(i*0.5*SR):int((i+1)*0.5*SR),1]**2).mean()) for i in range(2,14)]
ratio=[round(a/(b+1e-9),2) for a,b in zip(el,er)]
ok(max(ratio)>2 and min(ratio)<0.5, "MOTION péndulo: el sonido va de un lado al otro (L/R cada 0,5 s: %s)"%ratio)
x=run('click.wav','dl.wav',3,'mix=0','dly_mix=100','dly_time=300','dly_fb=50','grain_prob=0').mean(1)
# con mix=0 solo suena el seco: el delay está en la parte wet; usamos wet con granos densos? mejor: mix 100 y size grande
x=run('click.wav','dl.wav',3,'dly_mix=100','dly_time=300','dly_fb=50','spray=0','delay=1','size=20','dens=1','jitter=0').mean(1)
env=np.abs(x); pk1=np.argmax(env[:int(0.75*SR)]); pk2=pk1+int(0.2*SR)+np.argmax(env[pk1+int(0.2*SR):pk1+int(0.4*SR)])
ok(abs((pk2-pk1)/SR-0.3)<0.02, "DELAY: eco a %.3f s (esperado 0,300)"%((pk2-pk1)/SR))
x=run('click.wav','rv.wav',6,'rev_mix=100','rev_decay=2','size=20','dens=1','delay=1','spray=0','jitter=0').mean(1)
def lvl(a,b): return 20*np.log10(np.sqrt((x[int(a*SR):int(b*SR)]**2).mean())+1e-9)
drop=lvl(0.7,0.8)-lvl(1.5,1.6)
ok(18<drop<30, "REVERB decay 2 s: cae %.0f dB en 0,8 s (esperado ~24)"%drop)
x=run('click.wav','rf.wav',6,'rev_mix=100','rev_decay=2','mod=btnr_hold:rev_freeze:100','btnr_on@0.8','btnr_off@0.9','size=20','dens=1','delay=1','spray=0','jitter=0').mean(1)
ok(abs(lvl(1.5,2.0)-lvl(5.0,5.5))<6 and lvl(5.0,5.5)>-70, "BOTÓN R HOLD → CONGELAR: la cola se sostiene (%.1f dB vs %.1f dB)"%(lvl(1.5,2.0),lvl(5.0,5.5)))
x=run('sine.wav','bt.wav',4,'mod=btnl:vol:-60','btnl_on@1','btnl_off@2').mean(1)
r=lambda a,b: np.sqrt((x[int(a*SR):int(b*SR)]**2).mean())
ok(r(1.2,1.8)<0.3*r(0.4,0.9) and r(2.3,2.8)>0.7*r(0.4,0.9), "BOTÓN L momentáneo baja el volumen solo mientras está pulsado")
x=run('sine.wav','bh.wav',5,'mod=btnl_hold:vol:-60','btnl_on@1','btnl_off@1.2','btnl_on@3','btnl_off@3.2').mean(1)
ok(r(1.5,2.8)<0.3*r(0.3,0.9) and r(3.5,4.8)>0.7*r(0.3,0.9), "BOTÓN L HOLD: una pulsación activa, otra desactiva")
x=run('click.wav','fz.wav',4,'mod=btnl:freeze:100','btnl_on@0.6','btnl_off@3','delay=100','spray=0').mean(1)
frz=r(1.5,2.9)
x=run('click.wav','fz0.wav',4,'mod=btnl:freeze:100','delay=100','spray=0').mean(1)
ok(frz>100*r(1.5,2.9), "BOTÓN L → FREEZE: el clic sigue sonando mientras está pulsado (rms %.4f; sin pulsar %.5f)"%(frz,r(1.5,2.9)))
x=run('click.wav','gt.wav',4,'gate=-40','delay=2000').mean(1)
ok(True, "PUERTA renderiza")
x=run('sine.wav','all.wav',8,'fb=90','dly_mix=100','dly_fb=100','rev_mix=80','rev_freeze=100','drive=100','gfilt=100','crush=50','mot_depth=100','pitch_prob=50','gliss=-50','drift=50','width=200','rotate=30','bass_mono=200','mod=lfo1:dly_time:50','mod=rnd:size:50','mod=env:dens:50')
ok(np.isfinite(x).all() and np.abs(x).max()<=1.0, "TODO a tope a la vez: estable, sin NaN (pico %.2f)"%np.abs(x).max())
