#!/usr/bin/env python3
"""Manual changes bypass swap effects and preserve application input in isolated compositors."""
from settings_io import read_data, write_data
import argparse, json, os, subprocess as sp, time
from pathlib import Path
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs

parser=argparse.ArgumentParser()
parser.add_argument('--umbriel',type=Path)
parser.add_argument('--niri',type=Path)
args=parser.parse_args()
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),
         XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
output='HEADLESS-1'
red,green,blue=(230,40,50),(40,210,70),(35,95,210)
paths=[LIBRARY/name for name in ('00-red.png','01-green.png','02-blue.png')]
settings=ARTIFACTS/'config/ballpaper/transitions.toml'
settings.parent.mkdir(parents=True)
def configure(effect='crossfade',duration=1000,start=100,fade=280):
    write_data(settings, dict(version=1,effect=effect,direction='left',duration_ms=duration,preview_interval_ms=30000,
        window_reveal_start_percent=start,window_reveal_duration_ms=fade))
def ctl(*cmd):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,cmd)],env=env))
def frame():
    raw=sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env)
    _,size,_,pixels=raw.split(b'\n',3);assert size==b'1440 1000';return pixels

def pixel(data,x=800,y=450):return tuple(data[(y*1440+x)*3:(y*1440+x)*3+3])
def near(a,b):return max(abs(x-y) for x,y in zip(a,b))<=2

def sample(seconds):
    rows=[];begin=time.monotonic()
    while time.monotonic()-begin<seconds:
        rows.append((round(time.monotonic()-begin,3),pixel(frame())))
    return rows

def keys(*args):sp.run(['wtype','-s','100',*args,'-s','50'],env=env,check=True)
def apply(path):assert ctl('apply',path)['queued']
def shot(name):sp.run(['grim','-o',output,str(ARTIFACTS/(name+'.png'))],env=env,check=True)
try:
    for path,color in zip(paths,(red,green,blue)):png(path,320,180,lambda x,y,c=color:c)
    preview=ARTIFACTS/'preview';preview.mkdir();png(preview/'green.png',320,180,lambda x,y:green)
    conf=ARTIFACTS/'compositor.conf'
    if args.umbriel:
        conf.write_text('[general]\nxwayland=false\nshow_cheatsheet=false\nautostart=[]\n[output.HEADLESS-1]\nmode="1440x1000"\n[animation]\nenabled=false\n')
        start([str(args.umbriel),'-c',str(conf)],env,'umbriel')
    else:
        conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\nfor_window [app_id="niri"] border none\n')
        start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    if not args.umbriel:env['SWAYSOCK']=str(wait_for(lambda:next(RUNTIME.glob('sway-ipc.*.sock'),None),'Missing Sway IPC'))
    if args.niri:
        before={p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()}
        nested=ARTIFACTS/'niri.kdl';nested.write_text('hotkey-overlay { skip-at-startup; }\nxwayland-satellite { off; }\n')
        start([str(args.niri),'-c',str(nested)],env,'niri')
        env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket() and p.name not in before),None),'Niri failed')
    daemon=start([str(BIN/'ballpaperd')],env,'daemon')
    wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon failed')
    if args.niri:output=wait_for(lambda:ctl('status')['outputs'][0]['name'],'Niri output missing')
    configure('instant');apply(paths[0]);wait_for(lambda:near(pixel(frame()),red),'Baseline failed')
    app=start([str(BIN/'ballpaper'),'--effects','--directory',str(preview)],env,'window')
    wait_for(lambda:near(pixel(frame(),220,250),(34,42,52)),'Effects library missing');time.sleep(1);keys('-k','Return','-k','F11')
    time.sleep(.5);shot('initial-editor')
    wait_for(lambda:near(pixel(frame()),green),'Opaque preview window missing');shot('window-before')
    for effect in ('crossfade','ghostly-tear','slat-turn'):
        configure(effect,duration=1800);apply(paths[2]);rows=sample(.8)
        assert all(near(c,green) for _,c in rows),(effect,'Manual change covered the window',rows)
        assert ctl('status')['outputs'][0]['current']['path']==str(paths[2]),'Manual choice did not install'
        apply(paths[0]);assert all(near(c,green) for _,c in sample(.3))
    shot('window-unchanged')
    # Instant and restore must never briefly cover the existing window.
    configure('instant');apply(paths[0]);assert all(near(c,green) for _,c in sample(.4))
    configure();stop(daemon)
    daemon=start([str(BIN/'ballpaperd')],env,'restored-daemon')
    assert all(near(c,green) for _,c in sample(.6)),'Restore covered the window'
    # Keyboard focus stays on the app even while its fullscreen content is covered.
    configure(duration=1800);apply(paths[2]);time.sleep(.2)
    keys('-k','Escape','-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'Overlay took keyboard focus')
    wait_for(lambda:near(pixel(frame()),blue),'Desktop did not retain the new wallpaper')
    time.sleep(.5)
    if not args.niri:
        # The overlay's empty input region must also pass clicks to the window.
        app=start([str(BIN/'ballpaper'),'--effects','--directory',str(preview)],env,'click-window')
        wait_for(lambda:near(pixel(frame(),220,250),(34,42,52)),'Effects library missing');time.sleep(1);keys('-k','Return','-k','F11')
        wait_for(lambda:near(pixel(frame()),green),'Click-test window missing')
        pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),output],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
        processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
        apply(paths[0]);time.sleep(.25)
        for command in ('move 1398 40 1440 1000','click'):
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        wait_for(lambda:app.poll() is not None,'Overlay intercepted the close-button click')
        time.sleep(2.2);assert near(pixel(frame()),red),'Click-test transition failed'
        configure('instant');apply(paths[2]);wait_for(lambda:near(pixel(frame()),blue),'Reset failed')
    # Rapid replacement, failed decode and an Instant interruption leave no overlay.
    configure();apply(paths[0]);time.sleep(.15);apply(paths[2]);time.sleep(.1)
    bad=LIBRARY/'broken.png';bad.write_bytes(b'invalid');apply(bad)
    wait_for(lambda:ctl('status')['outputs'][0]['error'],'Decode error missing')
    time.sleep(1.6);assert near(pixel(frame()),blue),'Failed replacement left an overlay'
    configure();apply(paths[0]);time.sleep(.15);configure('instant');apply(paths[2])
    time.sleep(.4);assert near(pixel(frame()),blue),'Instant interruption left an overlay'
    # Selector application owns its departure and closes after revealing windows.
    configure(duration=1000)
    app=start([str(BIN/'ballpaper'),'--layer','--view','fan','--directory',str(LIBRARY)],env,'selector')
    time.sleep(.7);keys('-k','Return')
    wait_for(lambda:app.poll() is not None,'Selector failed to close')
    rows=sample(1.6)
    assert all(near(c,red) for _,c in rows),'Selector replayed an old-to-new effect after closing'
    assert near(rows[-1][1],red),'Selector did not settle to its wallpaper'
    assert daemon.poll() is None,'Daemon crashed'
    print(json.dumps({'result':'passed','artifacts':str(ARTIFACTS)},indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
