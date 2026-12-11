#!/usr/bin/env python3
"""Random schedule draws survive polling/restarts and control actual wallpaper changes."""
import json,os,subprocess as sp,time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,stop,wait_for,processes,logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
state_path=ARTIFACTS/'state/ballpaper/state.json'
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def checkpoint():
    state=json.loads(state_path.read_text())
    saved=next((c for c in state['contexts'].values() if 'rotation_timer' in c),None)
    if saved is None:raise KeyError('Timer is being drawn for the new cycle')
    return saved
def current():return ctl('status')['outputs'][0]['current']
def configure(low,high,enabled=True):
    path=prefs/'buckets.json';config=json.loads(path.read_text());b=config['buckets']['all']
    b.update(interval_seconds=low,interval_max_seconds=high,rotation_enabled=enabled)
    temporary=path.with_suffix('.new');temporary.write_text(json.dumps(config));temporary.replace(path)
try:
    for i in range(3):png(LIBRARY/f'{i}.png',96,64,lambda x,y,i=i:(40+i*60,70,180))
    (prefs/'transitions.json').write_text(json.dumps(dict(effect='instant')))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 800x600\nseat seat0 fallback true\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    ctl('buckets','directory',LIBRARY);ctl('buckets','rotation','all',0,'name')
    configure(8,12)
    daemon=start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No service')
    initial=wait_for(checkpoint,'No saved random wait');timer=initial['rotation_timer'];started=initial['changed_at']
    assert 8<=timer['seconds']<=12
    time.sleep(.6);assert checkpoint()['rotation_timer']==timer,'Polling rerolled the wait'
    stop(daemon)
    daemon=start([str(BIN/'ballpaperd')],env,'restarted-daemon')
    wait_for(lambda:current() is not None,'Restart did not restore wallpaper');time.sleep(.6)
    restored=checkpoint()
    assert restored['rotation_timer']==timer and restored['changed_at']==started,('Restart reset the wait',initial,restored)
    configure(2,3)
    wait_for(lambda:checkpoint()['rotation_timer']['minimum']==2,'Range edit was not loaded')
    changes=[];previous=current();begin=time.monotonic()
    while time.monotonic()-begin<11:
        row=current()
        if row['path']!=previous['path']:
            changes.append((row['changed_at']-previous['changed_at'],row['path']))
            previous=row
        time.sleep(.1)
    assert len(changes)>=3 and all(2<=delay<=4 for delay,path in changes),changes
    configure(2,3,False);time.sleep(1.5);chosen=current()['path'];time.sleep(4)
    assert current()['path']==chosen,'Disabled schedule continued rotating'
    config=json.loads((prefs/'buckets.json').read_text())['buckets']['all']
    assert config['interval_seconds']==2 and config['interval_max_seconds']==3,'Disable erased the range'
    (ARTIFACTS/'timing-results.json').write_text(json.dumps(dict(initial=timer,changes=changes),indent=2))
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
