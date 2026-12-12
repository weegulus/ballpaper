#!/usr/bin/env python3
"""Timed wallpaper effects animate behind an opaque application window."""
from settings_io import read_data, write_data
import json,os,subprocess as sp,time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,stop,wait_for,processes,logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),
 XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
 WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for k in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','UMBRIEL_SOCKET','DBUS_SESSION_BUS_ADDRESS'):env.pop(k,None)
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def frame():
 raw=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
 return raw.split(b'\n',3)[3]
def pixel(data,x,y):return tuple(data[(y*1280+x)*3:(y*1280+x)*3+3])
def current():return ctl('status')['outputs'][0].get('current') or {}
try:
 red,blue=(220,40,30),(30,70,220)
 a,b=LIBRARY/'a.png',LIBRARY/'b.png'
 for path,color in ((a,red),(b,blue)):png(path,96,64,lambda x,y,c=color:c)
 prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
 write_data(prefs/'appearance.toml', dict(background_opacity=100))
 transition=prefs/'transitions.toml';write_data(transition, dict(effect='instant'))
 conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x800\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\nfor_window [app_id="ballpaper"] floating enable, resize set 800 600, move position 240 100\n')
 start(['sway','-c',str(conf)],env,'sway')
 env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No display')
 env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
 start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
 ctl('apply',a);wait_for(lambda:current().get('path')==str(a),'No baseline wallpaper')
 app=start([str(BIN/'ballpaper'),'--windowed','--appearance','--directory',str(LIBRARY)],env,'app');time.sleep(.8)
 baseline=pixel(frame(),500,650)
 write_data(transition, dict(effect='crossfade',duration_ms=1200,window_reveal_start_percent=100,window_reveal_duration_ms=500))
 ctl('buckets','directory',LIBRARY);ctl('buckets','rotation','all',2,'name')
 samples=[];deadline=time.monotonic()+5;next_edit=0;edit=0
 while time.monotonic()<deadline:
  # Cosmetic preference edits must not restart the two-second rotation interval.
  if time.monotonic()>=next_edit:
   ctl('buckets','picker','all','fan' if edit%2 else 'wall')
   ctl('workspaces','transition',500+edit*50)
   edit+=1;next_edit=time.monotonic()+.4
  data=frame();samples.append((pixel(data,20,400),pixel(data,500,650)));time.sleep(.035)
 write_data(ARTIFACTS/'samples.json', samples)
 assert all(window==baseline for desktop,window in samples),'Automatic rotation covered the application window'
 assert any(45<desktop[0]<205 and 45<desktop[2]<205 for desktop,window in samples),'Background effect did not animate'
 assert any(max(abs(x-y) for x,y in zip(desktop,blue))<3 for desktop,window in samples),'Rotation did not reach the next wallpaper'
 ctl('buckets','rotation','all',0,'name');time.sleep(1.5);chosen=current()['path'];time.sleep(2.5)
 assert current()['path']==chosen,'Disabled schedule kept rotating'
 sp.run(['grim',str(ARTIFACTS/'background-rotation.png')],env=env,check=True)
 print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
finally:
 for p in reversed(processes):stop(p)
 for log in logs:log.close()
 print('Artifacts:',ARTIFACTS,flush=True)
