#!/usr/bin/env python3
"""Buckets, automatic rotation and workspace routing in an isolated Umbriel session."""
from settings_io import read_data, write_data
import argparse
import json
import os
import socket
import subprocess as sp
import time
from pathlib import Path
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs
parser=argparse.ArgumentParser();parser.add_argument('--umbriel',type=Path,required=True);args=parser.parse_args()
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='2',
         WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1',DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for k in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(k,None)
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def msg(command):
    with socket.socket(socket.AF_UNIX) as sock:
        sock.settimeout(3);sock.connect(env['UMBRIEL_SOCKET']);sock.sendall(json.dumps(command).encode()+b'\n')
        result=json.loads(sock.makefile().readline());assert 'err' not in result,result;return result['ok']
def switch(name):sp.run([str(args.umbriel),'msg','workspace-switch',name],env=env,check=True,stdout=sp.DEVNULL)
def row(output='HEADLESS-1'):return next(r for r in ctl('status')['outputs'] if r['name']==output)
def current(output='HEADLESS-1'):return (row(output).get('current') or {}).get('path')
def pixel(output):
    data=sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env)
    _,size,_,pixels=data.split(b'\n',3);w,h=map(int,size.split());return tuple(pixels[(20*w+20)*3:(20*w+20)*3+3])
try:
    red=LIBRARY/'a-red.png';green=LIBRARY/'b-green.png';blue=LIBRARY/'c-blue.png'
    for path,color in [(red,(220,40,30)),(green,(30,210,70)),(blue,(30,70,220))]:png(path,96,64,lambda x,y,c=color:c)
    prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
    write_data(prefs/'transitions.toml', dict(effect='instant'))
    conf=ARTIFACTS/'umbriel.toml';conf.write_text('''[general]
xwayland = false
show_cheatsheet = false
autostart = []
[animation]
enabled = false
[output.HEADLESS-1]
mode = "1280x800"
workspaces = ["1", "2"]
[output.HEADLESS-2]
mode = "1280x800"
workspaces = 2
''')
    start([str(args.umbriel),'-c',str(conf)],env,'umbriel')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No Umbriel display')
    env['UMBRIEL_SOCKET']=str(RUNTIME/('umbriel-'+env['WAYLAND_DISPLAY']+'.sock'))
    wait_for(lambda:Path(env['UMBRIEL_SOCKET']).exists(),'No Umbriel IPC')
    daemon=start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    wait_for(lambda:ctl('workspaces')['connected'],'Workspace subscription failed')
    ctl('buckets','directory',LIBRARY)
    # The catch-all rotates without any user-created bucket or open picker.
    ctl('buckets','rotation','all',2,'name')
    wait_for(lambda:current()==str(red),'Catch-all did not start rotation')
    wait_for(lambda:current()==str(green),'Catch-all did not advance in name order')
    ctl('rotation','pause');paused=current();time.sleep(2.5);assert current()==paused,'Paused rotation advanced'
    ctl('buckets','rotation','all',0)
    ctl('workspaces','enable')
    ctl('buckets','create','Work');ctl('buckets','create','Shared')
    ctl('buckets','add','Work',red,green);ctl('buckets','add','Shared',red,blue)
    ctl('workspaces','assign-bucket','1','Work');ctl('workspaces','assign-image','2',blue)
    ctl('workspaces','assign-image','1',green,'--output','HEADLESS-2')
    ctl('buckets','rotation','Work',0,'name')
    ctl('rotation','resume');switch('1')
    wait_for(lambda:current() in (str(red),str(green)),'Workspace bucket did not apply')
    wait_for(lambda:current('HEADLESS-2')==str(green),'Second output used first output workspace')
    ctl('apply',red,'--output','HEADLESS-1');wait_for(lambda:current()==str(red),'Manual workspace selection failed')
    ctl('rotation','pause','HEADLESS-1')
    switch('2');wait_for(lambda:current()==str(blue),'Pausing rotation blocked the fixed workspace assignment')
    wait_for(lambda:pixel('HEADLESS-1')==(30,70,220),'Workspace fade did not settle on its wallpaper')
    assert pixel('HEADLESS-2')==(30,210,70),'Workspace switch changed the other output'
    switch('1');wait_for(lambda:current()==str(red),'Returning to workspace lost its selected wallpaper')
    ctl('rotation','resume','HEADLESS-1')
    # Global numeric names must follow the same workspace to another output.
    work_id=next(w['id'] for w in ctl('workspaces')['workspaces'] if w['named'] and w['name']=='1')
    sp.run([str(args.umbriel),'msg','workspace-move-to-output','HEADLESS-2','1'],env=env,check=True,stdout=sp.DEVNULL)
    switch('1');wait_for(lambda:current('HEADLESS-2')==str(red),'Numeric named workspace lost its wallpaper after moving')
    assert next(w for w in ctl('workspaces')['workspaces'] if w['id']==work_id)['output']=='HEADLESS-2'
    sp.run([str(args.umbriel),'msg','workspace-move-to-output','HEADLESS-1','1'],env=env,check=True,stdout=sp.DEVNULL)
    switch('1');wait_for(lambda:current()==str(red),'Named workspace did not recover on its original output')
    wait_for(lambda:current('HEADLESS-2')==str(green),'Second display did not restore its own workspace')
    # An unnamed workspace uses its stable ws-* ID, including adoption by a global output.
    anonymous=next(w for w in ctl('workspaces')['workspaces'] if w['output']=='HEADLESS-2' and w['active'])
    assert not anonymous['named'] and anonymous['id'].startswith('ws-'), anonymous
    sp.run([str(args.umbriel),'msg','workspace-move-to-output','HEADLESS-1','--index',str(anonymous['index']),'--output','HEADLESS-2'],env=env,check=True,stdout=sp.DEVNULL)
    moved=wait_for(lambda:next((w for w in ctl('workspaces')['workspaces'] if w['id']==anonymous['id'] and w['output']=='HEADLESS-1'),None),'Unnamed workspace identity did not move')
    switch(moved['name']);wait_for(lambda:current()==str(green),'Moved unnamed workspace lost its fixed wallpaper')
    sp.run([str(args.umbriel),'msg','workspace-move-to-output','HEADLESS-2',moved['name']],env=env,check=True,stdout=sp.DEVNULL)
    switch('1');wait_for(lambda:current()==str(red),'Returning after anonymous workspace move failed')
    ctl('buckets','rotation','Work',2,'name');wait_for(lambda:current()==str(green),'Assigned bucket timer did not advance')
    ctl('buckets','rotation','Work',0)
    switch('2');wait_for(lambda:current()==str(blue),'Could not return to fixed workspace')
    # Restart restores both active assignments and per-workspace memory.
    stop(daemon);wait_for(lambda:not (RUNTIME/'ballpaper.sock').exists(),'Daemon socket remained after stop')
    daemon=start([str(BIN/'ballpaperd')],env,'restarted-daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon did not restart')
    wait_for(lambda:ctl('workspaces')['connected'],'Restart lost workspace subscription')
    wait_for(lambda:current()==str(blue),'Restart lost fixed assignment')
    switch('1');wait_for(lambda:current()==str(green),'Restart lost hidden workspace selection')
    # Active workspace bucket overrides the global bucket for the layer picker.
    ctl('buckets','activate','Shared');ctl('buckets','remove','Work',red)
    ctl('buckets','picker','Work','fan');ctl('buckets','picker','Shared','hex')
    layer=start([str(BIN/'ballpaper'),'--layer','--directory',str(LIBRARY),'--output','HEADLESS-1'],env,'bucket-layer')
    time.sleep(1.5)
    # G cycles from this workspace's Fan style to Slices and saves only Work.
    sp.run(['wtype','-s','150','g','-s','200','-k','Return'],env=env,check=True)
    wait_for(lambda:layer.poll() is not None,'Layer picker did not close',timeout=20)
    assert layer.returncode==0 and current()==str(green),'Layer picker ignored workspace bucket'
    saved=ctl('buckets','list')['buckets']
    assert next(b for b in saved.values() if b['name']=='Work')['picker_view']=='slices','Layer did not remember its workspace bucket style'
    assert next(b for b in saved.values() if b['name']=='Shared')['picker_view']=='hex','Layer changed the global active bucket style'
    # Empty buckets and absent files retain the last good wallpaper with a useful error.
    ctl('buckets','remove','Work',green)
    wait_for(lambda:'no available wallpapers' in row()['error'],'Empty bucket not reported')
    assert current()==str(green),'Empty bucket cleared the wallpaper'
    ctl('buckets','add','Work',red,green)
    wait_for(lambda:not row()['error'],'Refilled bucket did not recover')
    ctl('buckets','rotation','Work',1,'shuffle')
    ctl('stop','HEADLESS-1');time.sleep(2)
    assert not row()['running'],'Stop immediately restarted automatic wallpaper'
    ctl('rotation','resume','HEADLESS-1');wait_for(lambda:row()['running'],'Resume did not recover a stopped output')
    sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/'workspace-wallpaper.png')],env=env,check=True)
    ctl('rotation','pause')
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'workspace-ui');time.sleep(1)
    sp.run(['wtype','-s','150','b','-s','250'],env=env,check=True)
    driver=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(driver);assert driver.stdout.readline().strip()=='ready'
    for command in ['move 75 233 1280 800','click']:
        driver.stdin.write(command+'\n');driver.stdin.flush();assert driver.stdout.readline().strip()=='ok';time.sleep(.2)
    time.sleep(.5)
    assert app.poll() is None,'Workspace UI crashed'
    sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/'workspace-assignments.png')],env=env,check=True)
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
except Exception:
    try:print('Status:',ctl('status'),flush=True)
    except Exception:pass
    raise
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
