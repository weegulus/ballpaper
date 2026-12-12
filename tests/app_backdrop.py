#!/usr/bin/env python3
"""Obsolete app backdrops are ignored while desktop transparency remains intact."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,stop,wait_for,processes,logs

env=dict(os.environ,HOME=str(ARTIFACTS),XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',
         WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1')
for k in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','DBUS_SESSION_BUS_ADDRESS'):env.pop(k,None)
settings=ARTIFACTS/'config/ballpaper/appearance.toml'
red=(220,40,30);blue=(30,70,220);green=(30,210,70)
def keys(*args):sp.run(['wtype','-s','120',*args,'-s','120'],env=env,check=True)
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def pixel():
    data=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
    _,size,_,pixels=data.split(b'\n',3);w,h=map(int,size.split())
    return tuple(pixels[(850*w+500)*3:(850*w+500)*3+3])
def tinted(color):return all(abs(a-round(b*.5+tint*.5))<=2 for a,b,tint in zip(pixel(),color,(21,25,31)))
def save():keys('-M','ctrl','s','-m','ctrl');return read_data(settings)
def open_app(name):
    app=start([str(BIN/'ballpaper'),'--appearance','--directory',str(LIBRARY)],env,name);time.sleep(.7);return app
def close_app(app):keys('-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'App did not close')
try:
    png(LIBRARY/'00-unapplied.png',96,64,lambda x,y:red)
    png(LIBRARY/'01-unapplied.png',96,64,lambda x,y:(200,200,20))
    desktop=ARTIFACTS/'desktop.png';custom=ARTIFACTS/'custom image.png';replacement=ARTIFACTS/'replacement.png'
    for path,color in [(desktop,blue),(custom,red),(replacement,green)]:png(path,96,64,lambda x,y,c=color:c)
    settings.parent.mkdir(parents=True)
    write_data(settings, dict(background_opacity=100,backdrop='desktop'))
    write_data(settings.parent/'transitions.toml', dict(effect='instant'))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    ctl('apply',desktop)
    app=open_app('desktop-backdrop')
    wait_for(lambda:pixel()==(21,25,31),'Removed desktop backdrop still draws a wallpaper')
    assert 'backdrop' not in save()
    keys('-k','Home');wait_for(lambda:pixel()==blue,'Transparent panel hid the desktop')
    keys('-k','End');wait_for(lambda:pixel()==(21,25,31),'Opaque panel retained the desktop image')
    keys('-k','Escape','-k','Right','-k','F3')
    wait_for(lambda:pixel()==(21,25,31),'Browsing restored the desktop backdrop')
    ctl('apply',replacement)
    keys('-k','Home');wait_for(lambda:pixel()==green,'Transparent panel did not show the changed desktop')
    keys('-k','End');wait_for(lambda:pixel()==(21,25,31),'Applying a wallpaper restored the app image')
    close_app(app)
    # Existing custom images must not render or change any retained settings.
    write_data(settings, dict(background_opacity=50,glass_buttons=False,frosting=35,
                                       backdrop='custom',backdrop_path=str(custom)))
    app=open_app('obsolete-custom-backdrop')
    wait_for(lambda:tinted(green),'Old custom image still draws inside the app')
    keys('b','i')
    state=save()
    assert state==dict(version=1,background_opacity=50,glass_buttons=False,frosting=35,colour_source='builtin'), state
    ctl('apply',desktop)
    wait_for(lambda:tinted(blue),'Transparent panels did not reveal the changed desktop')
    sp.run(['grim',str(ARTIFACTS/'appearance-without-backdrop.png')],env=env,check=True)
    close_app(app);app=open_app('reopened')
    wait_for(lambda:tinted(blue),'Retained appearance settings did not survive reopening')
    close_app(app)
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))))
except Exception:
    print('Observed pixel:',pixel(),flush=True)
    print('Wallpaper status:',ctl('status'),flush=True)
    sp.run(['grim',str(ARTIFACTS/'failure.png')],env=env,check=True)
    raise
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
