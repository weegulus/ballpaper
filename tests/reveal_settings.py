#!/usr/bin/env python3
"""Exercise shared Library/Wallhaven effects and reveal controls, including compact UI."""
import json,os,subprocess as sp,time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),
         XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER=os.environ.get('BALLPAPER_TEST_RENDERER','gles2'),
         HTTPS_PROXY='http://127.0.0.1:1',https_proxy='http://127.0.0.1:1')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE'):env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
settings=ARTIFACTS/'config/ballpaper/transitions.json'
def keys(*args):
    sp.run(['wtype','-s','100',*args,'-s','80'],env=env,check=True)
    time.sleep(.4)
def saved():return json.loads(settings.read_text())
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
try:
    png(LIBRARY/'green.png',320,200,lambda x,y:(40,210,70))
    settings.parent.mkdir(parents=True)
    settings.write_text(json.dumps(dict(version=1,effect='wipe',direction='up',duration_ms=1500,preview_interval_ms=3000)))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def click(x,y):
        for command in (f'move {x} {y} 1440 1000','click'):
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        time.sleep(.3)
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'app')
    time.sleep(.8);shot('library-toolbar')
    click(1330,145);shot('window-reveal')
    # Sliders use their full horizontal track; choose values by track fraction.
    click(443,328)
    assert saved()['window_reveal_duration_ms']==1000,saved()
    assert (saved()['effect'],saved()['direction'],saved()['duration_ms'])==('wipe','up',1500)
    assert saved()['window_reveal_start_percent']==70,'Retired start control changed'
    keys('-k','Escape')
    for view in range(1,9):
        keys('-k',str(view))
        assert saved()['effect']=='wipe' and saved()['window_reveal_duration_ms']==1000
    click(1330,145);click(300,428)
    assert saved()['window_reveal_duration_ms']==900 and saved()['effect']=='wipe'
    keys('-k','Escape')
    sp.run(['swaymsg','[app_id="ballpaper"] fullscreen disable, floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('library-compact');click(620,145);shot('window-reveal-compact')
    click(348,328)
    assert saved()['window_reveal_duration_ms']==1400,saved()
    keys('-k','Page_Down');shot('window-reveal-compact-scrolled')
    keys('-k','Escape')
    print(json.dumps({'result':'passed','artifacts':str(ARTIFACTS)},indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
