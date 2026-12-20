# temas sintéticos con BPM y golpe 1 conocidos para probar el detector: python3 bpm_gen_tracks.py carpeta [dificil] [semilla]
# genera temas sintéticos con BPM y golpe 1 conocidos
import numpy as np, sys, json, os
from scipy.signal import butter, lfilter
SR=44100
rng=np.random.default_rng(int(__import__('sys').argv[3]) if len(__import__('sys').argv)>3 else 7)
def env(n,dec): return np.exp(-np.arange(n)/(dec*SR))
def kick(): 
    n=int(0.35*SR); t=np.arange(n)/SR
    f=45+90*np.exp(-t/0.03); ph=2*np.pi*np.cumsum(f)/SR
    k=np.sin(ph)*env(n,0.12); k[:60]+=rng.normal(0,0.4,60)*np.linspace(1,0,60); return k
def snare():
    n=int(0.25*SR); b,a=butter(2,[1500/(SR/2),7000/(SR/2)],'band')
    s=lfilter(b,a,rng.normal(0,1,n))*env(n,0.06)*0.9+np.sin(2*np.pi*190*np.arange(n)/SR)*env(n,0.05)*0.5; return s
def hat(dec=0.03):
    n=int(0.12*SR); b,a=butter(2,8000/(SR/2),'high'); return lfilter(b,a,rng.normal(0,1,n))*env(n,dec)*0.35
def tone(f,dur,kind='saw',dec=None):
    n=int(dur*SR); t=np.arange(n)/SR
    x=2*((t*f)%1)-1 if kind=='saw' else np.sin(2*np.pi*f*t)
    b,a=butter(2,400/(SR/2)); x=lfilter(b,a,x)
    e=np.minimum(1,np.arange(n)/200)*(env(n,dec) if dec else np.minimum(1,(n-np.arange(n))/400))
    return x*e
def add(buf,s,t,g=1.0):
    i=int(round(t*SR))
    if i<0 or i>=len(buf): return
    m=min(len(s),len(buf)-i); buf[i:i+m]+=s[:m]*g
def make(name,bpm,start,bars,style,hum=0.0,swing=0.0,breakdown=None,intro_nokick=0,lead=0.0):
    beat=60/bpm; dur=start+bars*4*beat+2; buf=np.zeros(int(dur*SR))
    K,S,H,HO=kick(),snare(),hat(),hat(0.12)
    def T(b): return start+b*beat+rng.normal(0,hum)
    for bar in range(bars):
        nok = bar<intro_nokick or (breakdown and breakdown[0]<=bar<breakdown[1])
        for q in range(16):  # semicorcheas
            b=bar*4+q/4
            sw = swing*beat/4 if q%2==1 else 0
            if style=='house':
                if q%4==0 and not nok: add(buf,K,T(b))
                if q%4==2: add(buf,HO,T(b),0.8); add(buf,tone(55 if bar%2 else 65.4,beat*0.4),T(b),0.9)
                if q%2==1: add(buf,H,T(b)+sw,0.4)
                if q in (4,12) and not nok: add(buf,S,T(b),0.5)
            elif style=='techno':
                if q%4==0 and not nok: add(buf,K,T(b),1.0)
                if not nok and q%4!=0: add(buf,tone(48,beat*0.22,'sin',0.05),T(b),0.7)  # rumble
                if q%2==0: add(buf,H,T(b),0.5)
            elif style=='dnb':
                pat={0:'k',4:'s',10:'k',12:'s'}
                if q in pat and not nok: add(buf,K if pat[q]=='k' else S,T(b),1.0 if pat[q]=='k' else 0.9)
                if q%2==0: add(buf,H,T(b),0.4)
                if q==0: add(buf,tone(41,beat*3.8),T(b),0.6)
            elif style=='hiphop':
                if q in (0,7,10) and not nok: add(buf,K,T(b)+sw)
                if q in (4,12): add(buf,S,T(b),0.9)
                if q%2==0: add(buf,H,T(b)+ (swing*beat/2 if q%4==2 else 0),0.4)
            elif style=='dubstep':
                if q==0 and not nok: add(buf,K,T(b))
                if q==8: add(buf,S,T(b),1.0)
                if q%2==0: add(buf,H,T(b),0.3)
                if q%4==0: add(buf,tone(55,beat*0.9,'saw'),T(b),0.7)
            elif style=='disco':
                if q%4==0 and not nok: add(buf,K,T(b),0.8)
                if q in (4,12): add(buf,S,T(b),0.7)
                if q%2==0: add(buf,tone(82.4 if q%4==0 else 164.8,beat*0.4),T(b),0.7)
                add(buf,H,T(b),0.25) if q%2==1 else None
            elif style=='breaks':
                if q in (0,6,10) and not nok: add(buf,K,T(b))
                if q in (4,12): add(buf,S,T(b))
                if q%2==0: add(buf,H,T(b),0.4)
        if lead: # pad / acordes en cada compás (cambio en el 1)
            f=[220,196,174.6,246.9][bar%4]
            add(buf,tone(f,4*beat,'saw')*0.0+np.sin(2*np.pi*f*np.arange(int(4*beat*SR))/SR)*0.15,T(bar*4),lead)
    if HARD:
        # pad sostenido con sidechain, reverb, ruido y compresión: más parecido a una mezcla real
        n=len(buf); tt=np.arange(n)/SR
        pad=sum(np.sin(2*np.pi*f*tt+rng.uniform(0,6)) for f in (220,277.2,329.6,440))*0.08
        sc=np.ones(n)
        for bb in range(int((dur-start)/beat)):
            i=int((start+bb*beat)*SR); m=min(int(beat*SR),n-i)
            if m>0: sc[i:i+m]=1-0.7*np.exp(-np.arange(m)/(0.08*SR))
        buf=buf+pad*sc
        ir=rng.normal(0,1,int(1.2*SR))*np.exp(-np.arange(int(1.2*SR))/(0.25*SR))*0.03
        from scipy.signal import fftconvolve
        buf=buf+fftconvolve(buf,ir)[:n]
        buf=buf+rng.normal(0,0.01,n)
        buf=np.tanh(buf/np.max(np.abs(buf))*2.5)
    buf/=np.max(np.abs(buf))*1.12
    pcm=(np.stack([buf,buf],1)*32767).astype('<i2')
    import wave
    with wave.open(name,'wb') as w: w.setnchannels(2); w.setsampwidth(2); w.setframerate(SR); w.writeframes(pcm.tobytes())
    return dict(file=os.path.basename(name),bpm=bpm,first=start)
out=sys.argv[1]; L=[]
HARD=len(sys.argv)>2
L.append(make(out+'/01_house124.wav',124,0.25,72,'house',breakdown=(40,48),lead=1))
L.append(make(out+'/02_techno132.wav',132,1.0,80,'techno',intro_nokick=0))
L.append(make(out+'/03_deep121_5.wav',121.5,0.6,64,'house',swing=0.25,lead=1))
L.append(make(out+'/04_dnb174.wav',174,0.4,120,'dnb'))
L.append(make(out+'/05_hiphop92.wav',92,0.3,48,'hiphop',swing=0.3))
L.append(make(out+'/06_dubstep140.wav',140,0.2,70,'dubstep'))
L.append(make(out+'/07_trance138_intro.wav',138,0.5,80,'techno',intro_nokick=8))
L.append(make(out+'/08_disco118_7_live.wav',118.7,0.8,64,'disco',hum=0.006))
L.append(make(out+'/09_breaks128.wav',128,0.15,72,'breaks'))
L.append(make(out+'/10_dnb180.wav',180,0.3,120,'dnb'))
L.append(make(out+'/11_house126_bassheavy.wav',126,2.0,72,'house',breakdown=(16,24)))
L.append(make(out+'/12_techno128_7.wav',128.7,0.05,80,'techno'))
json.dump(L,open(out+'/truth.json','w'),indent=1)
