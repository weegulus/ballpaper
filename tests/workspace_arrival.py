#!/usr/bin/env python3
"""Workspace arrival fades only the background, ignoring a long global effect."""
import argparse,json,os,subprocess as sp,time
from pathlib import Path
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,stop,wait_for,processes,logs
parser=argparse.ArgumentParser();parser.add_argument('--umbriel',type=Path,required=True);args=parser.parse_args()
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),
 XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
 WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for k in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','UMBRIEL_SOCKET','DBUS_SESSION_BUS_ADDRESS'):env.pop(k,None)
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def frame():return sp.check_output(['grim','-t','ppm','-'],env=env).split(b'\n',3)[3]
def pixel(data,x,y):return tuple(data[(y*1280+x)*3:(y*1280+x)*3+3])
def near(a,b):return max(abs(x-y) for x,y in zip(a,b))<3
def switch(index):sp.run([str(args.umbriel),'msg','workspace-switch','--index',str(index)],env=env,check=True,stdout=sp.DEVNULL)
try:
 red,blue=(220,40,30),(30,70,220)
 a,b=LIBRARY/'a.png',LIBRARY/'b.png'
 for path,color in ((a,red),(b,blue)):png(path,96,64,lambda x,y,c=color:c)
 prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
 (prefs/'appearance.json').write_text(json.dumps(dict(background_opacity=100)))
 transition=prefs/'transitions.json';transition.write_text(json.dumps(dict(effect='instant')))
 conf=ARTIFACTS/'umbriel.toml';conf.write_text('[general]\nxwayland=false\nshow_cheatsheet=false\nautostart=[]\n[animation]\nenabled=false\n[output.HEADLESS-1]\nmode="1280x800"\nworkspaces=2\n')
 start([str(args.umbriel),'-c',str(conf)],env,'umbriel')
 env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No display')
 env['UMBRIEL_SOCKET']=str(RUNTIME/('umbriel-'+env['WAYLAND_DISPLAY']+'.sock'))
 start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
 wait_for(lambda:ctl('workspaces')['connected'],'No workspace subscription')
 ctl('apply',a);wait_for(lambda:near(pixel(frame(),10,400),red),'No baseline wallpaper')
 ctl('workspaces','enable')
 ctl('workspaces','assign-image','1',a,'--output','HEADLESS-1')
 ctl('workspaces','assign-image','2',b,'--output','HEADLESS-1')
 app=start([str(BIN/'ballpaper'),'--windowed','--appearance','--directory',str(LIBRARY)],env,'app');time.sleep(.8)
 baseline=pixel(frame(),500,650);assert not near(baseline,red),'Opaque application window missing'
 # Arrival must use a short crossfade, not this global three-second slide.
 transition.write_text(json.dumps(dict(effect='slide',duration_ms=3000,direction='left',window_reveal_start_percent=100,window_reveal_duration_ms=900)))
 switch(2);wait_for(lambda:near(pixel(frame(),10,400),blue),'Second workspace wallpaper missing')
 switch(1)
 samples=[];begin=time.monotonic()
 while time.monotonic()-begin<1.1:
  data=frame();samples.append((time.monotonic()-begin,pixel(data,10,400),pixel(data,1270,400),pixel(data,500,650)))
 (ARTIFACTS/'arrival-samples.json').write_text(json.dumps(samples))
 assert any(45<c[0]<205 and 45<c[2]<205 for _,c,_,_ in samples),'Arrival did not crossfade'
 assert all(near(left,right) for _,left,right,_ in samples),'Arrival used the global slide instead of a uniform fade'
 first=next(i for i,row in enumerate(samples) if near(row[3],baseline))
 assert all(near(row[3],baseline) for row in samples[first:]),'Arrival masked the application window'
 assert all(near(row[1],red) for row in samples if row[0]>.7),'Quiet arrival did not settle promptly'
 # A saved duration changes arrival timing without changing the global effect.
 ctl('workspaces','transition',1200);time.sleep(1.2)
 switch(2);time.sleep(1.6);switch(1)
 samples=[];begin=time.monotonic()
 while time.monotonic()-begin<1.8:
  data=frame();samples.append((time.monotonic()-begin,pixel(data,10,400),pixel(data,1270,400),pixel(data,500,650)))
 (ARTIFACTS/'configured-arrival-samples.json').write_text(json.dumps(samples))
 assert any(t>.7 and not near(c,red) and not near(c,blue) for t,c,_,_ in samples),'Saved fade duration was ignored'
 assert all(near(left,right) for _,left,right,_ in samples),'Configured arrival was not a crossfade'
 assert all(near(c,red) for t,c,_,_ in samples if t>1.6),'Configured fade did not finish'
 first=next(i for i,row in enumerate(samples) if near(row[3],baseline))
 assert all(near(row[3],baseline) for row in samples[first:]),'Configured fade masked application'
 ctl('workspaces','transition',0);time.sleep(1.2)
 switch(2);time.sleep(.4);switch(1)
 samples=[];begin=time.monotonic()
 while time.monotonic()-begin<.6:samples.append(pixel(frame(),10,400))
 assert all(near(c,red) or near(c,blue) for c in samples),'Instant arrival still animated'
 assert near(samples[-1],red),'Instant arrival did not apply'
 # Re-entering the workspace retains its saved choice with the schedule off.
 switch(2);time.sleep(.4);switch(1);time.sleep(.6)
 assert ctl('status')['outputs'][0]['current']['path']==str(a),'Workspace arrival advanced wallpaper selection'
 sp.run(['grim',str(ARTIFACTS/'workspace-arrival.png')],env=env,check=True)
 print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
finally:
 for p in reversed(processes):stop(p)
 for log in logs:log.close()
 print('Artifacts:',ARTIFACTS,flush=True)
