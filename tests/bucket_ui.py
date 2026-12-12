#!/usr/bin/env python3
"""Select wallpapers and manage collections through separate native UI pages."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER=os.environ.get('WLR_RENDERER','gles2'),LIBGL_ALWAYS_SOFTWARE='1')
for k in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','DBUS_SESSION_BUS_ADDRESS'):env.pop(k,None)
def keys(*args):sp.run(['wtype','-s','120',*args,'-s','150'],env=env,check=True)
def config():return read_data(ARTIFACTS/'config/ballpaper/buckets.toml')
def bucket(name):return next((b for b in config()['buckets'].values() if b['name']==name),None)
def pointer(command):
    driver.stdin.write(command+'\n');driver.stdin.flush();assert driver.stdout.readline().strip()=='ok';time.sleep(.15)
def click(x,y):pointer(f'move {x} {y} 1280 800');pointer('click')
def shot(name):sp.run(['grim',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
try:
    for name,color in [('a',(220,40,30)),('b',(30,210,70)),('c',(30,70,220))]:png(LIBRARY/(name+'.png'),96,64,lambda x,y,c=color:c)
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x800\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY),'--windowed'],env,'app');time.sleep(1)
    driver=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(driver);assert driver.stdout.readline().strip()=='ready'
    click(1060,190);time.sleep(.3)  # Select mode, with visible card checkboxes.
    click(270,752);shot('library-selection')
    keys('b');keys('n');keys('Nature','-k','Return')
    wait_for(lambda:bucket('Nature') is not None,'Bucket was not created')
    click(1000,316);wait_for(lambda:len(bucket('Nature')['members'])==3,'Selected wallpapers were not added')
    click(1100,264);keys('-k','End','-k','Return')
    wait_for(lambda:bucket('Nature').get('picker_view')=='fan','Bucket style dropdown failed')
    shot('buckets-wide')
    keys('n');keys('Shared','-k','Return');click(1000,316)
    time.sleep(.3);click(270,752);keys('b');click(1000,316)
    wait_for(lambda:len(bucket('Shared')['members'])==3,'Overlapping bucket membership failed')
    click(1100,264);keys('-k','Home','-k','Down','-k','Down','-k','Down','-k','Return')
    wait_for(lambda:bucket('Shared').get('picker_view')=='wall','Second bucket style failed')
    assert bucket('Nature')['picker_view']=='fan'
    click(350,210);wait_for(lambda:config()['buckets'][config()['active_bucket']]['name']=='Shared','Active bucket did not save')
    click(75,269);shot('schedule-wide')
    # All, Nature, Shared: scroll to the third card and edit its inline fields.
    keys('-k','Page_Down','-k','Page_Down')
    click(412,646);keys('1','-k','Tab','0','-k','Tab','0','-k','Return')
    wait_for(lambda:bucket('Shared')['interval_seconds']==3600,'Inline timer fields failed')
    click(600,690);keys('-k','Down','-k','Return')
    wait_for(lambda:bucket('Shared')['order']=='name','Order dropdown failed')
    shot('schedule-edited')
    click(75,233);time.sleep(.3);shot('workspaces-empty')
    click(75,197);click(1190,486)
    wait_for(lambda:len(bucket('Shared')['members'])==2,'Remove membership failed')
    assert len(bucket('Nature')['members'])==3 and len(list(LIBRARY.glob('*.png')))==3
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('buckets-compact');keys('-k','Page_Down');shot('buckets-compact-bottom')
    keys('-k','Escape','-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'App did not close')
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
except Exception:
    shot('failure');raise
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
