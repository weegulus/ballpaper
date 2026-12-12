#!/usr/bin/env python3
"""Private Wayland test for picker libraries, visual placement and custom effects."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),
         XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1',
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE'):env.pop(key,None)
settings=ARTIFACTS/'config/ballpaper'
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','80'],env=env,check=True)
def point(command):
    pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok';time.sleep(.12)
def move(x,y):point(f'move {x} {y} 1000 760')
def click(x,y):move(x,y);point('click')
def shot(name):
    time.sleep(.2);sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def save_layer():
    keys('-M','ctrl','s','-m','ctrl');return read_data(settings/'layer.toml')
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def settled(path):
    row=ctl('status')['outputs'][0];return not row['pending'] and row['current'] and row['current']['path']==str(path)
try:
    red=LIBRARY/'red.png';blue=LIBRARY/'blue.png'
    png(red,320,180,lambda x,y:(230,40,50));png(blue,320,180,lambda x,y:(35,95,210))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1000x760\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Sway failed')
    env['SWAYSOCK']=str(wait_for(lambda:next(RUNTIME.glob('sway-ipc.*.sock'),None),'Sway IPC failed'))
    app=start([str(BIN/'ballpaper'),'--settings','--directory',str(LIBRARY)],env,'app');time.sleep(.7)
    pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    shot('picker-library');click(300,210);shot('picker-slices-editor')
    # A 1000x760 screen is drawn as 342x260 at x422, y278.
    click(550,198);click(593,460)
    state=save_layer();assert 38<state['height_percent']<42,state['height_percent']
    click(280,198);click(593,486)
    state=save_layer();assert state['position_percent']>97,state['position_percent']
    click(820,198);move(500,400);point('down');move(696,400);point('up')
    state=save_layer();assert 20<state['angle']<23,state['angle'];shot('picker-slices-placed')
    keys('-k','8');click(508,382)
    state=save_layer();fan=state['layouts']['fan']
    assert 24<fan['focus_x_percent']<26 and 39<fan['focus_y_percent']<41,fan
    shot('picker-fan-focus')
    keys('-k','2');click(680,198);click(696,499)
    state=save_layer();depth=state['layouts']['depth']
    assert 59<depth['card_width_percent']<62 and 69<depth['card_height_percent']<72,depth
    assert state['layouts']['wall']['height_percent']==100
    shot('picker-card-size');click(900,145);shot('picker-fine-controls')
    keys('-k','F4');shot('effect-library')
    keys('-M','ctrl','f','-m','ctrl','crossfade','-k','Return');shot('effect-search')
    click(350,250);keys('-M','ctrl','s','-m','ctrl')
    assert read_data(settings/'transitions.toml')['effect']=='crossfade'
    click(280,98)
    move(400,250);time.sleep(.4);shot('effect-hover-preview')
    click(540,383);library=read_data(settings/'effects.toml');assert 'instant' in library['hidden']
    click(270,145);shot('effect-add');click(540,383)
    assert 'instant' not in read_data(settings/'effects.toml')['hidden']
    # Leaving the import form must release its text input for the folder editor.
    click(890,145);keys('-M','ctrl','l','-m','ctrl',str(LIBRARY),'-k','Return')
    keys('-k','F4');time.sleep(.3)
    # Shader compile failure must leave the library unchanged and the UI usable.
    invalid=ARTIFACTS/'invalid.glsl';invalid.write_text('vec4 transition(vec2 p) { THIS_IS_NOT_GLSL; }')
    before=(settings/'effects.toml').read_bytes()
    click(890,145);keys(str(invalid),'-k','Return');shot('effect-import-error')
    assert app.poll() is None and (settings/'effects.toml').read_bytes()==before
    custom=ARTIFACTS/'custom.json'
    write_data(custom, dict(format='ballpaper-effect',version=1,name='Test curtain',description='A test effect with a green centre stage.',duration_ms=2000,
         shader='vec4 transition(vec2 p) { return vec4(0.0, 1.0, 0.0, 1.0); }'))
    keys('-M','ctrl','a','-m','ctrl',str(custom),'-k','Return');shot('effect-imported-editor')
    keys('-M','ctrl','s','-m','ctrl')
    saved=read_data(settings/'transitions.toml');effect_id=saved['effect'];assert effect_id.startswith('custom-'),saved
    library=read_data(settings/'effects.toml');assert library['custom'][0]['name']=='Test curtain'
    # Apply through the daemon; a screenshot must contain the imported shader's output.
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon failed')
    ctl('apply',red);wait_for(lambda:settled(red),'First wallpaper did not apply')
    ctl('apply',blue)
    def custom_visible():
        raw=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env).split(b'\n',3)[3]
        pixel=tuple(raw[(380*1000+500)*3:(380*1000+500)*3+3]);return pixel[1]>230 and pixel[0]<20 and pixel[2]<20
    wait_for(custom_visible,'Imported shader did not render on the desktop',timeout=5);shot('custom-effect-desktop')
    wait_for(lambda:settled(blue),'Custom effect did not complete')
    time.sleep(2.5)
    # Hide and restore the imported effect; the saved default must remain valid.
    click(280,98);move(700,450);point('wheel 100');shot('effect-custom-in-library')
    # At the bottom, the single custom tile is the left card in the last row.
    click(540,625)
    library=read_data(settings/'effects.toml');assert effect_id in library['hidden'],library['hidden']
    assert read_data(settings/'transitions.toml')['effect']==effect_id
    click(270,145);click(540,383)
    assert effect_id not in read_data(settings/'effects.toml')['hidden']
    # Minimum-size layouts: the editor and libraries still scroll with fixed actions.
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    keys('-k','F2');shot('compact-picker-library');keys('-k','8');shot('compact-placement-top')
    keys('-k','Page_Down');shot('compact-placement-scrolled')
    keys('-k','F4');shot('compact-effect-library');keys('-k','Page_Down');shot('compact-effect-library-scrolled')
    stop(app)
    app=start([str(BIN/'ballpaper'),'--effects','--directory',str(LIBRARY)],env,'reopened');time.sleep(.7)
    assert read_data(settings/'transitions.toml')['effect']==effect_id
    keys('-k','Return','-M','ctrl','s','-m','ctrl')
    assert read_data(settings/'transitions.toml')['effect']==effect_id
    shot('effect-reopened');print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
