#!/usr/bin/env python3
"""Offline desktop checks for consistent Wallhaven forms, saved searches and bucket linking."""
from settings_io import read_data, write_data
import json, os, subprocess as sp, time, tomllib, sys
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='pixman',
         LIBGL_ALWAYS_SOFTWARE='1',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
         HTTPS_PROXY='http://127.0.0.1:1',https_proxy='http://127.0.0.1:1')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
if '--public-collections' in sys.argv:
    env.pop('HTTPS_PROXY',None);env.pop('https_proxy',None)
prefs=ARTIFACTS/'config/ballpaper'
def keys(*args):sp.run(['wtype','-s','80',*args,'-s','80'],env=env,check=True)
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def settings():return tomllib.loads((prefs/'wallhaven.toml').read_text())
try:
    png(LIBRARY/'green.png',120,80,lambda x,y:(30,190,70))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x900\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'app');time.sleep(1)
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def click(x,y):
        for command in (f'move {x} {y} 1280 900','click'):
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        time.sleep(.2)
    def field(x,y,value):click(x,y);keys(value,'-k','Return')
    if '--public-collections' in sys.argv:
        click(80,162);click(1050,100);field(400,235,'jrmnt');click(400,285)
        time.sleep(4);shot('public-collections')
        click(400,476)
        wait_for(lambda:len(list((ARTIFACTS/'cache/ballpaper/wallhaven').glob('*.jpg')))>=5,'Public collection thumbnails did not load',timeout=35)
        time.sleep(1);shot('collection-gallery')
        click(1100,100);time.sleep(4);shot('wallpaper-details')
        assert app.poll() is None
        print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS),checks=['public collection listing','collection contents','details'])),flush=True)
        raise SystemExit(0)
    click(80,162);shot('discover')
    click(700,100);shot('search')
    field(400,235,'nature -city')
    click(400,288);keys('-k','Home','-k','Down','-k','Down','-k','Return')
    field(400,510,'1920x1080');field(950,510,'16x9')
    field(400,710,'Quiet nature');click(400,766)
    wait_for(lambda:(prefs/'wallhaven.toml').exists(),'Saved search did not create TOML settings')
    saved=settings()['searches'][0]
    assert saved['name']=='Quiet nature' and saved['filters']['q']=='nature -city'
    assert saved['filters']['sorting']=='random' and saved['filters']['atleast']=='1920x1080'
    assert not (prefs/'wallhaven.json').exists()
    click(300,145);shot('saved-searches')
    click(950,260);shot('bucket-chooser')
    # The existing chooser and New bucket editor are used for remote sources too.
    click(430,858);keys('Wallhaven nature','-k','Return');time.sleep(.8)
    config=read_data(prefs/'buckets.toml')
    bucket=next(b for b in config['buckets'].values() if b['name']=='Wallhaven nature')
    assert len(bucket['wallhaven'])==1 and bucket['wallhaven'][0]['filters']==saved['filters']
    shot('linked-bucket')
    # Account form stays masked, and typed text is not written to preferences.
    click(80,162);click(700,145);field(400,280,'test-user')
    field(400,358,'exampleKeyForMaskingOnly');shot('account-key-masked')
    assert 'exampleKeyForMaskingOnly' not in (prefs/'wallhaven.toml').read_text()
    click(1050,100);shot('collections')
    # Compact layout uses the same controls and scroll behavior as other pages.
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('collections-compact')
    click(430,100);shot('search-compact');keys('-k','Page_Down');shot('search-compact-scrolled')
    assert app.poll() is None
    stop(app)
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'reopened');time.sleep(1)
    click(80,162);click(300,145);shot('saved-search-reopened')
    assert settings()['searches'][0]==saved
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
except Exception:
    shot('failure');raise
finally:
    for proc in reversed(processes):stop(proc)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
