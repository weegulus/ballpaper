#!/usr/bin/env python3
"""Exercise Fan controls, four edges, layer switching, application and compact UI."""
from settings_io import read_data, write_data
import json, os, subprocess as sp, time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs

env=dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='gles2',
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK'):env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
config=ARTIFACTS/'config/ballpaper/layer.toml'
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','100'],env=env,check=True)
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def save():
    keys('-M','ctrl','s','-m','ctrl')
    return read_data(config)
def row(index):
    # Aim angle follows Spread; retain the other controls' semantic indices here.
    index+=index>=3
    keys('-k','8',*['-k' if n%2==0 else 'Down' for n in range(index*2)])
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def filled():
    raw=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
    _,size,_,pixels=raw.split(b'\n',3);w,h=map(int,size.split())
    # Every fixture channel is at least 40. Dark pixels expose the underlying
    # desktop/settings through unintended gaps (allow tiny raster rounding).
    for y in range(7,h,19):
        for x in range(7,w,19):
            rgb=pixels[(y*w+x)*3:(y*w+x)*3+3]
            assert sum(rgb)>=110,('Unexpected radial gap',x,y,list(rgb))
def unsplit_rear():
    raw=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
    _,size,_,pixels=raw.split(b'\n',3);w,h=map(int,size.split())
    # With the focus at (25%,15%) and facing right, the rear slice straddles
    # this horizontal ray. Both halves must show the same solid fixture.
    x,y=w//4-120,int(h*.15)
    above=pixels[((y-3)*w+x)*3:((y-3)*w+x)*3+3]
    below=pixels[((y+3)*w+x)*3:((y+3)*w+x)*3+3]
    assert max(abs(a-b) for a,b in zip(above,below))<=2,('Rear slice was split',list(above),list(below))
try:
    for i in range(16):
        png(LIBRARY/f'{i:02d}.png',320,200,lambda x,y,i=i:(40+(i*47)%190,40+(i*29)%190,40+(i*71)%190))
    conf=ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon failed')
    app=start([str(BIN/'ballpaper'),'--settings','--view','fan','--directory',str(LIBRARY)],env,'settings')
    time.sleep(.8);initial=save();assert initial['view']=='fan'
    hand=initial['layouts']['hand'];shot('fan-settings-first')
    keys('-k','Return');time.sleep(.7);shot('fan-default');filled();keys('-k','Escape');time.sleep(.3)
    for index,key,expected in [(2,'fan_spread_degrees',345),(3,'fan_wallpaper_count',13),
                               (4,'fan_gap_px',2),(6,'focus_y_percent',105),(7,'focus_y_percent',100),
                               (8,'focus_x_percent',55),(9,'focus_x_percent',50),
                               (10,'fan_opening_percent',2),(11,'border_width',1)]:
        row(index);keys('-k','Left' if index==2 else 'Right');state=save()
        assert state['layouts']['fan'][key]==expected,(key,state['layouts']['fan'])
    assert state['layouts']['hand']==hand,'Fan changed Hand settings'
    row(13);keys('-k','Right');assert save()['layouts']['fan']['transition']=='instant'
    for edge in ('bottom','left','top','right'):
        row(5);assert save()['layouts']['fan']['edge']==edge
        keys('-k','Return');time.sleep(.6);shot('fan-'+edge);keys('-k','Escape');time.sleep(.3)
        keys('-k','Right')
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position center'],env=env,check=True,stdout=sp.DEVNULL)
    for index in (2,6,10,13):row(index);shot('compact-fan-'+str(index))
    keys('-k','Escape','-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'Settings did not close')
    for x,y,edge in ((50,100,'bottom'),(25,15,'left')):
        sample=json.loads(json.dumps(initial));sample['layouts']['fan'].update(focus_x_percent=x,focus_y_percent=y,edge=edge)
        write_data(config, sample)
        app=start([str(BIN/'ballpaper'),'--layer','--view','fan'],env,'radial-'+edge)
        time.sleep(.7);filled();shot('radial-'+edge)
        if edge=='left':unsplit_rear()
        for _ in range(3):
            keys('-k','Right');filled()
        if edge=='left':
            time.sleep(.4);unsplit_rear();shot('radial-left-moved')
        keys('-k','Escape');wait_for(lambda:app.poll() is not None,'Radial layer did not close')
    # Restore the default geometry for predictable pointer coordinates.
    initial['layouts']['fan']['transition']='instant';write_data(config, initial)
    app=start([str(BIN/'ballpaper'),'--layer','--view','hand','--directory',str(LIBRARY)],env,'layer')
    time.sleep(.6);keys('-k','8');time.sleep(.5)
    assert read_data(config.with_name('buckets.toml'))['buckets']['all']['picker_view']=='fan'
    keys('-k','g');assert read_data(config.with_name('buckets.toml'))['buckets']['all']['picker_view']=='slices'
    assert read_data(config)['view']=='fan','Layer shortcut changed the global default'
    keys('-k','8','-k','Right');time.sleep(.6)
    pointer=sp.Popen(
        [str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    for command in ('move 720 400 1440 1000','click'):
        pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
    wait_for(lambda:app.poll() is not None,'Fan click did not apply and close')
    assignment=ctl('status')['outputs'][0]['current']
    assert assignment['picker']=='fan' and assignment['path']==str(LIBRARY/'01.png'),assignment
    app=start([str(BIN/'ballpaper'),'--view','fan','--directory',str(LIBRARY),'--windowed'],env,'main')
    time.sleep(.7);shot('fan-main');keys('-k','F2');time.sleep(.3)
    assert save()['view']=='fan','Main Fan lost its settings profile'
    keys('-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'Main app did not close')
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS)),indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
