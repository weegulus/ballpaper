#!/usr/bin/env python3
"""Verify the documented single-provider backdrop configuration in nested Niri."""
from settings_io import read_data, write_data
import argparse
import json
import os
import subprocess as sp
import time
from pathlib import Path
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,stop,wait_for,processes,logs
parser=argparse.ArgumentParser();parser.add_argument('--niri',type=Path,required=True);args=parser.parse_args()
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',
         WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1',DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for k in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','DBUS_SESSION_BUS_ADDRESS'):env.pop(k,None)
def sockets():return {p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()}
def msg(*command):return sp.check_output([str(args.niri),'msg',*command],env=env)
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def corner():
    data=sp.check_output(['grim','-t','ppm','-'],env=env)
    _,size,_,pixels=data.split(b'\n',3);w,h=map(int,size.split())
    return tuple(pixels[(20*w+20)*3:(20*w+20)*3+3])
try:
    host=ARTIFACTS/'sway.conf';host.write_text('output HEADLESS-1 mode 1280x720\nseat seat0 fallback true\n')
    start(['sway','-c',str(host)],env,'host')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next(iter(sockets()),None),'No host');before=sockets()
    config=ARTIFACTS/'niri.kdl'
    base='hotkey-overlay { skip-at-startup; }\nxwayland-satellite { off; }\nanimations { off; }\noverview { backdrop-color "#102030"; }\n'
    config.write_text(base)
    start([str(args.niri),'-c',str(config)],env,'niri')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next(iter(sockets()-before),None),'No Niri')
    env['NIRI_SOCKET']=str(wait_for(lambda:next(RUNTIME.glob('niri.*.sock'),None),'No Niri IPC'))
    prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
    write_data(prefs/'transitions.toml', dict(effect='instant'))
    for name,color in [('red',(220,40,30)),('blue',(30,70,220))]:png(LIBRARY/(name+'.png'),96,64,lambda x,y,c=color:c)
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    ctl('apply',LIBRARY/'red.png');wait_for(lambda:corner()==(220,40,30),'Wallpaper missing')
    msg('action','toggle-overview');wait_for(lambda:corner()==(16,32,48),'Overview did not expose separate backdrop')
    ctl('apply',LIBRARY/'blue.png');time.sleep(.4)
    assert corner()==(16,32,48),'Normal wallpaper unexpectedly owns the overview backdrop'
    config.write_text(base+'layer-rule {\n match namespace="^ballpaper$"\n place-within-backdrop true\n}\nlayout { background-color "transparent"; }\n')
    wait_for(lambda:corner()==(30,70,220),'Rule did not move Ballpaper into the backdrop')
    for name,color in [('red',(220,40,30)),('blue',(30,70,220))]:
        ctl('apply',LIBRARY/(name+'.png'));wait_for(lambda:corner()==color,'Overview backdrop did not update')
    sp.run(['grim',str(ARTIFACTS/'synchronised-overview.png')],env=env,check=True)
    msg('action','toggle-overview');wait_for(lambda:corner()==(30,70,220),'Wallpaper disappeared outside overview')
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))))
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
