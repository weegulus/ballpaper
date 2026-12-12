#!/usr/bin/env python3
"""Library effect selection, rendered apply, persistence and separation from Schedule."""
from settings_io import read_data, write_data
import json,os,subprocess as sp,time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),
         XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER=os.environ.get('BALLPAPER_TEST_RENDERER','pixman'),
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
         HTTPS_PROXY='http://127.0.0.1:1',https_proxy='http://127.0.0.1:1')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE'):env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
settings=ARTIFACTS/'config/ballpaper/library-transitions.toml'
schedule=settings.with_name('transitions.toml')
def keys(*args):
    sp.run(['wtype','-s','100',*args,'-s','80'],env=env,check=True)
    time.sleep(.4)
def saved():return read_data(settings)
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def frame():
    raw=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
    return raw.split(b'\n',3)[3]
def pixel(data,x,y):return tuple(data[(y*1440+x)*3:(y*1440+x)*3+3])
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
try:
    png(LIBRARY/'green.png',320,200,lambda x,y:(40,210,70))
    settings.parent.mkdir(parents=True)
    write_data(schedule, dict(version=1,effect='instant',duration_ms=700,window_reveal_duration_ms=1100))
    original_schedule=schedule.read_text()
    baseline=ARTIFACTS/'red.png';png(baseline,320,200,lambda x,y:(230,40,50))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    daemon=start([str(BIN/'ballpaperd')],env,'daemon')
    wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon')
    ctl('apply',baseline)
    wait_for(lambda:ctl('status')['outputs'][0]['current'] is not None,'No baseline')
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def click(x,y):
        for command in (f'move {x} {y} 1440 1000','click'):
            pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
        time.sleep(.3)
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'app')
    time.sleep(.8);shot('library-toolbar')
    click(1330,145);shot('library-effect-settings')
    click(450,296);keys('-k','Home','-k','Down','-k','Down','-k','Down','-k','Return')
    assert saved()['effect']=='wipe',saved()
    click(787,338)
    assert saved()['duration_ms']==2500,saved()
    click(1300,296);keys('-k','Home','-k','Return')
    assert saved()['direction']=='left'
    click(1395,470)
    assert saved()['window_reveal_start_percent']==100,saved()
    click(443,524)
    assert saved()['window_reveal_duration_ms']==1000,saved()
    assert schedule.read_text()==original_schedule,'Library controls changed Schedule'
    shot('independent-library-wipe')
    keys('-k','Escape')
    # Applying from Library must use Wipe even though the schedule is Instant.
    keys('-k','Return')
    samples=[];begin=time.monotonic()
    while time.monotonic()-begin<1.2:
        data=frame();samples.append((pixel(data,20,500),pixel(data,1420,500)))
    red,green=(230,40,50),(40,210,70)
    assert any({a,b}=={red,green} for a,b in samples),('Library did not render its chosen Wipe',samples)
    time.sleep(3)
    assert ctl('status')['outputs'][0]['current']['path']==str(LIBRARY/'green.png')
    for view in range(1,9):
        keys('-k',str(view))
        assert saved()['effect']=='wipe' and saved()['window_reveal_duration_ms']==1000
    click(1330,145);click(300,570)
    assert saved()['window_reveal_duration_ms']==900 and saved()['effect']=='wipe'
    assert saved()['window_reveal_start_percent']==70
    keys('-k','Escape')
    sp.run(['swaymsg','[app_id="ballpaper"] fullscreen disable, floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.3);shot('library-compact');click(620,145);shot('library-effect-compact')
    click(360,296);keys('-k','Home','-k','Down','-k','Down','-k','Down','-k','Down','-k','Down','-k','Down','-k','Return')
    assert saved()['effect']=='slat-turn','Studio effects unavailable from compact Library'
    keys('-k','Page_Down');shot('window-reveal-compact-scrolled')
    keys('-k','Escape')
    assert schedule.read_text()==original_schedule,'Library changes altered the schedule'
    # Restart and select the next effect: the menu must start from saved Spinning slats.
    stop(app)
    app=start([str(BIN/'ballpaper'),'--directory',str(LIBRARY)],env,'reopened');time.sleep(.8)
    click(1330,145);click(450,296);keys('-k','Down','-k','Return')
    assert saved()['effect']=='photo-cutout','Library effect selection was not restored'
    assert schedule.read_text()==original_schedule
    print(json.dumps({'result':'passed','artifacts':str(ARTIFACTS)},indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
