#!/usr/bin/env python3
"""Exercise native sliders, keyboard-accessible dropdowns and preview sizing."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1')
for k in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','UMBRIEL_SOCKET','DBUS_SESSION_BUS_ADDRESS'):env.pop(k,None)
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','150'],env=env,check=True)
def pointer(command):
    driver.stdin.write(command+'\n');driver.stdin.flush();assert driver.stdout.readline().strip()=='ok';time.sleep(.15)
def move(x,y):pointer(f'move {x} {y} 1280 800')
def click(x,y):move(x,y);pointer('click')
def shot(name):sp.run(['grim',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def save():
    keys('-M','ctrl','s','-m','ctrl')
    return read_data(ARTIFACTS/'config/ballpaper/layer.toml')['layouts']['depth']
def bottom():move(900,500);pointer('wheel 100')
try:
    for i in range(8):png(LIBRARY/f'{i}.png',96,64,lambda x,y,i=i:((i*30+x)%256,(y*3)%256,140))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x800\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    app=start([str(BIN/'ballpaper'),'--settings','--directory',str(LIBRARY)],env,'app');time.sleep(1)
    driver=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(driver);assert driver.stdout.readline().strip()=='ready'
    keys('2');click(1170,145);before=save();shot('sliders-top')
    # Drag the single card-size slider; height must track width.
    move(750,560);pointer('down');move(850,560);pointer('up')
    sized=save()
    assert sized['card_width_percent']!=before['card_width_percent'], 'Size slider did not respond to dragging'
    assert abs(sized['card_height_percent']/sized['card_width_percent']-before['card_height_percent']/before['card_width_percent'])<.001
    click(1100,430);shot('sizing-dropdown');keys('-k','Down','-k','Return')
    assert save()['independent_card_size'], 'Independent dimensions dropdown failed'
    shot('independent-card-sliders')
    bottom();shot('preview-match')
    click(1100,610);shot('preview-mode-dropdown');keys('-k','End','-k','Return');bottom();shot('preview-fixed')
    fixed=save();assert fixed['separate_preview'] and fixed['preview_aspect']=='display'
    click(1100,510);keys('-k','Home','-k','Down','-k','Down','-k','Return')
    assert save()['preview_aspect']=='16:10', 'Aspect ratio dropdown failed'
    click(800,642);resized=save()
    assert resized['preview_width_percent']!=fixed['preview_width_percent'], 'Preview size slider did not respond'
    assert abs(resized['preview_height_percent']/resized['preview_width_percent']-fixed['preview_height_percent']/fixed['preview_width_percent'])<.001
    click(1100,410);keys('-k','Home','-k','Down','-k','Return');bottom();shot('preview-free')
    free=save();assert free['separate_preview'] and free['preview_aspect']=='free'
    click(650,542);changed=save();assert changed['preview_width_percent']!=free['preview_width_percent'] and changed['preview_height_percent']==free['preview_height_percent']
    click(1100,410);keys('-k','Home','-k','Return');assert not save()['separate_preview']
    # The same dropdowns remain usable at the minimum window size.
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('controls-compact')
    keys('-k','F3');shot('appearance-sliders')
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
except Exception:
    shot('failure');raise
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
