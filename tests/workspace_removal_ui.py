#!/usr/bin/env python3
"""Remove stale saved assignments without changing live workspaces or wallpapers."""
import json, os, socket, subprocess as sp, threading, time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),UMBRIEL_SOCKET=str(RUNTIME/'umbriel.sock'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='pixman',LIBGL_ALWAYS_SOFTWARE='1')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key,None)
image=LIBRARY/'wallpaper.png';png(image,96,64,lambda x,y:(40,80,120));original=image.read_bytes()
prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
(prefs/'appearance.json').write_text(json.dumps(dict(background_opacity=100)))
(prefs/'transitions.json').write_text(json.dumps(dict(effect='instant')))
selector=lambda value:json.dumps(value,separators=(',',':'))
live=selector(['name','Current work'])
old_unnamed=selector(['id','previous-session','ws-2'])
old_named=selector(['name','Old work'])
config=dict(version=1,active_bucket='all',directory=str(LIBRARY),workspace_wallpapers_enabled=True,
            buckets={'all':dict(name='All wallpapers',members=[],interval_seconds=0,order='shuffle')},
            workspaces={live:{'bucket':'all'},old_unnamed:{'path':str(image)},old_named:{'bucket':'all'}})
settings=prefs/'buckets.json';settings.write_text(json.dumps(config))
def bindings():return json.loads(settings.read_text())['workspaces']
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*args],env=env))
server=socket.socket(socket.AF_UNIX);server.bind(env['UMBRIEL_SOCKET']);server.listen();clients=[]
def snapshots():
    while True:
        try:
            client,_=server.accept();clients.append(client)
            client.sendall((json.dumps(dict(event='workspaces',data=[dict(id='ws-1',named=True,name='Current work',active=True,output='HEADLESS-1',index=1,window_count=1)]))+'\n').encode())
        except OSError:return
threading.Thread(target=snapshots,daemon=True).start()
def point(command):
    pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
def click(x,y):point(f'move {x} {y} 1000 900');point('click');time.sleep(.12)
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
try:
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1000x900\nseat seat0 fallback true\ndefault_border none\nfocus_follows_mouse no\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Sway did not start')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start([str(BIN/'ballpaperd')],env,'daemon')
    wait_for(lambda:ctl('workspaces').get('connected'),'Workspace service did not connect')
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(LIBRARY)],env,'picker');time.sleep(.7)
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 1000 px height 900 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    click(75,233);time.sleep(.5);shot('workspaces-before-removal')
    click(900,455)
    wait_for(lambda:old_unnamed not in bindings(),'Previous-session unnamed assignment did not disappear')
    assert bindings()=={live:{'bucket':'all'},old_named:{'bucket':'all'}}
    sp.run(['swaymsg','[app_id="ballpaper"] resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('workspaces-compact-remove')
    click(620,455)
    wait_for(lambda:bindings()=={live:{'bucket':'all'}},'Unavailable named assignment did not disappear')
    click(620,317);assert bindings()=={live:{'bucket':'all'}},'Live workspace gained a removal action'
    click(75,125);click(75,233);time.sleep(.4);shot('workspaces-after-removal')
    assert bindings()=={live:{'bucket':'all'}} and image.read_bytes()==original
    assert json.loads(settings.read_text())['buckets']==config['buckets']
    print('Passed: remove named and unnamed stale cards, compact controls, persistence, live assignments and original files retained')
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    for client in clients:client.close()
    server.close()
    print('Artifacts:',ARTIFACTS)
