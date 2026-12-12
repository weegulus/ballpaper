#!/usr/bin/env python3
"""Pointer colour selection, theme checkbox, all border profiles and live updates."""
from settings_io import read_data, write_data
import json, os, subprocess as sp, time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1',
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK'):env.pop(key,None)
config=ARTIFACTS/'config/ballpaper/layer.toml'
palette_path=ARTIFACTS/'state/ballpaper/palette.json'
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','100'],env=env,check=True)
def point(command):
    pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok';time.sleep(.10)
def move(x,y):point(f'move {x} {y} 1000 760')
def click(x,y):move(x,y);point('click')
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def frame():return sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env).split(b'\n',3)[3]
def pixel(x,y):return tuple(frame()[(y*1000+x)*3:(y*1000+x)*3+3])
def save():
    keys('-M','ctrl','s','-m','ctrl');return read_data(config)
def open_border(view,row):keys('-k',str(view),*(['-k','Down']*row),'-k','Right')
def theme_colour():return pixel(235,289)  # Primary swatch interior.
try:
    for i in range(12):png(LIBRARY/f'{i:02d}.png',320,180,lambda x,y:(30,70,90))
    palette=dict(generator='hellwal',mode='dark',colors={f'color{i}':{mode:dict(color='#f0a060' if i==4 else '#152030' if i==0 else '#dde0e8') for mode in ('dark','light')} for i in range(16)})
    palette_path.parent.mkdir(parents=True);write_data(palette_path, palette)
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1000x760\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Sway failed')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    app=start([str(BIN/'ballpaper'),'--settings','--directory',str(LIBRARY)],env,'editor');time.sleep(1)
    pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    open_border(1,6);shot('custom-colour-picker')
    click(952,372);move(500,340);point('down');move(650,320);point('up');shot('custom-colour-chosen')
    click(850,718);custom=save()['border_color'];assert custom!='#ffffff' and len(custom)==7
    # Cancel keeps the previous colour, even after a drag.
    open_border(1,6);click(450,430);click(260,718);assert save()['border_color']==custom
    for view,row,name in [(1,6,'slices'),(2,9,'depth'),(3,7,'wall'),(4,6,'hex'),(5,9,'sandy'),(6,9,'hand'),(7,8,'collection'),(8,13,'fan')]:
        open_border(view,row);click(300,198);shot('theme-colour-'+name)
        click(850,718);state=save();profile=state if view==1 else state['layouts'][name]
        assert profile['border_theme_role']=='primary',(name,profile)
    open_border(8,13);first=theme_colour()
    palette['colors']['color4']['dark']['color']='#70ddff';write_data(palette_path, palette)
    wait_for(lambda:theme_colour()!=first,'Theme swatch did not follow a palette change')
    updated=theme_colour();shot('theme-colour-updated');click(850,718);save()
    # Preserve an explicit custom choice while unlinking just one profile.
    open_border(1,6);click(300,198);click(850,718);state=save()
    assert state['border_theme_role']=='' and state['border_color']==custom
    assert state['layouts']['fan']['border_theme_role']=='primary'
    # Reopen and check the linked role is retained; make a visible border for pixel tests.
    stop(app);state['border_width']=6;state['layouts']['fan'].update(border_width=6,fan_gap_px=12,focus_x_percent=50,focus_y_percent=100)
    write_data(config, state)
    app=start([str(BIN/'ballpaper'),'--layer','--view','fan'],env,'layer');time.sleep(1)
    colour=bytes(updated)
    wait_for(lambda:frame().count(colour)>30,'Real layer did not render its theme border')
    before=frame();palette['colors']['color4']['dark']['color']='#ff99cc';write_data(palette_path, palette)
    wait_for(lambda:frame().count(colour)<10,'Open layer did not refresh its linked border')
    shot('theme-colour-live-layer');keys('-k','Escape');wait_for(lambda:app.poll() is not None,'Layer did not close')
    app=start([str(BIN/'ballpaper'),'--settings','--directory',str(LIBRARY)],env,'reopened');time.sleep(.8)
    open_border(8,13);assert save()['layouts']['fan']['border_theme_role']=='primary'
    open_border(1,6)
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('compact-colour-picker');move(450,350);point('wheel 4');shot('compact-colour-picker-scrolled')
    click(630,500);save()
    stop(app)
    app=start([str(BIN/'ballpaper'),'--view','slices','--windowed','--directory',str(LIBRARY)],env,'main-slices')
    custom_rgb=bytes.fromhex(custom[1:])
    wait_for(lambda:frame().count(custom_rgb)>30,'Main Slices view did not use its saved border colour')
    shot('custom-border-main-slices')
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
