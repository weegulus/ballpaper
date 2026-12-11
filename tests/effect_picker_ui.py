#!/usr/bin/env python3
"""Choose both picker animation roles through the unified effect library."""
import json,os,subprocess as sp,time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,stop,wait_for,processes,logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
config=ARTIFACTS/'config/ballpaper/layer.json';config.parent.mkdir(parents=True)
def keys(*args):sp.run(['wtype','-s','65',*args,'-s','45'],env=env,check=True)
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
try:
    for i in range(4):png(LIBRARY/f'{i}.png',200,120,lambda x,y,i=i:(30+i*40,90,180))
    config.write_text(json.dumps(dict(version=1,view='slices',directory=str(LIBRARY))))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1024x768\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    app=start([str(BIN/'ballpaper'),'--settings','--view','slices','--directory',str(LIBRARY)],env,'ui');time.sleep(1)
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True);processes.append(pointer)
    assert pointer.stdout.readline().strip()=='ready'
    def point(cmd):pointer.stdin.write(cmd+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
    def click(x,y):point(f'move {x} {y} 1024 768');point('click');time.sleep(.2)
    for _ in range(7):keys('-k','Down')
    # Open each Browse context, then actually change its role before assigning.
    # This catches a menu that opens but silently ignores the selected role.
    for field,query,expected,role in [('expansion_effect','spinning slats','slat-turn',1),('departure_effect','scatter','scatter',0)]:
        shot(field+'-control')
        click(950,636);time.sleep(1);shot(field+"-opened")
        click(900,188)
        click(900,240+role*40)
        time.sleep(1) # A new role may compile its preview shaders before accepting input.
        keys('-M','ctrl','f','-m','ctrl',query,'-k','Return');time.sleep(.2);shot(field+'-library')
        click(350,250);keys('-M','ctrl','s','-m','ctrl')
        wait_for(lambda:json.loads(config.read_text())['layouts']['slices'].get(field)==expected,'Role assignment failed: '+field)
        keys('-k','Up','-k','Down')
    saved=json.loads(config.read_text())
    assert saved['layouts']['slices']['departure_effect']=='scatter' and saved['layouts']['slices']['expansion_effect']=='slat-turn','Assigning one role overwrote the other'
    assert 'selection_effect' not in saved['layouts']['slices'],'Retired picker transition was saved'
    click(500,142);time.sleep(.55);shot('combined-preview')
    keys('-k','Escape');time.sleep(.15)
    assert json.loads(config.read_text())==saved,'Preview altered settings'
    keys('-k','F4');time.sleep(.2)
    click(900,188);keys('-k','Down','-k','Down','-k','Down','-k','Return')
    keys('-M','ctrl','f','-m','ctrl','spinning slats','-k','Return');point('move 350 250 1024 768');time.sleep(.35);shot('expansion-library-preview')
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position center'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.4);shot('compact-library')
    assert app.poll() is None,'Effects UI crashed'
    for log in logs:log.flush()
    errors=(ARTIFACTS/'ui.log').read_text(errors='replace')
    assert 'Shader compilation failed' not in errors and 'Shader link failed' not in errors,errors
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
