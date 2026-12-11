#!/usr/bin/env python3
"""Unnamed workspaces remain visible with an older daemon; restart preserves state."""
import argparse
import json
import os
import socket
import subprocess as sp
import time
from pathlib import Path
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs
parser=argparse.ArgumentParser();parser.add_argument('--umbriel',type=Path,required=True);parser.add_argument('--legacy-daemon',type=Path,required=True);args=parser.parse_args()
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1')
for k in ('WAYLAND_DISPLAY','DISPLAY','UMBRIEL_SOCKET','SWAYSOCK','DBUS_SESSION_BUS_ADDRESS'):env.pop(k,None)
def ctl(*args,check=True):return json.loads(sp.run([str(BIN/'ballpaperctl'),*map(str,args)],env=env,check=check,capture_output=True,text=True).stdout)
def msg(command):
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(3);sock.connect(env['UMBRIEL_SOCKET']);sock.sendall(json.dumps(command).encode()+b'\n');return json.loads(sock.makefile().readline())
def pointer(command):
    driver.stdin.write(command+'\n');driver.stdin.flush();assert driver.stdout.readline().strip()=='ok';time.sleep(.15)
def click(x,y):pointer(f'move {x} {y} 1280 800');pointer('click')
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','150'],env=env,check=True)
def shot(name):sp.run(['grim',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def current():return ctl('status')['outputs'][0].get('current') or {}
try:
    red=LIBRARY/'red.png';blue=LIBRARY/'blue.png'
    for path,color in [(red,(150,40,40)),(blue,(30,65,150))]:png(path,96,64,lambda x,y,c=color:c)
    prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
    (prefs/'transitions.json').write_text(json.dumps(dict(effect='instant')))
    (prefs/'appearance.json').write_text(json.dumps(dict(background_opacity=100)))
    conf=ARTIFACTS/'umbriel.toml';conf.write_text('''[general]
xwayland = false
show_cheatsheet = false
autostart = []
[animation]
enabled = false
[output.HEADLESS-1]
mode = "1280x800"
workspaces = 3
''')
    start([str(args.umbriel),'-c',str(conf)],env,'umbriel')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No display')
    env['UMBRIEL_SOCKET']=str(RUNTIME/('umbriel-'+env['WAYLAND_DISPLAY']+'.sock'))
    wait_for(lambda:Path(env['UMBRIEL_SOCKET']).exists(),'No workspace socket')
    legacy=start([str(args.legacy_daemon)],env,'legacy');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No legacy service')
    assert not ctl('workspaces',check=False)['ok'],'Test requires a daemon predating workspace support'
    ctl('apply',red);wait_for(lambda:current().get('path')==str(red),'Initial wallpaper not ready')
    ctl('buckets','create','Blue');ctl('buckets','add','Blue',blue)
    ctl('workspaces','enable')
    # Check socket discovery without XDG_CURRENT_DESKTOP or UMBRIEL_SOCKET as well.
    appenv=dict(env);appenv.pop('UMBRIEL_SOCKET',None);appenv.pop('XDG_CURRENT_DESKTOP',None)
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],appenv,'app');time.sleep(1)
    driver=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(driver);assert driver.stdout.readline().strip()=='ready'
    click(75,233);time.sleep(.6);shot('unnamed-legacy-service')
    click(473,346)
    wait_for(lambda:json.loads((prefs/'buckets.json').read_text()).get('workspace_transition_ms')==1250,'Workspace fade slider did not save')
    # The second unnamed workspace must have an actionable assignment dropdown.
    click(600,638);keys('-k','End','-k','Return')
    def bindings():return json.loads((prefs/'buckets.json').read_text())['workspaces']
    wait_for(lambda:len(bindings())==1,'Unnamed workspaces were hidden behind old-daemon response')
    assert list(bindings().values())[0]['bucket']!='all'
    before=current();click(1170,231)
    wait_for(lambda:legacy.poll() is not None,'Restart action did not stop the older service')
    wait_for(lambda:ctl('workspaces',check=False).get('connected'),'Replacement service not connected')
    wait_for(lambda:current().get('path')==str(red),'Restart lost the current wallpaper')
    time.sleep(.5);shot('unnamed-ready')
    sp.run([str(args.umbriel),'msg','workspace-switch','--index','2'],env=env,check=True,stdout=sp.DEVNULL)
    wait_for(lambda:current().get('path')==str(blue),'Assignment to unnamed workspace was not applied')
    # Back to the app: workspace events must update automatically, with no Refresh click.
    sp.run([str(args.umbriel),'msg','workspace-switch','--index','1'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('unnamed-live')
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
finally:
    # The replacement daemon is detached; terminate only the peer of our private socket.
    try:
        import struct,signal
        with socket.socket(socket.AF_UNIX) as sock:
            sock.connect(str(RUNTIME/'ballpaper.sock'))
            pid,uid,gid=struct.unpack('3i',sock.getsockopt(socket.SOL_SOCKET,socket.SO_PEERCRED,12))
            if uid==os.getuid():os.kill(pid,signal.SIGTERM)
    except OSError:pass
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
