#!/usr/bin/env python3
"""Aim a narrow corner fan visually, then check the real layer and saved profile."""
from settings_io import read_data, write_data
import json, math, os, subprocess as sp, time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',
         LIBGL_ALWAYS_SOFTWARE='1',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK'):env.pop(key,None)
config=ARTIFACTS/'config/ballpaper/layer.toml'
green=(40,210,70)
def keys(*args):sp.run(['wtype','-s','150',*args,'-s','100'],env=env,check=True)
def point(command):
    pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok';time.sleep(.12)
def move(x,y):point(f'move {x} {y} 1000 760')
def click(x,y):move(x,y);point('click')
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def save():
    keys('-M','ctrl','s','-m','ctrl');return read_data(config)['layouts']['fan']
def pixel(x,y):
    raw=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env).split(b'\n',3)[3]
    return tuple(raw[(y*1000+x)*3:(y*1000+x)*3+3])
try:
    for i in range(16):png(LIBRARY/f'{i:02d}.png',320,180,lambda x,y:green)
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1000x760\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Sway failed')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    app=start([str(BIN/'ballpaper'),'--settings','--view','fan','--directory',str(LIBRARY)],env,'editor');time.sleep(1)
    pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    # Miniature is 342x260, centred at x593, y408. Place its origin at top left.
    click(423,279);origin=save()
    assert origin['focus_x_percent']<1 and origin['focus_y_percent']<1
    click(880,198);click(453,400)  # A roughly 60 degree opening.
    before=save();click(500,198)  # Aim fan.
    move(600,380);point('down');move(700,485);point('up')
    aimed=save()
    expected=math.degrees(math.atan2(700-423,-(485-279)))
    assert abs(aimed['fan_rotation_degrees']-expected)<.5,aimed
    for key in ('focus_x_percent','focus_y_percent','fan_spread_degrees','height_percent'):
        assert aimed[key]==before[key],key
    assert 58<aimed['fan_spread_degrees']<62
    shot('fan-aim-editor')
    click(850,718)  # Save & try layer.
    wait_for(lambda:pixel(810,605)==green,'The real layer did not point toward the chosen target')
    assert pixel(50,700)!=green,'Narrow fan still covered the opposite direction'
    shot('fan-aim-layer');keys('-k','Escape');time.sleep(.4)
    stop(app)
    app=start([str(BIN/'ballpaper'),'--settings','--view','fan','--directory',str(LIBRARY)],env,'reopened');time.sleep(.8)
    assert save()==aimed,'Aim did not survive restart'
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);click(390,198);shot('fan-aim-compact')
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
