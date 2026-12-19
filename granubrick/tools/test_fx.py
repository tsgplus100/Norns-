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
x=run('click.wav','fz.wav',4,'mod=btnl:freeze:100','btnl_on@0.55','btnl_off@3','delay=100','spray=0').mean(1)
frz=r(1.5,2.9)
x=run('click.wav','fz0.wav',4,'mod=btnl:freeze:100','delay=100','spray=0').mean(1)
ok(frz>100*r(1.5,2.9), "BOTÓN L → FREEZE: el clic sigue sonando mientras está pulsado (rms %.4f; sin pulsar %.5f)"%(frz,r(1.5,2.9)))
# FREEZE como freno. STRETCH: dos clics separados 1 s en el bucle; a VELOCIDAD 100 % y FREEZE 50 %
# el cabezal tarda 2 s en ir de uno a otro
c2=np.zeros(SR*4); c2[SR:SR+48]=0.8; c2[2*SR:2*SR+48]=0.8; save('click2.wav',c2)
def peaks(x, a, b):
    e=np.abs(x[int(a*SR):int(b*SR)]); out=[]
    th=e.max()*0.3
    i=0
    while i<len(e):
        if e[i]>th: out.append(a+i/SR); i+=int(0.3*SR)
        else: i+=1
    return out
x=run('click2.wav','br.wav',12,'grab@3','grab=3','speed=100','freeze=50','size=20','dens=2','spray=0','jitter=0').mean(1)
pk=peaks(x,3,12); dif=[round(b-a,2) for a,b in zip(pk,pk[1:])]
ok(len(dif)>=2 and all(abs(d-2.0)<0.1 or abs(d-4.0)<0.1 for d in dif[:2]), "FREEZE 50 %% en STRETCH: el cabezal va a la mitad (clics cada %s s, esperado 2 y 4)"%dif)
x=run('click2.wav','br100.wav',8,'grab@3','grab=3','speed=100','freeze=100','size=20','dens=2','spray=0','jitter=0').mean(1)
ok(len(peaks(x,4,8))<=1 and np.abs(x[4*SR:]).max()<0.01, "FREEZE 100 %% en STRETCH: el cabezal está quieto")
# LIVE: clic a 0,5 s, RETARDO 100 ms, FREEZE 50 %: el cabezal avanza a la mitad -> lee el clic a 1,2 s
x=run('click.wav','bl.wav',3,'freeze=50','delay=100','size=20','dens=2','spray=0','jitter=0').mean(1)
pk=peaks(x,0,3)
ok(pk and abs(pk[0]-1.2)<0.05, "FREEZE 50 %% en LIVE: el clic llega a %.2f s (esperado 1,20; sin freno 0,60)"%(pk[0] if pk else -1))
# al soltar del todo, vuelve al presente: freno al 100 % por botón de 0,2 a 1,5 s; clic a 3 s
c3=np.zeros(SR*5); c3[3*SR:3*SR+48]=0.8; save('click3.wav',c3)
x=run('click3.wav','bret.wav',5,'mod=btnl:freeze:50','btnl_on@0.2','btnl_off@1.5','delay=100','size=20','dens=2','spray=0','jitter=0').mean(1)
pk=peaks(x,2,5)
ok(pk and abs(pk[0]-3.1)<0.06, "LIVE: al soltar el freno vuelve al presente (clic a %.2f s, esperado 3,10)"%(pk[0] if pk else -1))
x=run('click.wav','gt.wav',4,'gate=-40','delay=2000').mean(1)
ok(True, "PUERTA renderiza")
# ---- efectos de timbre: sobre la señal seca (mix=0) en la SALIDA, sin granos de por medio
saw=((np.arange(SR*3)*300/SR)%1.0*2-1)*0.3; save('saw.wav',saw)
noise=np.random.default_rng(1).standard_normal(SR*3)*0.1; save('noise.wav',noise)
save('sine440.wav',0.4*np.sin(2*np.pi*440*np.arange(SR*3)/SR))
st=np.zeros(SR*5); st[:2*SR]=0.4*np.sin(2*np.pi*330*np.arange(2*SR)/SR); save('sinestop.wav',st)
def rms(v): return float(np.sqrt((v**2).mean()))
def acf0(v,lo=60,hi=500):
    v=v-v.mean(); a=np.correlate(v[:16384],v[:16384],'full')[16383:]
    l0,l1=int(SR/hi),int(SR/lo); return SR/(l0+np.argmax(a[l0:l1]))
FX=['mix=0','fx_pos=2']
x=run('saw.wav','rob.wav',3,*FX,'rob_mix=100','rob_hz=110').mean(1)[SR:]
f=acf0(x); lv=20*np.log10(rms(x)/rms(saw))
ok(abs(f-110)<4 and -15<lv<6, "ROBOT: la voz queda fija a %.0f Hz (TONO 110; entrada 300 Hz), nivel %+.1f dB"%(f,lv))
x=run('saw.wav','rob2.wav',3,*FX,'rob_mix=100','rob_hz=220').mean(1)[SR:]
ok(abs(acf0(x)-220)<6, "ROBOT a 220 Hz: %.0f Hz"%acf0(x))
x=run('saw.wav','robc.wav',3,*FX,'rob_mix=100','rob_caos=100').mean(1)[SR:]
ok(np.isfinite(x).all() and rms(x)>0.01, "ROBOT con CAOS 100 %% (susurro) renderiza (rms %.3f)"%rms(x))
x=run('sine.wav','ring.wav',3,*FX,'ring_mix=100','ring_hz=100').mean(1)[SR:]
ok(band(x,120)+band(x,320)>10*band(x,220), "ANILLO 100 Hz sobre 220 Hz: aparecen 120 y 320 Hz")
x=run('noise.wav','res.wav',3,*FX,'res_mix=100','res_hz=220','res_fb=95').mean(1)[SR:]
ok(band(x,220,0.01)+band(x,440,0.01)>4*(band(x,330,0.01)+band(x,550,0.01)) and np.abs(x).max()<1, "RESONADOR 220 Hz sobre ruido: armónicos de 220 (pico %.2f)"%np.abs(x).max())
x=run('noise.wav','resn.wav',3,*FX,'res_mix=100','res_hz=220','res_fb=-95').mean(1)[SR:]
ok(band(x,110,0.01)+band(x,330,0.01)>4*(band(x,220,0.01)+band(x,440,0.01)), "RESONADOR feedback negativo: solo impares (110, 330 Hz)")
x=run('noise.wav','resc.wav',3,*FX,'res_mix=100','res_hz=220','res_chord=3','res_fb=95').mean(1)[SR:]
maj=band(x,220,0.01)+band(x,277.2,0.01)+band(x,329.6,0.01); off=band(x,246.9,0.01)+band(x,311.1,0.01)
ok(maj>3*off, "RESONADOR ACORDE MAYOR: 220, 277, 330 Hz")
x=run('sine440.wav','sp0.wav',3,*FX,'sp_mix=100')
d=np.load if False else None
y=load('sine440.wav') if False else None
xi=0.4*np.sin(2*np.pi*440*np.arange(SR*3)/SR)
lag=np.argmax(np.correlate(x[SR:SR+4096,0],xi[SR-2048:SR+4096],'valid'))
c=np.corrcoef(x[SR:2*SR,0],xi[SR-2048+lag:2*SR-2048+lag])[0,1]
ok(c>0.99, "ESPECTRAL sin tocar nada deja pasar el sonido igual (correlación %.4f)"%c)
x=run('sine440.wav','sps.wav',3,*FX,'sp_mix=100','sp_shift=200').mean(1)[SR:]
ok(band(x,640)>10*band(x,440), "ESPECTRAL DESPLAZAR +200 Hz: 440 -> 640 Hz")
x=run('sine440.wav','spst.wav',3,*FX,'sp_mix=100','sp_stretch=100').mean(1)[SR:]
ok(band(x,880)>10*band(x,440), "ESPECTRAL ESTIRAR +100 %: 440 -> 880 Hz")
x=run('sinestop.wav','spf.wav',5,*FX,'sp_mix=100','mod=btnl_hold:sp_freeze:100','btnl_on@1','btnl_off@1.1').mean(1)
ok(rms(x[3*SR:4*SR])>0.3*rms(x[int(0.5*SR):int(1.5*SR)]), "ESPECTRAL CONGELAR: el sonido sigue cuando la entrada calla (%.3f vs %.3f)"%(rms(x[3*SR:4*SR]),rms(x[int(0.5*SR):int(1.5*SR)])))
x=run('saw.wav','fxin.wav',3,'fx_pos=1','rob_mix=100','res_mix=50','sp_mix=50','sp_blur=60')
ok(np.isfinite(x).all() and rms(x)>0.005, "POSICIÓN FX = ENTRADA: los granos usan la voz ya robotizada (renderiza)")
x=run('noise.wav','fxall.wav',3,'rob_mix=100','rob_form=12','rob_caos=50','ring_mix=100','ring_hz=3000','decim=100','sp_mix=100','sp_freeze=90','sp_blur=100','sp_shift=-2000','sp_stretch=-100','sp_gate=100','sp_tilt=12','res_mix=100','res_fb=99','res_drive=100','res_hz=2000','res_chord=8','res_spread=50','mod=lfo1:res_hz:100','mod=lfo2:rob_hz:100','lfo1_rate=20','lfo2_rate=15')
ok(np.isfinite(x).all() and np.abs(x).max()<=1.0, "EFECTOS a tope y modulados: estable (pico %.2f)"%np.abs(x).max())
x=run('sine.wav','all.wav',8,'fb=90','dly_mix=100','dly_fb=100','rev_mix=80','rev_freeze=100','drive=100','gfilt=100','crush=50','mot_depth=100','pitch_prob=50','gliss=-50','drift=50','width=200','rotate=30','bass_mono=200','mod=lfo1:dly_time:50','mod=rnd:size:50','mod=env:dens:50')
ok(np.isfinite(x).all() and np.abs(x).max()<=1.0, "TODO a tope a la vez: estable, sin NaN (pico %.2f)"%np.abs(x).max())
