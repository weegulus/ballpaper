#!/usr/bin/env python3
"""Schedule random-effect controls, persistence and shared-output application."""
import json, os, subprocess as sp, time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs
from settings_io import read_data, write_data

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='2',WLR_RENDERER='pixman',
         LIBGL_ALWAYS_SOFTWARE='1',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
prefs=ARTIFACTS/'config/ballpaper';prefs.mkdir(parents=True)
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def keys(*args):sp.run(['wtype','-s','80',*args,'-s','80'],env=env,check=True)
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def saved():return read_data(prefs/'transitions.toml')
try:
    for i,colour in enumerate(((220,30,30),(30,200,60),(40,60,210))):png(LIBRARY/f'{i}.png',96,64,lambda x,y,c=colour:c)
    # Seed actual legacy preferences so app startup exercises migration too.
    (prefs/'library-transitions.json').write_text(json.dumps(dict(version=1,effect='wipe',duration_ms=1700)))
    (prefs/'transitions.json').write_text(json.dumps(dict(version=1,effect='crossfade')))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x900 pos 0 0\noutput HEADLESS-2 mode 800x600 pos 1280 0\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    ctl('buckets','directory',LIBRARY);ctl('buckets','same-wallpaper','on');ctl('buckets','rotation','all',3600,'name')
    daemon=start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    sp.run(['swaymsg','focus output HEADLESS-1'],env=env,check=True,stdout=sp.DEVNULL)
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'app');time.sleep(1)
    original_library=(prefs/'library-transitions.toml').read_text()
    assert (prefs/'library-transitions.json.migrated').exists() and (prefs/'transitions.json.migrated').exists()
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def click(x,y):
        for command in (f'move {x} {y} 1280 900','click'):
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        time.sleep(.2)
    click(75,269);click(500,210);keys('-k','Home','-k','Down','-k','Return')
    assert saved()['selection']=='random';shot('random-all')
    click(500,210);keys('-k','End','-k','Return')
    assert saved()['selection']=='set' and saved()['effects']==['crossfade']
    click(400,403) # Add Slide.
    click(400,359) # Remove Crossfade.
    click(400,447) # Add Wipe.
    assert set(saved()['effects'])=={'slide','wipe'},saved()
    shot('random-set')
    # Compact layout retains controls and scrolls the full effect list.
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('random-set-compact');keys('-k','Page_Down');shot('random-set-compact-scrolled')
    assert app.poll() is None
    stop(app)
    assert (prefs/'library-transitions.toml').read_text()==original_library
    def settled():
        rows=ctl('status')['outputs']
        return rows if len(rows)==2 and all(r['current'] and not r['pending'] and not r['error'] for r in rows) else None
    rows=wait_for(settled,'Initial schedule did not settle')
    seen=set()
    for i in range(20):
        before=rows[0]['current']['path'];ctl('rotation','next')
        def changed():
            current=settled()
            return current if current and current[0]['current']['path']!=before else None
        rows=wait_for(changed,'Scheduled wallpaper did not change')
        assert rows[0]['current']['path']==rows[1]['current']['path']
        effects=[r['current']['transition_effect'] for r in rows]
        assert effects[0]==effects[1] and effects[0] in ('slide','wipe'),effects
        seen.add(effects[0])
        if len(seen)==2:break
    assert len(seen)==2,seen
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'reopened');time.sleep(1)
    click(75,269);shot('random-set-reopened');assert saved()['selection']=='set'
    assert (prefs/'library-transitions.toml').read_text()==original_library
    assert app.poll() is None
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS),effects=sorted(seen))),flush=True)
finally:
    for proc in reversed(processes):stop(proc)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
