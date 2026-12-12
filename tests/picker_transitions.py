#!/usr/bin/env python3
"""Check shared effects with legacy picker overrides and layer restoration."""
from settings_io import read_data, write_data
import argparse,json,os,subprocess as sp,time
from pathlib import Path
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs
parser=argparse.ArgumentParser();parser.add_argument('--library',type=Path);parser.add_argument('--umbriel',type=Path);parser.add_argument('--niri',type=Path);args=parser.parse_args()
target=bool(args.umbriel or args.niri)
output='HEADLESS-1'
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER=os.environ.get('BALLPAPER_TEST_RENDERER','gles2'),BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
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
    colors=[(230,40,50),(35,95,210)]
    for i,c in enumerate(colors):png(LIBRARY/f'{i:02d}-wallpaper.png',160,100,lambda x,y,c=c:c)
    config.parent.mkdir(parents=True)
    write_data(config, dict(version=1,view='slices',directory=str(LIBRARY)))
    global_effect=ARTIFACTS/'config/ballpaper/transitions.toml'
    write_data(global_effect, dict(version=1,effect='instant',direction='left',duration_ms=300,preview_interval_ms=3000))
    original_global=global_effect.read_bytes()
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
    daemon=start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon failed')
    if args.niri:output=wait_for(lambda:ctl('status')['outputs'][0]['name'],'Missing Niri output')
    # Legacy per-layout app effects must not override the shared Library setting.
    write_data(config, dict(version=1,view='slices',directory=str(LIBRARY),
        layouts={view:dict(transition='slat-turn',transition_duration_ms=3400) for view in views}))
    ctl('apply',LIBRARY/'00-wallpaper.png','--output',output);wait_for(lambda:current()==str(LIBRARY/'00-wallpaper.png'),'Baseline failed');time.sleep(.3)
    app=start([str(BIN/'ballpaper'),'--layer','--view','wall','--output',output],env,'wall-apply');time.sleep(.7)
    keys('-k','Right','-k','Return')
    samples=[];begin=time.monotonic()
    while time.monotonic()-begin<1.2:
        data=sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env).split(b'\n',3)[3]
        samples.append([tuple(data[(500*1440+x)*3:(500*1440+x)*3+3]) for x in (144,720,1296)])
    assert any(colors[0] in row and colors[1] in row for row in samples),'Selected card did not expand over the desktop'
    wait_for(lambda:app.poll() is not None,'Applying layer did not close after its reveal')
    assert ctl('status')['outputs'][0]['current']['picker']=='wall'
    assert global_effect.read_bytes()==original_global,'Applying mutated global transition settings'
    for view in views+['fan']:
        ctl('apply',LIBRARY/'00-wallpaper.png','--output',output)
        wait_for(lambda:current()==str(LIBRARY/'00-wallpaper.png'),'Shared baseline failed')
        app=start([str(BIN/'ballpaper'),'--view',view,'--directory',str(LIBRARY)],env,'main-'+view)
        time.sleep(.6);keys('-k','Right','-k','Return')
        wait_for(lambda:ctl('status')['outputs'][0]['current'].get('picker')==view,'Main picker ID missing')
        keys('-k','Escape');wait_for(lambda:app.poll() is not None,'Main picker did not close')
        data=sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env).split(b'\n',3)[3]
        assert tuple(data[(500*1440+720)*3:(500*1440+720)*3+3])==colors[1],(view,'Legacy effect overrode shared Instant')
    # Saved Studio choices must not replace a layer's card departure, and must
    # remain valid when the service restores its saved assignment.
    def desktop_blue():
        data=sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env).split(b'\n',3)[3]
        return tuple(data[(500*1440+720)*3:(500*1440+720)*3+3])==colors[1]
    for effect in ('sunlit-arcade','slat-turn','photo-cutout'):
        settings=read_data(config)
        settings['layouts']['hand'].update(transition=effect,transition_duration_ms=1000)
        write_data(config, settings)
        ctl('apply',LIBRARY/'00-wallpaper.png','--output',output)
        wait_for(lambda:current()==str(LIBRARY/'00-wallpaper.png'),'Studio baseline failed')
        app=start([str(BIN/'ballpaper'),'--layer','--view','hand','--output',output],env,effect+'-layer')
        time.sleep(.7);keys('-k','Right','-k','Return')
        wait_for(lambda:app.poll() is not None,effect+' layer apply did not close')
        assert app.returncode==0
        wait_for(desktop_blue,effect+' did not render the selected wallpaper')
        assert daemon.poll() is None,effect+' crashed the wallpaper service'
        assert ctl('status')['outputs'][0]['current']['picker']=='hand'
        stop(daemon)
        daemon=start([str(BIN/'ballpaperd')],env,effect+'-restore')
        wait_for(lambda:current()==str(LIBRARY/'01-wallpaper.png'),effect+' assignment did not restore')
        wait_for(desktop_blue,effect+' restored assignment did not render')
        assert daemon.poll() is None,effect+' crashed during restoration'
    assert global_effect.read_bytes()==original_global,'Studio application changed global settings'
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS)),indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
