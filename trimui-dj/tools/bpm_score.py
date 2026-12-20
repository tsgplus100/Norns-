# mide el detector: python3 tools/bpm_score.py carpeta  (carpeta hecha con bpm_gen_tracks.py carpeta [dificil] [semilla])
import json,sys,subprocess,os
d=sys.argv[1]; T=json.load(open(d+'/truth.json'))
files=[d+'/'+t['file'] for t in T]
out=subprocess.run([os.path.join(os.path.dirname(os.path.abspath(__file__)),'..','build','bpmtest')]+files,capture_output=True,text=True).stdout.split('\n')
ok=0
for t,l in zip(T,out):
    p=l.split(); bpm=float(p[1]); fb=float(p[2])
    beat=60/t['bpm']; dbeat=60/bpm if bpm>0 else beat
    e=(fb-t['first'])/beat
    ph=(e-round(e))*beat*1000
    bar=int(round(e))%4
    good=abs(bpm-t['bpm'])<0.05
    ok+=good and abs(ph)<5
    print(f"{t['file']:28s} real {t['bpm']:7.2f}  det {bpm:7.2f} {'OK ' if good else 'MAL'}  fase {ph:+6.1f} ms  golpe1 {'OK' if bar==0 else 'corrido '+str(bar)}")
print('aciertos (bpm y fase<5ms):',ok,'de',len(T))
