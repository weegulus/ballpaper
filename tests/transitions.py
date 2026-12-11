#!/usr/bin/env python3
"""Pixel-test desktop effects and actual library preview in an isolated compositor."""
import argparse
import json
import os
import subprocess as sp
import time
from pathlib import Path
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs

parser=argparse.ArgumentParser()
parser.add_argument('--umbriel',type=Path)
parser.add_argument('--niri',type=Path)
parser.add_argument('--community',action='store_true',help='Exercise all bundled community effects')
parser.add_argument('--studio',action='store_true',help='Exercise the three reference Studio effects')
args=parser.parse_args()
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),
         XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1',
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
output='HEADLESS-1'
red,green,blue=(230,40,50),(40,210,70),(35,95,210)
paths=[LIBRARY/name for name in ('00-red.png','01-green.png','02-blue.png')]
settings=ARTIFACTS/'config/ballpaper/transitions.json'
settings.parent.mkdir(parents=True)
def configure(effect='crossfade',direction='left',duration=1000,interval=1000):
    settings.write_text(json.dumps(dict(version=1,effect=effect,direction=direction,duration_ms=duration,preview_interval_ms=interval,
        window_reveal_start_percent=100,window_reveal_duration_ms=280)))
def ctl(*cmd):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,cmd)],env=env))
def screen():
    data=sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env)
    _,size,_,pixels=data.split(b'\n',3)
    assert size==b'1440 1000'
    return pixels
def pixel(data,x,y):return tuple(data[(y*1440+x)*3:(y*1440+x)*3+3])
def keys(*args):sp.run(['wtype','-s','150',*args,'-s','80'],env=env,check=True)
def screenshot(name):sp.run(['grim','-o',output,str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def apply(path,automated=False):
    if automated:
        ctl('buckets','remove','Effect test',*paths)
        ctl('buckets','add','Effect test',path)
        time.sleep(1.2) # The daemon reloads bucket membership once per second.
        assert ctl('rotation','next')['ok']
    else:assert ctl('apply',path)['queued']
try:
    for path,color in zip(paths,(red,green,blue)):png(path,320,180,lambda x,y,c=color:c)
    config=ARTIFACTS/'compositor.conf'
    if args.umbriel:
        config.write_text('[general]\nxwayland=false\nshow_cheatsheet=false\nautostart=[]\n[output.HEADLESS-1]\nmode="1440x1000"\n[animation]\nenabled=false\n')
        start([str(args.umbriel),'-c',str(config)],env,'umbriel')
    else:
        config.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfor_window [app_id="ballpaper"] border none\nfor_window [app_id="niri"] border none\n')
        start(['sway','-c',str(config)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    if not args.umbriel:env['SWAYSOCK']=str(wait_for(lambda:next(RUNTIME.glob('sway-ipc.*.sock'),None),'Missing Sway IPC'))
    if args.niri:
        before={p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()}
        nested=ARTIFACTS/'niri.kdl';nested.write_text('hotkey-overlay { skip-at-startup; }\nxwayland-satellite { off; }\n')
        start([str(args.niri),'-c',str(nested)],env,'niri')
        env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket() and p.name not in before),None),'Nested Niri failed')
    start([str(BIN/'ballpaperd')],env,'daemon')
    wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon failed')
    if args.niri:output=wait_for(lambda:ctl('status')['outputs'][0]['name'],'Niri output missing')
    ctl('buckets','create','Effect test');ctl('buckets','add','Effect test',paths[0]);ctl('buckets','activate','Effect test')
    results=[]
    cases=[('sunlit-arcade','left'),('slat-turn','left'),('photo-cutout','left')] if args.studio else [('instant','left'),('crossfade','left'),('slide','left'),('wipe','left'),('dissolve','left'),('wipe','right'),('slide','up'),('wipe','down')]
    community=json.loads((ROOT/'data/transitions/community/catalog.json').read_text())
    if args.community:cases=[(item['id'],'up' if item['id']=='workspace-transporter' else 'down') for item in community]+[(effect,direction) for effect in ('workspace-crt-scanline','workspace-melt') for direction in ('up','down')]+[('wipe','right')]
    for effect,direction in cases:
        configure('instant');apply(paths[0]);wait_for(lambda:pixel(screen(),720,500)==red,'Baseline did not render')
        if args.community:
            # Compile before measuring motion: complex shaders can have a cold-driver cost.
            configure('instant');apply(paths[2]);wait_for(lambda:pixel(screen(),720,500)==blue,'Warmup baseline failed')
            configure(effect,direction,duration=100);apply(paths[0],automated=True);wait_for(lambda:pixel(screen(),720,500)==red,'Shader warmup failed',timeout=15)
            time.sleep(.15)
        configure(effect,direction);apply(paths[2],automated=True)
        samples=[];begin=time.monotonic();saved=False
        while time.monotonic()-begin<1.25:
            data=screen()
            row=[pixel(data,x,y) for x,y in ((144,500),(720,500),(1296,500),(720,100),(720,900),(700,480),(740,520))]
            samples.append(row)
            if not saved and .4<time.monotonic()-begin<.7:screenshot(effect+'-'+direction);saved=True
        # Allow the background effect to settle before checking its endpoint.
        # Require exact desktop pixels after the rotation settles.
        wait_for(lambda:all(pixel(screen(),x,y)==blue for x,y in ((144,500),(720,500),(1296,500),(720,100),(720,900))),f'{effect} did not finish',timeout=3)
        if args.community:
            assert any(row != [red]*7 and row != [blue]*7 for row in samples),f'{effect} had no intermediate animation'
        if effect=='instant':assert all(c in (red,blue) for row in samples for c in row),'Instant blended'
        if effect=='crossfade':assert any(blue[0]+10<c[0]<red[0]-10 for row in samples for c in row),'Crossfade has no intermediate frames'
        if effect in ('slide','wipe','dissolve'):assert any(red in row and blue in row for row in samples),f'{effect} is not a spatial effect'
        if effect in ('slide','wipe'):
            before,after={'left':(0,2),'right':(2,0),'up':(3,4),'down':(4,3)}[direction]
            assert any(row[before]==red and row[after]==blue for row in samples),f'{effect} direction ignored'
        if args.community and effect in ('workspace-crt-scanline','workspace-melt','wipe'):
            before,after={'left':(0,2),'right':(2,0),'up':(3,4),'down':(4,3)}[direction]
            assert any(row[before]==red and row[after]==blue for row in samples),f'{effect} did not reveal vertically in the requested direction'
        if effect in ('sunlit-arcade','slat-turn','photo-cutout'):
            assert any(c[1]>120 for row in samples for c in row),f'{effect} did not render its studio geometry/material'
        results.append(effect+' '+direction)
    # Failures and rapid supersession preserve a valid image and eventually land on the last request.
    bad=LIBRARY/'99-broken.png';bad.write_bytes(b'invalid')
    apply(bad);wait_for(lambda:ctl('status')['outputs'][0]['error'],'Decode failure missing')
    assert pixel(screen(),720,500)==blue,'Failed load cleared wallpaper'
    configure('slide',duration=400);apply(paths[0]);apply(paths[1]);apply(paths[2])
    wait_for(lambda:ctl('status')['outputs'][0]['pending'] is None,'Rapid changes stuck')
    time.sleep(.9);assert pixel(screen(),720,500)==blue,'Rapid changes missed final image'
    # The UI is maximised by Sway; Umbriel rendering is exercised above without assuming its window placement.
    if not args.umbriel and not args.niri:
        ctl('buckets','activate','all');time.sleep(1.2)
        configure('crossfade',duration=600,interval=1000)
        assignment_state=ARTIFACTS/'state/ballpaper/state.json'
        unchanged=assignment_state.stat().st_mtime_ns
        app=start([str(BIN/'ballpaper'),'--effects','--directory',str(LIBRARY)],env,'effects')
        wait_for(lambda:pixel(screen(),220,250)==(34,42,52),'Effects library did not appear');time.sleep(1);keys('-k','Return')
        time.sleep(.5);screenshot('initial-editor')
        wait_for(lambda:pixel(screen(),800,450)==red,'Preview did not use the first library image')
        keys('-k','space') # Pause before the first automatic step.
        before=screen();time.sleep(1.2);assert pixel(screen(),800,450)==red,'Paused preview kept cycling'
        keys('-k','Right');wait_for(lambda:pixel(screen(),800,450)==green,'Next did not use the second library image')
        keys('-k','Left');wait_for(lambda:pixel(screen(),800,450)==red,'Previous did not return to the first image')
        keys('-k','Left');wait_for(lambda:pixel(screen(),800,450)==blue,'Wrap/unreadable skip did not reach the last image')
        assert ctl('status')['outputs'][0]['current']['path']==str(paths[2]),'Preview changed the desktop assignment'
        assert assignment_state.stat().st_mtime_ns==unchanged,'Preview rewrote desktop state'
        assert json.loads(settings.read_text())['effect']=='crossfade','Preview unexpectedly saved settings'
        keys('-k','e','-k','d','-k','Up','-M','ctrl','-k','s','-m','ctrl')
        saved=json.loads(settings.read_text())
        assert (saved['effect'],saved['direction'],saved['duration_ms'])==('slide','right',400),'Effect controls/save failed'
        if args.studio:
            # From Slide, cycle into each reference effect and check its original timing.
            keys('-k','e','-k','e','-k','e','-M','ctrl','-k','s','-m','ctrl')
            wait_for(lambda:json.loads(settings.read_text())['effect']=='sunlit-arcade','Arcade choice did not save')
            saved=json.loads(settings.read_text())
            assert (saved['effect'],saved['duration_ms'])==('sunlit-arcade',3100),'Arcade preset timing missing'
            time.sleep(.4) # Allow the first Studio program to finish compiling before rebinding a virtual keyboard.
            keys('-k','e','-M','ctrl','-k','s','-m','ctrl')
            wait_for(lambda:json.loads(settings.read_text())['effect']=='slat-turn','Slat choice did not save')
            assert json.loads(settings.read_text())['duration_ms']==3400,'Slat preset timing missing'
            time.sleep(.4)
            keys('-k','e','-M','ctrl','-k','s','-m','ctrl')
            wait_for(lambda:json.loads(settings.read_text())['effect']=='photo-cutout','Cutout choice did not save')
            assert json.loads(settings.read_text())['effect']=='photo-cutout','Cutout unavailable in UI'
            pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
            processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
            def point(command):
                pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
            def select_effect(query):
                point('move 280 98 1440 1000');point('click')
                keys('-M','ctrl','f','-m','ctrl',query,'-k','Return')
                point('move 350 250 1440 1000');point('click')
                keys('-M','ctrl','s','-m','ctrl')
            select_effect('sunlit');screenshot('studio-effect-library')
            wait_for(lambda:json.loads(settings.read_text())['effect']=='sunlit-arcade','Studio library click missed Arcade')
            select_effect('photo cutout')
            wait_for(lambda:json.loads(settings.read_text())['effect']=='photo-cutout','Studio library click missed Cutout')
            assert json.loads(settings.read_text())['preview_interval_ms']==1000,'Library activated a control underneath'
            select_effect('slide')
            keys('-k','d','-k','Up','-M','ctrl','s','-m','ctrl')
            saved=json.loads(settings.read_text())
        if args.community:
            pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
            processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
            def click(x,y):
                for command in (f'move {x} {y} 1440 1000','click'):
                    pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
                time.sleep(.15)
            def select_effect(query,x=350,y=250):
                keys('-k','F4','-M','ctrl','f','-m','ctrl',query,'-k','Return')
                click(x,y);keys('-M','ctrl','s','-m','ctrl')
            select_effect('venetian blinds');screenshot('community-library-selection')
            wait_for(lambda:json.loads(settings.read_text())['effect']=='workspace-venetian-blinds','Last community effect is not selectable')
            assert json.loads(settings.read_text())['duration_ms']==1000,'Venetian Blinds preset duration missing'
            assert json.loads(settings.read_text())['direction']=='down','Community selection retained the old horizontal direction'
            assert json.loads(settings.read_text())['preview_interval_ms']==1000,'Library clicked through'
            select_effect('slide')
            keys('-k','d','-k','Up','-M','ctrl','s','-m','ctrl')
            saved=json.loads(settings.read_text())
        # Leave enough motion after virtual-keyboard and screenshot round trips to
        # distinguish a paused-clock jump from ordinary animation on slow drivers.
        keys(*(['-k','Up']*8),'-M','ctrl','s','-m','ctrl')
        saved=json.loads(settings.read_text())
        screenshot('effects-library-preview')
        keys('-k','space')
        wait_for(lambda:pixel(screen(),800,450)==red,'Play did not advance through the library',timeout=5)
        wait_for(lambda:pixel(screen(),800,450)==green,'Play stopped after one pair',timeout=5)
        def mid_slide():
            data=screen()
            return pixel(data,250,450)==blue and pixel(data,1350,450)==green
        wait_for(mid_slide,'Next automatic transition did not start',timeout=5)
        keys('-k','space');time.sleep(.1)
        frozen=screen();time.sleep(1)
        assert pixel(frozen,250,450)==blue and pixel(frozen,1350,450)==green,'Pause did not freeze a partial transition'
        assert screen()[450*1440*3+216*3:450*1440*3+1410*3]==frozen[450*1440*3+216*3:450*1440*3+1410*3],'Pause failed during transition'
        keys('-k','space')
        assert pixel(screen(),1350,450)==green,'Resume counted paused time and jumped to the end'
        wait_for(lambda:pixel(screen(),1350,450)==blue,'Resume did not complete the transition')
        keys('-k','Escape','-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'App failed to close')
        assert app.returncode==0
        # F4 releases the selector's exclusive keyboard before opening the same library preview.
        app=start([str(BIN/'ballpaper'),'--layer','--directory',str(LIBRARY)],env,'layer-to-effects')
        time.sleep(.5);keys('-k','F4')
        wait_for(lambda:b'--effects' in Path(f'/proc/{app.pid}/cmdline').read_bytes(),'F4 did not hand off to the app')
        wait_for(lambda:pixel(screen(),220,250)==(34,42,52),'Effects library did not appear');time.sleep(1);keys('-k','Return')
        wait_for(lambda:pixel(screen(),800,450)==red,'F4 did not open the library preview')
        keys('-k','space','-k','Escape','-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'F4 handoff failed to close')
        assert app.returncode==0
        app=start([str(BIN/'ballpaper'),'--effects','--directory',str(LIBRARY)],env,'reopened-effects')
        wait_for(lambda:pixel(screen(),220,250)==(34,42,52),'Effects library did not appear');time.sleep(1);keys('-k','Return')
        wait_for(lambda:pixel(screen(),800,450)==red,'Reopened preview failed')
        keys('-k','space','-M','ctrl','s','-m','ctrl')
        assert json.loads(settings.read_text())==saved,'Saved controls did not survive restart'
        sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position center'],env=env,check=True,stdout=sp.DEVNULL)
        time.sleep(.2);screenshot('effects-small-window')
        if args.community:
            select_effect('crt scanline',650,480);screenshot('community-small-library')
            wait_for(lambda:json.loads(settings.read_text())['effect']=='workspace-crt-scanline','Small-window community selection failed')
            assert json.loads(settings.read_text())['duration_ms']==800,'CRT preset timing missing'
            assert json.loads(settings.read_text())['direction']=='down','CRT did not default to vertical travel'
            for expected in ('up','down','up'):
                keys('-k','d','-M','ctrl','-k','s','-m','ctrl')
                wait_for(lambda:json.loads(settings.read_text())['direction']==expected,'Vertical control offered the wrong direction')
            keys('-k','Right');time.sleep(.7);screenshot('community-library-transition')
        keys('-k','Escape','-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'Reopened app did not close')
        assert app.returncode==0
    print(json.dumps(dict(result='passed',effects=results,library_preview=not bool(args.umbriel or args.niri),artifacts=str(ARTIFACTS)),indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
