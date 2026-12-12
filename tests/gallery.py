#!/usr/bin/env python3
"""Exercise all seven picker views in a private compositor, including selection and apply."""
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
config=ARTIFACTS/'config/ballpaper/picker.toml'
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','100'],env=env,check=True)
def shot(name):sp.run(['grim','-o',output,str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def ctl(*cmd):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,cmd)],env=env))
def current():
    row=ctl('status')['outputs'][0]
    return row['current']['path'] if row['current'] and not row['pending'] else None
try:
    colors=[(190,60,80),(45,150,180),(180,140,70),(70,150,80),(110,80,190),(180,75,155)]
    for i in range(18):
        c=colors[i%len(colors)]
        png(LIBRARY/f'{i:02d}-wallpaper.png',480,300,lambda x,y,c=c,i=i:tuple(max(0,min(255,int(v*(.45+.55*y/300)+ (35 if ((x+i*23)//80)%2 else 0)))) for v in c))
    (LIBRARY/'98-broken.png').write_bytes(b'invalid image')
    sp.run(['ffmpeg','-v','error','-y','-f','lavfi','-i','testsrc2=size=320x180:rate=12','-t','1','-c:v','libx264','-pix_fmt','yuv420p',str(LIBRARY/'99-video.mp4')],check=True)
    library=args.library or LIBRARY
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
    app=start([str(BIN/'ballpaper'),'--directory',str(library)],env,'picker');time.sleep(1)
    assert app.poll() is None,'Picker failed to launch'
    if not target:
        tree=json.loads(sp.check_output(['swaymsg','-t','get_tree','-r'],env=env))
        def windows(node):
            yield node
            for child in node.get('nodes',[])+node.get('floating_nodes',[]):yield from windows(child)
        assert any(w.get('app_id')=='ballpaper' and not w.get('fullscreen_mode') for w in windows(tree)),'Main picker did not open windowed'
    keys('-k','F11');time.sleep(.3)
    keys('-k','Right','-k','Right','-k','Right','-k','Right');time.sleep(.8)
    for i,view in enumerate(views):
        keys('-k',str(i+1));time.sleep(.35);shot(view)
        assert read_data(config)['view']==view,'View did not save'
        assert current() is None,'Browsing applied a wallpaper'
    if not args.library:
        keys('-k','Return');wait_for(lambda:current()==str(LIBRARY/'04-wallpaper.png'),'Switching views lost selection')
    if not args.library and not target:
        # Holding an arrow must settle promptly and remain still after release.
        keys('-k','1');time.sleep(.3)
        before=sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env)
        sp.run(['wtype','-s','100','-P','Right','-s','1400','-p','Right'],env=env,check=True)
        time.sleep(.7);settled=sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env);time.sleep(.6)
        assert settled!=before,'Held arrow did not browse'
        assert settled==sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env),'Held arrow queued more movement after release'
        keys('-M','ctrl','-k','f','-m','ctrl','00-wallpaper','-k','Return','-M','ctrl','-k','f','-m','ctrl','-k','BackSpace','-k','Return','-k','3');time.sleep(.3)
        pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
        processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
        def point(command):pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        point('move 320 299 1440 1000');time.sleep(.4);shot('hover-swatches')
        point('click');wait_for(lambda:current()==str(LIBRARY/'00-wallpaper.png'),'Hover/click did not apply the visible card')
        keys('-k','4');time.sleep(.3)
        stamp=(ARTIFACTS/'state/ballpaper/state.json').stat().st_mtime_ns
        point('move 232 194 1440 1000');point('click');time.sleep(.3)
        assert (ARTIFACTS/'state/ballpaper/state.json').stat().st_mtime_ns==stamp,'Hex transparent corner activated a card'
        point('move 1420 950 1440 1000')
        keys('-k','space');time.sleep(.3);shot('preview');keys('-k','Escape')
        keys('-M','ctrl','-k','f','-m','ctrl','17-wallpaper','-k','Return');time.sleep(.5);shot('single-search')
        keys('-k','Return');wait_for(lambda:current()==str(LIBRARY/'17-wallpaper.png'),'Search did not apply its only result')
        keys('-M','ctrl','-k','f','-m','ctrl','video','-k','Return');time.sleep(.7);shot('video-card')
        keys('-k','space');time.sleep(.25);shot('video-preview');keys('-k','Escape')
        keys('-M','ctrl','-k','f','-m','ctrl','broken','-k','Return');time.sleep(.3);shot('broken-card')
        assert app.poll() is None,'Unreadable thumbnail crashed the picker'
        keys('-M','ctrl','-k','f','-m','ctrl','no-match' ,'-k','Return');time.sleep(.2);shot('empty-search')
        keys('-M','ctrl','-k','f','-m','ctrl','-k','BackSpace','-k','Return');time.sleep(.3)
    if not target:
        keys('-k','F11');time.sleep(.3)
        sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position center'],env=env,check=True,stdout=sp.DEVNULL)
        time.sleep(.3)
        for i,view in enumerate(views):keys('-k',str(i+1));time.sleep(.25);shot('small-'+view)
    keys('-k','Escape');wait_for(lambda:app.poll() is not None,'Picker did not close');assert app.returncode==0
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(library)],env,'reopen');time.sleep(.8);shot('reopened-collection')
    assert read_data(config)['view']=='collection'
    keys('-k','Escape');wait_for(lambda:app.poll() is not None,'Reopened picker did not close');assert app.returncode==0
    print(json.dumps(dict(result='passed',views=views,artifacts=str(ARTIFACTS)),indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
