#!/usr/bin/env python3
"""Schedule owns swap effects and fixed/random durations, including compact editing."""
from settings_io import read_data, write_data
import json,os,subprocess as sp,time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,stop,wait_for,processes,logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='pixman',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
prefs=ARTIFACTS/'config/ballpaper'
def bucket():return read_data(prefs/'buckets.toml')['buckets']['all']
def effect():return read_data(prefs/'transitions.toml')
def keys(*args):
    sp.run(['wtype','-s','60',*args,'-s','100'],env=env,check=True);time.sleep(.2)
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
try:
    png(LIBRARY/'a.png',120,80,lambda x,y:(35,95,210))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1024x768\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    daemon=start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No service')
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(LIBRARY)],env,'app');time.sleep(.8)
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True);processes.append(pointer)
    assert pointer.stdout.readline().strip()=='ready'
    schedule_offset=64
    def click(x,y):
        if x>190:y+=schedule_offset
        for command in (f'move {x} {y} 1024 768','click'):
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        time.sleep(.15)
    click(75,269);shot('schedule-initial')
    click(500,258);keys('-k','Home','-k','Down','-k','Down','-k','Down','-k','Return')
    wait_for(lambda:effect()['effect']=='wipe','Schedule effect did not save')
    click(583,300);assert effect()['duration_ms']==2500,effect()
    click(900,258);keys('-k','End','-k','Return');assert effect()['direction']=='down'
    # Editing fields stays on Schedule, with both effect and bucket controls visible.
    click(412,418);keys('1','-k','Tab','30','-k','Tab','5');shot('fixed-duration-inline')
    click(948,418);wait_for(lambda:bucket()['interval_seconds']==5405,'Mixed duration did not save')
    assert bucket()['interval_max_seconds']==5405 and bucket()['rotation_enabled']
    click(280,418);keys('-k','End','-k','Return')
    click(412,418);keys('0','-k','Tab','15','-k','Tab','0')
    click(412,458);keys('2','-k','Tab','0','-k','Tab','0');shot('random-range-inline')
    click(948,418);wait_for(lambda:bucket()['interval_max_seconds']==7200,'Random range did not save')
    assert bucket()['interval_seconds']==900
    click(600,502);keys('-k','End','-k','Return');assert bucket()['order']=='oldest' and bucket()['interval_max_seconds']==7200
    click(940,378);assert not bucket()['rotation_enabled'] and bucket()['interval_seconds']==900
    click(940,378);assert bucket()['rotation_enabled'] and bucket()['interval_max_seconds']==7200
    shot('schedule-saved')
    # Reversed range preserves the saved configuration; Escape cancels inline edits.
    before=bucket();click(412,458);keys('0');click(948,418)
    assert bucket()==before,'Invalid range replaced saved timing'
    shot('invalid-range');keys('-k','Escape')
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('schedule-compact')
    # Scroll the fixed-effect card upward to keep the interval fields visible.
    for command in ('move 600 300 1024 768','smooth 64'):
        pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
    time.sleep(.2);schedule_offset=0
    click(412,458);keys('3');shot('random-range-compact-inline');click(644,418)
    wait_for(lambda:bucket()['interval_max_seconds']==10800,'Compact maximum input did not save')
    keys('-k','Page_Down');shot('schedule-compact-scrolled')
    click(75,197);shot('buckets-without-library-folder')
    click(75,128);shot('library-without-swap-controls')
    assert effect()['effect']=='wipe' and effect()['duration_ms']==2500 and effect()['direction']=='down'
    assert app.poll() is None,'Schedule editor crashed'
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
except Exception:
    shot('failure');raise
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
