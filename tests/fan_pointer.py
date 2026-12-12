#!/usr/bin/env python3
"""Fan hover stays still; keyboard/wheel rotate; click and Enter apply the visible image."""
from settings_io import read_data, write_data
import argparse,json,math,os,subprocess as sp,time
from pathlib import Path
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs

parser=argparse.ArgumentParser();parser.add_argument('--umbriel',type=Path);args=parser.parse_args()
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','UMBRIEL_SOCKET'):env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','100'],env=env,check=True)
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def current():
    row=ctl('status')['outputs'][0]
    return row['current']['path'] if row['current'] and not row['pending'] else None
def frame():return sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env).split(b'\n',3)[3]
def pixel(data,point):
    x,y=point;offset=(y*1440+x)*3;return tuple(data[offset:offset+3])
def close(app):keys('-k','Escape');wait_for(lambda:app.poll() is not None,'App did not close')
try:
    for i in range(16):png(LIBRARY/f'{i:02d}.png',320,200,lambda x,y,i=i:(40+(i*47)%190,40+(i*29)%190,40+(i*71)%190))
    config=ARTIFACTS/'config/ballpaper';config.mkdir(parents=True)
    write_data(config/'layer.toml', {'version':1,'view':'fan','directory':str(LIBRARY)})
    write_data(config/'transitions.toml', {'version':1,'effect':'instant'})
    conf=ARTIFACTS/'compositor.conf'
    if args.umbriel:
        conf.write_text('[general]\nxwayland=false\nshow_cheatsheet=false\nautostart=[]\n[output.HEADLESS-1]\nmode="1440x1000"\n[animation]\nenabled=false\n')
        start([str(args.umbriel),'-c',str(conf)],env,'umbriel')
    else:
        conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
        start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon failed')
    pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def point(command):pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
    for layer in (True,False):
        mode='layer' if layer else 'main'
        def launch():
            app=start([str(BIN/'ballpaper'),'--view','fan','--directory',str(LIBRARY),*(['--layer'] if layer else [])],env,mode)
            time.sleep(.8);return app
        def at(degrees):
            r=550 if layer else 330;cy=1000 if layer else 868
            return round(720+r*math.sin(math.radians(degrees))),round(cy-r*math.cos(math.radians(degrees)))
        def move(degrees):
            x,y=at(degrees);point(f'move {x} {y} 1440 1000')
        def signature():
            data=frame();return [pixel(data,at(a)) for a in (-60,-30,0,30,60)]
        app=launch();baseline=signature();previous=current()
        # Dwells and small jitter must not trigger the old hover/rotation loop.
        for angle in (-60,60,-30,30,60,58,61,60):
            move(angle);time.sleep(.18)
            assert signature()==baseline,(mode,'Hover moved the Fan',angle)
        time.sleep(.5);assert signature()==baseline,(mode,'Fan kept moving after the pointer stopped')
        assert current()==previous,'Hover applied a wallpaper'
        sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(mode+'-hover.png'))],env=env,check=True)
        keys('-k','Return');wait_for(lambda:current()==str(LIBRARY/'02.png'),mode+' Enter did not apply hovered image')
        if layer:wait_for(lambda:app.poll() is not None,'Layer did not close after Enter')
        else:close(app)
        app=launch();baseline=signature()
        move(-30);move(30);time.sleep(.2)
        # Focus is already image 1, but Right must still advance the ring from 0 to 1.
        keys('-k','Right');time.sleep(.6)
        assert max(abs(a-b) for a,b in zip(pixel(frame(),at(0)),baseline[3]))<=2,(mode,'Arrow did not rotate one step after hover')
        move(-60);time.sleep(.2);point('wheel 1');time.sleep(.6)
        assert max(abs(a-b) for a,b in zip(pixel(frame(),at(0)),baseline[4]))<=2,(mode,'Wheel jumped from hovered identity rather than ring position')
        # At ring position 2, the +60 degree slice is wallpaper 4.
        move(60);time.sleep(.2);point('click')
        wait_for(lambda:current()==str(LIBRARY/'04.png'),mode+' click did not apply the visible slice')
        if layer:wait_for(lambda:app.poll() is not None,'Layer did not close after click')
        else:close(app)
    print(json.dumps({'result':'passed','artifacts':str(ARTIFACTS)},indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
