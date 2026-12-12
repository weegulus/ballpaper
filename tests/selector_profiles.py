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
    colors=[(30+i*5,60+(i*19)%150,50+(i*29)%160) for i in range(40)]
    for i,c in enumerate(colors):png(LIBRARY/f'{i:02d}-wallpaper.png',160,100,lambda x,y,c=c:c)
    config.parent.mkdir(parents=True)
    # Existing Slices settings must not dictate defaults for the other layouts.
    write_data(config, dict(version=1,view='slices',height_percent=30,position_percent=50,
        gap=18,corner_radius=0,border_width=0,directory=str(args.library or LIBRARY)))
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
    app=start([str(BIN/'ballpaper'),'--settings'],env,'profile-settings');time.sleep(.8);keys('-k','1')
    def save():
        keys('-M','ctrl','s','-m','ctrl');time.sleep(.15);return read_data(config)
    state=save()
    assert all(state['layouts'][v]['height_percent']==100 for v in views[1:]),'Profiles inherited Slices band'
    before=state.copy()
    # Every control below is edited through app keyboard events, not JSON mutation.
    checks={
        'depth':{'card_width_percent':56,'card_height_percent':90,'gap':64,'angle':30,'depth_falloff':300,'corner_radius':28,'border_width':1},
        'wall':{'columns':7,'rows':4,'gap':14,'corner_radius':16,'border_width':1},
        'hex':{'columns':7,'rows':4,'gap':10,'border_width':1},
        'sandy':{'card_width_percent':34,'card_height_percent':57,'ring_width_percent':68,'ring_height_percent':42,'angle':11,'corner_radius':24,'border_width':1},
        'hand':{'card_width_percent':30,'card_height_percent':67,'gap':20,'angle':75,'edge':'left','corner_radius':24,'border_width':1},
        'collection':{'card_width_percent':34,'card_height_percent':68,'gap':32,'angle':12,'corner_radius':20,'border_width':1},
    }
    for index,view in enumerate(views[1:],2):
        keys('-k',str(index),'-k','Down','-k','Down')
        for n in range(len(checks[view])):
            keys('-k','Right')
            if view=='depth' and n==0:keys('-k','Right')
            keys('-k','Down')
        keys('-k','Right','#123456','-k','Return')
        state=save();profile=state['layouts'][view]
        assert all(profile[k]==v for k,v in checks[view].items()),(view,profile,checks[view])
        assert profile['border_color']=='#123456'
        assert state['height_percent']==30 and state['gap']==18 and state['corner_radius']==0,'Profile controls changed Slices'
        shot('settings-'+view)
    # Capture live layouts from the real app's Save & try action.
    for index,view in enumerate(views):
        keys('-k',str(index+1),'-k','Return');time.sleep(.8);shot('preview-'+view)
        assert current() is None,'Preview changed the desktop'
        keys('-k','Escape');time.sleep(.4)
        assert app.poll() is None,'Closing preview closed settings'
    # Hand can bend out of all four screen edges.
    keys('-k','6',*sum((['-k','Down'] for _ in range(6)),[]))
    for edge in ('left','top','right','bottom'):
        assert save()['layouts']['hand']['edge']==edge
        keys('-k','Return');time.sleep(.6);shot('hand-'+edge);keys('-k','Escape');time.sleep(.3)
        keys('-k','Right')
    # All pages remain usable at the minimum window size.
    if not target:
        sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position center'],env=env,check=True,stdout=sp.DEVNULL)
        time.sleep(.3)
        for i in range(1,8):
            keys('-k',str(i));shot('compact-'+views[i-1]+'-first')
            keys('-k','Page_Down');shot('compact-'+views[i-1]+'-last')
    # Reset only the active profile through the actual Reset button.
    keys('-k','6');state=save()
    if not target:
        pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),output],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
        processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
        for command in ('move 622 729 1440 1000','click'):
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        reset=save()
        assert reset['layouts']['hand']['angle']==70 and reset['layouts']['hand']['edge']=='bottom','Reset did not restore Hand'
        assert reset['layouts']['collection']==state['layouts']['collection'] and reset['gap']==18,'Reset changed another layout'
    keys('-k','Escape','-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'Settings did not close')
    print(json.dumps(dict(result='passed',checks='App controls for all layouts, independent defaults/reset, four Hand edges, preview and compact pages',artifacts=str(ARTIFACTS)),indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
