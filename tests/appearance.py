#!/usr/bin/env python3
"""Real alpha compositing, glass interaction and persisted appearance in private Sway."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from pathlib import Path
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_STATE_HOME=str(ARTIFACTS/'state'),
           XDG_CONFIG_HOME=str(ARTIFACTS/'config'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='gles2', LIBGL_ALWAYS_SOFTWARE='1',
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
if 'BALLPAPER_TEST_BIN' in os.environ:
    env.pop('BALLPAPER_LIBRARY_ASSETS_DIR', None)
background = (40, 100, 180)
png(LIBRARY/'blue.png',96,64,lambda x,y:background)
config = ARTIFACTS/'sway.conf'
config.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfor_window [app_id="ballpaper"] border none\n')
settings = ARTIFACTS/'config/ballpaper/appearance.toml'

def keys(*args):
    sp.run(['wtype','-s','150',*args,'-s','120'],env=env,check=True)

def screen():
    data = sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
    magic,size,depth,pixels = data.split(b'\n',3)
    w,h = map(int,size.split())
    assert (w,h) == (1440,1000)
    return pixels

def pixel(pixels,x,y):
    return tuple(pixels[(y*1440+x)*3:(y*1440+x)*3+3])

def opacity_matches(percent):
    pixels = screen()
    for x,color in ((500,(21,25,31)),(50,(16,19,25))):
        expected = tuple(round(c*percent/100+b*(1-percent/100)) for c,b in zip(color,background))
        if any(abs(a-b)>2 for a,b in zip(pixel(pixels,x,850),expected)):
            return False
    return True

def screenshot(name):
    sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)

try:
    start(['sway','-c',str(config)],env,'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Sway did not start')
    env['SWAYSOCK'] = str(wait_for(lambda: next(RUNTIME.glob('sway-ipc.*.sock'), None), 'Sway IPC did not start'))
    start([str(BIN/'ballpaperd')],env,'daemon')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(),'Daemon did not start')
    sp.run([str(BIN/'ballpaperctl'),'apply',str(LIBRARY/'blue.png')],env=env,check=True,stdout=sp.DEVNULL)
    wait_for(lambda: pixel(screen(),500,850)==background,'Background not ready')
    app = start([str(BIN/'ballpaper'),'--appearance','--directory',str(LIBRARY)],env,'settings')
    wait_for(lambda: opacity_matches(75),'Default background opacity incorrect')
    keys('-k','F3')
    time.sleep(.2)
    baseline=screen()
    button = pixel(baseline,1380,284)
    assert sum(pixel(baseline,1380,277)) > sum(pixel(baseline,1380,301)), 'Glass reflection missing'
    for key,percent in (('Home',0),('End',100)):
        keys('-k',key)
        wait_for(lambda: opacity_matches(percent),f'{percent}% opacity did not reach body and sidebar')
        pixels=screen()
        assert pixel(pixels,1380,284)!=button, 'Glass still hides the changing backdrop'
        assert any(pixel(pixels,x,y)==(243,240,232) for y in range(25,58) for x in range(216,580)), 'Foreground text lost full opacity'
        screenshot('opacity-'+str(percent))
    keys(*sum((['-k','Left'] for _ in range(10)),[]),'-M','ctrl','s','-m','ctrl')
    wait_for(lambda: settings.exists() and read_data(settings)['background_opacity']==50,'Opacity not saved')
    wait_for(lambda: opacity_matches(50),'Half opacity did not render')
    screenshot('glass-appearance')
    keys('g')
    time.sleep(.2)
    flat=screen()
    assert pixel(flat,1380,277)==pixel(flat,1380,301), 'Flat switch retained glass gradient'
    keys('g')

    driver=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(driver)
    assert driver.stdout.readline().strip()=='ready'
    def pointer(command):
        driver.stdin.write(command+'\n');driver.stdin.flush()
        assert driver.stdout.readline().strip()=='ok'
    pointer('move 500 600 1440 1000');time.sleep(.2)
    before=pixel(screen(),290,950)
    pointer('move 290 950 1440 1000')
    wait_for(lambda: pixel(screen(),290,950)!=before,'Glass hover feedback missing')
    screenshot('glass-hover')
    pointer('move 514 208 1440 1000');pointer('down')
    pointer('move 1112 208 1440 1000');pointer('up')
    wait_for(lambda: opacity_matches(75),'Opacity slider drag failed')
    assert read_data(settings)['background_opacity']==50,'Preview unexpectedly saved'
    keys('-M','ctrl','s','-m','ctrl')
    wait_for(lambda: read_data(settings)['background_opacity']==75,'Slider value not saved')
    keys('-k','Home')
    wait_for(lambda: opacity_matches(0),'Zero opacity preview failed')
    # Sway has no client blur protocol. Frosting should add a readable tint to
    # controls without changing the surrounding transparent app surface.
    pointer('move 500 600 1440 1000')
    keys(*sum((['-k','Down'] for _ in range(20)),[]));clear_fallback=screen()
    keys(*sum((['-k','Up'] for _ in range(20)),[]));tinted_fallback=screen()
    assert sum(pixel(tinted_fallback,1380,300)) < sum(pixel(clear_fallback,1380,300)), 'Missing blur did not enable tinted controls'
    assert pixel(tinted_fallback,500,850)==pixel(clear_fallback,500,850), 'Fallback changed body opacity'
    screenshot('desktop-tint-fallback')
    keys(*sum((['-k','Down'] for _ in range(10)),[]))
    pointer('move 1212 955 1440 1000');pointer('click')
    wait_for(lambda: opacity_matches(75),'Revert failed to restore saved appearance')
    keys('-k','Escape','-k','Escape')
    wait_for(lambda: app.poll() is not None,'App did not close')
    app=start([str(BIN/'ballpaper'),'--appearance','--directory',str(LIBRARY)],env,'reopened-settings')
    wait_for(lambda: opacity_matches(75),'Saved opacity did not survive reopening')
    keys('-k','F3')
    pointer('move 813 372 1440 1000');pointer('down');pointer('up')
    keys('-M','ctrl','s','-m','ctrl')
    wait_for(lambda: read_data(settings)['frosting']==50,'Frosting slider/save failed')
    # Check the minimum supported window size separately from the fullscreen screenshots.
    sp.run(['swaymsg','[app_id="ballpaper"] fullscreen disable, floating enable, resize set width 720 px height 540 px'],env=env,stdout=sp.DEVNULL,check=True)
    time.sleep(.3);screenshot('compact-appearance')
    keys('-k','Escape','-k','Escape')
    wait_for(lambda: app.poll() is not None,'Reopened app did not close')
    print(json.dumps({'result':'passed','artifacts':str(ARTIFACTS),'checks':[
        '0/50/75/100% true body/sidebar alpha','opaque text/translucent buttons','glass reflection','frosting persistence','hover feedback',
        'flat option','slider drag','preview/save/revert','restart persistence','compact layout']},indent=2),flush=True)
except Exception:
    try:
        pixels=screen()
        print('Observed body/sidebar:',pixel(pixels,500,850),pixel(pixels,50,600),flush=True)
        screenshot('failure')
    except Exception:
        pass
    raise
finally:
    for proc in reversed(processes): stop(proc)
    for log in logs: log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
