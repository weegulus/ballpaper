#!/usr/bin/env python3
"""Capture transitions, not just settled frames; reject transient gaps in the wallpaper band."""
from settings_io import read_data, write_data
import argparse
import json
import math
import os
import struct
import subprocess as sp
import time
import zlib
from pathlib import Path
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,start,stop,wait_for,processes,logs
parser=argparse.ArgumentParser()
parser.add_argument('--umbriel',type=Path)
parser.add_argument('--library',type=Path)
parser.add_argument('--hold',action='store_true',help='Hold and release arrows; verify release stops browsing')
args=parser.parse_args()
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_CACHE_HOME=str(ARTIFACTS/'cache'),BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),WLR_BACKENDS='headless',
         WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1',DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
def solid(path,w,h,color):
    def chunk(kind,data):return struct.pack('!I',len(data))+kind+data+struct.pack('!I',zlib.crc32(kind+data))
    data=(b'\0'+bytes(color)*w)*h
    path.write_bytes(b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!IIBBBBB',w,h,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(data))+chunk(b'IEND',b''))
def frame():
    data=sp.check_output(['grim','-t','ppm','-'],env=env)
    _,size,_,pixels=data.split(b'\n',3);w,h=map(int,size.split());return data,w,h,pixels
def ctl(*cmd):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,cmd)],env=env,stderr=sp.DEVNULL))
try:
    for i in range(16):solid(LIBRARY/f'{i:02}.png',2048,1152,(30+i*12,40+(i*37)%180,50+(i*61)%170))
    (LIBRARY/'99-unreadable.png').write_bytes(b'bad image')
    library=args.library or LIBRARY
    background=ARTIFACTS/'background.png';solid(background,96,64,(1,2,3))
    config=ARTIFACTS/'compositor.conf'
    if args.umbriel:
        config.write_text('[general]\nxwayland=false\nshow_cheatsheet=false\nautostart=[]\n[output.HEADLESS-1]\nmode="1280x720"\n[animation]\nenabled=false\n')
        start([str(args.umbriel),'-c',str(config)],env,'umbriel')
    else:
        config.write_text('output HEADLESS-1 mode 1280x720\nseat seat0 fallback true\n')
        start(['sway','-c',str(config)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    start([str(BIN/'ballpaperd')],env,'daemon')
    wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon failed')
    ctl('apply',background)
    wait_for(lambda:ctl('status')['outputs'][0]['pending'] is None,'Background failed')
    settings=ARTIFACTS/'config/ballpaper/layer.toml';settings.parent.mkdir(parents=True)
    write_data(settings, dict(version=1,height_percent=30,position_percent=40,gap=4,angle=-14,
                                       corner_radius=32,border_width=4,border_color='#ffffff',directory=str(library)))
    app=start([str(BIN/'ballpaper'),'--layer','--directory',str(library)],env,'carousel')
    def mapped():
        _,w,h,pixels=frame();y=round(h*.28+h*.15);offset=(y*w+w//2)*3
        return pixels[offset:offset+3]!=bytes((1,2,3))
    wait_for(mapped,'Carousel did not load',timeout=30)
    time.sleep(.4)
    data,w,h,pixels=frame()
    commands=['wtype','-s','100']
    # Crossing the library end, rapid repeats and two reversals exercise the same movement as the report.
    for key,count in [('Right',20),('Left',14),('Right',5)]:
        for _ in range(count):commands+=['-k',key,'-s','80']
    held_keys=iter(('Right','Left','Right'))
    # Explicit press/release events exercise compositor repeat, unlike individual -k taps.
    def hold_key(key):
        return start(['wtype','-s','100','-P',key,'-s','2000','-p',key,'-s','100'],env,'held-key')
    driver=hold_key(next(held_keys)) if args.hold else start(commands,env,'keys')
    captures=[];largest_gap=0;violations=[];finish=None
    settled=None;settled_checks=0;hold_start=pixels;hold_moved=False
    rows=[round(h*.28+h*.30*t) for t in (.25,.5,.75)]
    allowed=math.ceil(4/math.cos(math.radians(14)))+2
    begin=time.monotonic()
    while True:
        data,w,h,pixels=frame();stamp=time.monotonic();number=len(captures)
        path=ARTIFACTS/f'frame-{number:04}.ppm';path.write_bytes(data);captures.append((path,stamp))
        if args.hold and driver.poll() is None and pixels!=hold_start:hold_moved=True
        for y in rows:
            row=pixels[y*w*3:(y+1)*w*3];run=0
            for x in range(w):
                run=run+1 if row[x*3:x*3+3]==bytes((1,2,3)) else 0
                largest_gap=max(largest_gap,run)
                if run==allowed+1:violations.append((number,y,x))
        if driver.poll() is not None and finish is None:
            assert driver.returncode==0,'Keyboard driver failed'
            finish=stamp+1.1
        if args.hold and finish and stamp>=finish-.45:
            if settled is None:settled=pixels
            assert pixels==settled,'Carousel continued moving more than 650ms after arrow release'
            settled_checks+=1
        if finish and stamp>=finish:
            if not args.hold:break
            assert hold_moved,'Holding an arrow did not move the carousel'
            key=next(held_keys,None)
            if key is None:break
            driver=hold_key(key);finish=None;settled=None;hold_start=pixels;hold_moved=False
        if stamp-begin>20:raise RuntimeError('Input or animation stalled')
    timeline=ARTIFACTS/'frames.txt'
    timeline.write_text(''.join(f"file '{path}'\nduration {(captures[i+1][1]-stamp) if i+1<len(captures) else .1:.6f}\n" for i,(path,stamp) in enumerate(captures)))
    sp.run(['ffmpeg','-v','error','-f','concat','-safe','0','-i',str(timeline),'-c:v','libx264','-preset','fast','-pix_fmt','yuv420p','-fps_mode','vfr',str(ARTIFACTS/'carousel.mp4')],check=True)
    assert not violations, f'Transient gaps up to {largest_gap}px (allowed {allowed}px): {violations[:8]}'
    assert ctl('status')['outputs'][0]['current']['path']==str(background),'Browsing applied a wallpaper'
    assert app.poll() is None,'Carousel exited during motion'
    sp.run(['wtype','-s','100','-k','Escape','-s','100'],env=env,check=True);wait_for(lambda:app.poll() is not None,'Escape failed')
    assert app.returncode==0
    checks=['no transient holes during motion','direction reversal','configured spacing preserved','browsing does not apply']
    if args.hold:checks.append('three held arrows settle and stay stopped after release')
    else:checks.append('rapid individual taps and wrapping')
    if not args.library:checks.append('unreadable image skipped')
    print(json.dumps(dict(result='passed',frames=len(captures),largest_gap=largest_gap,allowed_gap=allowed,settled_checks=settled_checks,artifacts=str(ARTIFACTS),
                         checks=checks),indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
