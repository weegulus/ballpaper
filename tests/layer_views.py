#!/usr/bin/env python3
"""Check seven chrome-free layer layouts, input, saved settings and band transparency."""
from settings_io import read_data, write_data
import argparse,json,os,subprocess as sp,time
from pathlib import Path
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs
parser=argparse.ArgumentParser();parser.add_argument('--library',type=Path);parser.add_argument('--umbriel',type=Path);parser.add_argument('--niri',type=Path);args=parser.parse_args()
target=bool(args.umbriel or args.niri)
output='HEADLESS-1'
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for k in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(k,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
views=['slices','depth','wall','hex','sandy','hand','collection']
config=ARTIFACTS/'config/ballpaper/layer.toml'
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','100'],env=env,check=True)
def shot(name):sp.run(['grim','-o',output,str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def ctl(*cmd):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,cmd)],env=env))
def current():
    row=ctl('status')['outputs'][0]
    return row['current']['path'] if row['current'] and not row['pending'] else None
try:
    colors=[(30+i*11,60+(i*19)%150,50+(i*29)%160) for i in range(18)]
    for i,c in enumerate(colors):png(LIBRARY/f'{i:02d}-wallpaper.png',160,100,lambda x,y,c=c:c)
    config.parent.mkdir(parents=True)
    write_data(config, dict(version=1,view='slices',height_percent=50,position_percent=50,
        corner_radius=20,border_width=2,border_color='#ffffff',directory=str(LIBRARY),
        layouts={v:dict(height_percent=50,corner_radius=20,border_width=2) for v in views[1:]}))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfor_window [app_id="ballpaper"] border none\n')
    if args.umbriel:
        conf.write_text('[general]\nxwayland=false\nshow_cheatsheet=false\nautostart=[]\n[output.HEADLESS-1]\nmode="1440x1000"\n[animation]\nenabled=false\n')
        start([str(args.umbriel),'-c',str(conf)],env,'umbriel')
    else:
        with conf.open('a') as f:f.write('for_window [app_id="niri"] border none\n')
        start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    if not args.umbriel:env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    if args.niri:
        before={p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()}
        conf=ARTIFACTS/'niri.kdl';conf.write_text('hotkey-overlay { skip-at-startup; }\nxwayland-satellite { off; }\n')
        start([str(args.niri),'-c',str(conf)],env,'niri')
        env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket() and p.name not in before),None),'Niri did not start')
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon failed')
    if args.niri:output=wait_for(lambda:ctl('status')['outputs'][0]['name'],'Missing Niri output')
    baseline=LIBRARY/'17-wallpaper.png'
    ctl('apply',baseline,'--output',output)
    wait_for(lambda:current()==str(baseline),'Baseline did not apply');time.sleep(.6)
    def frame():
        raw=sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env)
        _,size,_,data=raw.split(b'\n',3);w,h=map(int,size.split());return w,h,data
    def pixel(f,x,y):
        w,h,data=f;return tuple(data[(y*w+x)*3:(y*w+x)*3+3])
    desktop=frame()
    def launch(name,view=None):
        command=[str(BIN/'ballpaper'),'--layer','--output',output]
        if view:command+=['--view',view]
        app=start(command,env,name);time.sleep(.65)
        wait_for(lambda:frame()!=desktop,'Layer did not render')
        assert app.poll() is None,'Layer exited early'
        return app
    def close(app):
        keys('-k','Escape');wait_for(lambda:app.poll() is not None,'Layer did not close');assert app.returncode==0
    app=launch('live-layouts')
    keys('-k','Right','-k','Right');time.sleep(.6)
    rendered=set()
    for i,view in enumerate(views):
        keys('-k',str(i+1));time.sleep(.5);shot('layer-'+view)
        bucket_file=config.with_name('buckets.toml')
        chosen=read_data(bucket_file)['buckets']['all'].get('picker_view',read_data(config)['view']) if bucket_file.exists() else read_data(config)['view']
        assert chosen==view,'Layer choice did not persist for the bucket'
        assert current()==str(baseline),'Browsing applied a wallpaper'
        f=frame();w,h,_=f
        assert f[2][:w*3*int(h*.20)]==desktop[2][:w*3*int(h*.20)],'Chrome/pixels escaped above the band'
        assert f[2][w*3*int(h*.80):]==desktop[2][w*3*int(h*.80):],'Chrome/pixels escaped below the band'
        rendered.add(f[2])
    assert len(rendered)==7,'Some layer layouts are identical'
    keys('-k','Return');wait_for(lambda:app.poll() is not None,'Applying did not close layer')
    wait_for(lambda:current()==str(LIBRARY/'02-wallpaper.png'),'Layout changes lost selection')
    # Reopen the saved layout, then exercise each explicit CLI override.
    app=launch('saved-collection');shot('saved-collection');close(app)
    for view in views:
        app=launch('direct-'+view,view)
        assert read_data(config.with_name('buckets.toml'))['buckets']['all']['picker_view']=='collection','CLI override changed saved bucket layout'
        keys('-k','Right');time.sleep(.5)
        keys('-k','Return');wait_for(lambda:app.poll() is not None,'Direct layout apply did not close')
        wait_for(lambda:current()==str(LIBRARY/'01-wallpaper.png'),'Direct layout selected wrong wallpaper')
        assert app.returncode==0
    # No backlog after a held key, including the shared gallery renderer.
    app=launch('repeat','hand')
    sp.run(['wtype','-P','Right','-s','1400','-p','Right'],env=env,check=True)
    time.sleep(.8);settled=frame();time.sleep(.6)
    assert settled==frame(),'Layer kept moving after key release'
    close(app)
    if not target:
        app=launch('pointer','wall')
        pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),output],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
        processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
        def point(command):pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        # The first card is flat colour through its badge/selection-mark locations.
        f=frame();assert pixel(f,128,286)==colors[0] and pixel(f,128,314)==colors[0],'Layer displayed card chrome'
        point('move 128 379 1440 1000');time.sleep(.15)
        point('move 364 379 1440 1000');time.sleep(.3);keys('-k','Return')
        wait_for(lambda:app.poll() is not None,'Hover and Enter did not activate card')
        wait_for(lambda:current()==str(LIBRARY/'01-wallpaper.png'),'Hover did not select the visible card')
        app=launch('pointer-click','wall')
        point('move 600 379 1440 1000');time.sleep(.3);point('click')
        wait_for(lambda:app.poll() is not None,'Click did not activate card')
        wait_for(lambda:current()==str(LIBRARY/'02-wallpaper.png'),'Mouse selected wrong grid card')
        point('move 1420 100 1440 1000')
    app=launch('settings-handoff','depth');keys('-k','F2');time.sleep(.7)
    assert app.poll() is None,'F2 failed to open settings'
    keys('-k','Down','-k','Down','-k','Right','-M','ctrl','s','-m','ctrl')
    state=read_data(config)
    assert state['view']=='depth' and state['layouts']['depth']['card_width_percent']==54,'F2 did not edit the active layer profile'
    # The app's layout selector uses the same number keys as the layer.
    keys('-k','1','-M','ctrl','s','-m','ctrl')
    wait_for(lambda:read_data(config)['view']=='slices','Settings layout control did not save')
    shot('selector-layout-settings')
    if not target:
        sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position center'],env=env,check=True,stdout=sp.DEVNULL)
        time.sleep(.3);shot('compact-selector-layout-settings')
    keys('-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'Settings did not close')
    print(json.dumps(dict(result='passed',views=views,artifacts=str(ARTIFACTS)),indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
