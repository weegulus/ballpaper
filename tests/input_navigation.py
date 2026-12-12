#!/usr/bin/env python3
"""Wheel bursts settle promptly; Z/X browse in the layer and app without editing text."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs

env=dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), WLR_BACKENDS='headless',
         WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='gles2', LIBGL_ALWAYS_SOFTWARE='1')
for k in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','DBUS_SESSION_BUS_ADDRESS'):
    env.pop(k,None)
views=['slices','depth','wall','hex','sandy','hand','collection','fan']
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','100'],env=env,check=True)
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def current():
    row=ctl('status')['outputs'][0]
    return row['current']['path'] if row['current'] and not row['pending'] else None
def frame():return sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
try:
    for i in range(80):png(LIBRARY/f'{i:02d}.png',160,100,lambda x,y,i=i:(30+i*2,40+(i*37)%180,50+(i*61)%170))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x720\nseat seat0 fallback true\nfocus_follows_mouse no\n')
    prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
    write_data(prefs/'layer.toml', dict(directory=str(LIBRARY),layouts={v:dict(departure_duration_ms=500,fullscreen_hold_ms=0) for v in views}))
    write_data(prefs/'transitions.toml', dict(effect='instant',window_reveal_duration_ms=100))
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def send(command):
        pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
    for view in views:
        app=start([str(BIN/'ballpaper'),'--layer','--view',view],env,view+'-wheel');time.sleep(.7)
        send('move 700 360 1280 720');time.sleep(.6)
        before=frame()
        for _ in range(70):send('wheel 1')
        time.sleep(1.1);settled=frame();time.sleep(.35)
        assert settled==frame(), (view,'Wheel burst left queued movement')
        assert settled!=before, (view,'Wheel did not browse')
        for _ in range(70):send('wheel -1')
        time.sleep(1.1);settled=frame();time.sleep(.35)
        assert settled==frame(), (view,'Wheel reversal left queued movement')
        keys('-k','Escape');wait_for(lambda:app.poll() is not None,'Layer did not close')
        for layer in (True,False):
            if not layer:send('move 10 10 1280 720')
            ctl('apply',LIBRARY/'00.png');wait_for(lambda:current()==str(LIBRARY/'00.png'),'Baseline failed')
            app=start([str(BIN/'ballpaper'),*(['--layer'] if layer else []),'--view',view],env,view+('-layer-keys' if layer else '-app-keys'));time.sleep(.7)
            keys('x','-s','200','z','-s','200','x','-k','Return')
            wait_for(lambda:current()==str(LIBRARY/'01.png'),view+' Z/X did not select the expected image')
            if layer:wait_for(lambda:app.poll() is not None,'Layer did not finish')
            else:
                keys('-M','ctrl','f','-m','ctrl','x','-k','Escape','-k','Return')
                time.sleep(.25)
                assert current()==str(LIBRARY/'01.png'), 'X navigated instead of typing into search'
                keys('-k','Escape');wait_for(lambda:app.poll() is not None,'App did not close')
        print(view,'passed',flush=True)
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))))
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
