#!/usr/bin/env python3
"""Capture Sand Collapse's opening and catch full-width horizontal release seams."""
from settings_io import read_data, write_data
import argparse
import json
from pathlib import Path
import os
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

parser=argparse.ArgumentParser()
parser.add_argument('--umbriel',type=Path)
parser.add_argument('--size',default='1440x1000')
args=parser.parse_args()

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_STATE_HOME=str(ARTIFACTS/'state'),
           XDG_CONFIG_HOME=str(ARTIFACTS/'config'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='gles2',
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ: env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
settings=ARTIFACTS/'config/ballpaper/transitions.toml';settings.parent.mkdir(parents=True)
red,blue=(230,40,50),(35,95,210)
width,height=map(int,args.size.split('x'))

def configure(effect,duration):
    write_data(settings, dict(version=1,effect=effect,direction='down',duration_ms=duration,preview_interval_ms=1000))
def ctl(*cmd): return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,cmd)],env=env))
def capture():
    data=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
    return data,data.split(b'\n',3)[3]
def center(pixels): return tuple(pixels[(height//2*width+width//2)*3: (height//2*width+width//2)*3+3])
def save(name,data):
    path=ARTIFACTS/(name+'.ppm');path.write_bytes(data)
    sp.run(['ffmpeg','-v','error','-y','-i',str(path),str(path.with_suffix('.png'))],check=True)
    path.unlink()
try:
    for name,color in [('old',red),('new',blue)]:png(LIBRARY/(name+'.png'),320,180,lambda x,y,c=color:c)
    config=ARTIFACTS/'compositor.conf'
    if args.umbriel:
        config.write_text(f'[general]\nxwayland=false\nshow_cheatsheet=false\nautostart=[]\n[output.HEADLESS-1]\nmode="{width}x{height}"\n[animation]\nenabled=false\n')
        start([str(args.umbriel),'-c',str(config)],env,'umbriel')
    else:
        config.write_text(f'output HEADLESS-1 mode {width}x{height}\nseat seat0 fallback true\n')
        start(['sway','-c',str(config)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    start([str(BIN/'ballpaperd')],env,'daemon')
    wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon failed')
    configure('instant',100);ctl('apply',LIBRARY/'new.png')
    wait_for(lambda:center(capture()[1])==blue,'Baseline failed')
    configure('workspace-sand-collapse',100);ctl('apply',LIBRARY/'old.png')
    wait_for(lambda:center(capture()[1])==red,'Shader warmup failed');time.sleep(.2)
    configure('workspace-sand-collapse',5000);ctl('apply',LIBRARY/'new.png')
    begin=time.monotonic();worst=(0,None,None);frames=[];captured=[]
    while time.monotonic()-begin<2.2:
        data,pixels=capture();elapsed=time.monotonic()-begin
        coverage=[pixels[y*width*3:(y+1)*width*3].count(bytes(blue))/width for y in range(height)]
        # Average across a grain's footprint: isolated particle gaps are expected,
        # but a release seam remains a coherent strip over several adjacent rows.
        smooth=[sum(coverage[y-2:y+3])/5 for y in range(2,height-2)]
        # Ignore the outer image edges where grains naturally leave the canvas.
        margin=max(8,height//10)
        scores=[smooth[y]-min(smooth[y-8],smooth[y+8]) for y in range(margin,len(smooth)-margin)]
        score=max(scores);row=scores.index(score)+margin+2
        if score>worst[0]:worst=(score,row,data)
        frames.append(dict(seconds=elapsed,seam=score,row=row))
        if len(captured)<4 and elapsed >= (.15,.55,1.0,1.5)[len(captured)]:captured.append(data)
    for i,data in enumerate(captured):save('opening-'+str(i),data)
    if worst[2]:save('worst-seam',worst[2])
    write_data(ARTIFACTS/'measurements.json', frames, indent=2)
    print(json.dumps(dict(max_seam=worst[0],row=worst[1],artifacts=str(ARTIFACTS))),flush=True)
    wait_for(lambda:center(capture()[1])==blue,'Sand did not finish')
    assert worst[0]<.085,f'Horizontal release seam: {worst[0]:.1%} of screen at row {worst[1]}'
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
