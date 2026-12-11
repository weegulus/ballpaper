#!/usr/bin/env python3
"""Picker expansion stays intact despite legacy selection transitions."""
import argparse, json, os, subprocess as sp, time
from pathlib import Path
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs

parser=argparse.ArgumentParser()
parser.add_argument('--slats',action='store_true',help='Focus rendering checks on the original Studio slats and its compositions')
args=parser.parse_args()

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_STATE_HOME=str(ARTIFACTS/'state'),
    XDG_CONFIG_HOME=str(ARTIFACTS/'config'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
    WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='gles2',
    LIBGL_ALWAYS_SOFTWARE='1', BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
    DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key,None)
red, green, blue = (230,40,50), (40,210,70), (35,95,210)
settings = ARTIFACTS/'config/ballpaper'
settings.mkdir(parents=True)
views = ['slices','depth','wall','hex','sandy','hand','collection','fan']

def ctl(*args): return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str,args)],env=env))
def current():
    row=ctl('status')['outputs'][0]
    return row['current']['path'] if row['current'] and not row['pending'] else None
def keys(*args): sp.run(['wtype','-s','70',*args,'-s','30'],env=env,check=True)
def frame(name=None):
    raw=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
    if name:(ARTIFACTS/(name+'.ppm')).write_bytes(raw)
    return raw.split(b'\n',3)[3]
def coverage(data,color):
    return sum(tuple(data[i:i+3])==color for i in range(0,len(data),3*29))/len(range(0,len(data),3*29))
def configure(view,effect,expansion='unfold',duration=1400):
    (settings/'layer.json').write_text(json.dumps(dict(version=1,view=view,directory=str(LIBRARY),
        layouts={view:dict(departure_effect='scatter',departure_duration_ms=700,
            expansion_effect=expansion,expansion_duration_ms=duration,selection_effect=effect,
            selection_duration_ms=duration,fullscreen_hold_ms=500)})))
def launch(view,name):
    app=start([str(BIN/'ballpaper'),'--layer','--view',view,'--directory',str(LIBRARY)],env,name)
    time.sleep(.55)
    assert app.poll() is None,(name,'Picker failed to open')
    return app

try:
    for i in range(12):png(LIBRARY/f'{i:02d}.png',320,180,lambda x,y,c=blue if i==0 else red:c)
    window_library=ARTIFACTS/'window';window_library.mkdir()
    png(window_library/'green.png',320,180,lambda x,y:green)
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1024x768\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    daemon=start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Service failed')
    (settings/'transitions.json').write_text(json.dumps(dict(version=1,effect='instant',window_reveal_duration_ms=400)))
    ctl('apply',LIBRARY/'01.png');wait_for(lambda:current()==str(LIBRARY/'01.png'),'Initial wallpaper failed')
    window=start([str(BIN/'ballpaper'),'--effects','--directory',str(window_library)],env,'underlying-window')
    time.sleep(1);keys('-k','Return','-k','F11')
    wait_for(lambda:coverage(frame(),green)>.2,'Underlying real window missing')
    live_scene=frame();baseline=coverage(live_scene,green)
    results=[]
    cases=[(v,'workspace-glitch-phase','unfold') for v in views]
    cases += [('slices','ghostly-tear','unfold'),('fan','ghostly-tear','unfold'),
              ('slices','none','slat-turn'),('slices','workspace-glitch-phase','slat-turn'),('wall','ghostly-tear','slat-turn'),
              ('slices','workspace-transation-vhs-ripple','scatter')]
    community=json.loads((ROOT/'data/transitions/community/catalog.json').read_text())
    covered={effect for _,effect,_ in cases}
    cases += [('slices',row['id'],'unfold') for row in community if row['id'] not in covered | {'workspace-dust-cloud'}]
    cases += [('slices',effect,'unfold') for effect in ('crossfade','wipe','dissolve')]
    if args.slats:cases=[case for case in cases if case[2]=='slat-turn']
    for view,effect,expansion in cases:
        name=view+'-'+effect+'-'+expansion
        configure(view,effect,expansion);app=launch(view,name)
        before=frame(name+'-before');keys('-k','Return')
        rows=[];begin=time.monotonic();saved=False;lit_edges=False
        while app.poll() is None and time.monotonic()-begin<5:
            elapsed=time.monotonic()-begin
            data=frame(name+'-during' if not saved and elapsed>.55 else None)
            if elapsed>.55:saved=True
            rows.append((elapsed,coverage(data,blue),coverage(data,green)))
            if effect=='none' and expansion=='slat-turn' and .3<elapsed<1.2:
                # Original Studio slats have lit, volumetric ivory edges. Flat
                # strips of the solid-blue image cannot satisfy this check.
                # Exclude existing text and controls in the underlying window.
                lit_edges |= sum(r>100 and g>90 and b<r and abs(r-g)<50 and abs(r-live_scene[i*3])>20
                    for i,(r,g,b) in enumerate(zip(data[0::3],data[1::3],data[2::3])))>25
        assert app.poll()==0,(name,'Animation did not finish',app.poll(),rows[-4:],ctl('status'))
        assert current()==str(LIBRARY/'00.png'),(name,'Wrong wallpaper installed')
        assert coverage(frame(name+'-after'),green)>baseline-.025,(name,'Window not revealed')
        assert any(t<1.25 and b>.005 for t,b,g in rows),(name,'Selected image vanished')
        assert any(.3<t<1.25 and g>.05 for t,b,g in rows),(name,'No live window visible during expansion')
        settled=[(t,b,g) for t,b,g in rows if 1.4<t<1.7]
        assert settled and all(b>.98 and g<.005 for t,b,g in settled),(name,'Transition erased the selection before its hold',rows)
        assert rows[-1][0]>1.95,(name,'Hold or reveal was skipped',rows)
        if effect=='none' and expansion=='slat-turn':assert lit_edges,(name,'Original Studio slat lighting is missing')
        results.append(dict(view=view,effect=effect,expansion=expansion,samples=rows))
        print(name,'passed',flush=True)
    # A long departure delays the hold, without slowing the selected expansion.
    # Exercise both render paths and the reverse duration ordering.
    for view,departure,expansion in [('slices',2800,900),('fan',2800,900),('slices',700,2800)]:
        name=f'{view}-timing-{departure}-{expansion}'
        configure(view,'ghostly-tear',duration=expansion)
        config=json.loads((settings/'layer.json').read_text())
        config['layouts'][view]['departure_duration_ms']=departure
        (settings/'layer.json').write_text(json.dumps(config))
        app=launch(view,name);keys('-k','Return');begin=time.monotonic();rows=[]
        while app.poll() is None and time.monotonic()-begin<5:
            elapsed=time.monotonic()-begin;data=frame()
            rows.append((elapsed,coverage(data,blue),coverage(data,green)))
        assert app.poll()==0,(name,'Picker stalled')
        settled=[b for t,b,g in rows if expansion/1000+.05<t<3.05]
        assert settled and all(b>.98 for b in settled),(name,'Expansion slowed down or hold started early',rows)
        assert rows[-1][0]>3.45,(name,'Longer motion did not delay the end',rows)
        results.append(dict(view=view,departure=departure,expansion=expansion,samples=rows))
        print(name,'passed',flush=True)
    # Escape before installation keeps the previous assignment and restores the picker.
    ctl('apply',LIBRARY/'01.png');wait_for(lambda:current()==str(LIBRARY/'01.png'),'Reset failed')
    configure('slices','ghostly-tear',duration=2400);app=launch('slices','cancel')
    keys('-k','Return');time.sleep(.3);keys('-k','Escape');time.sleep(.2)
    assert app.poll() is None and current()==str(LIBRARY/'01.png'),'Cancellation applied wallpaper'
    assert coverage(frame('cancel-restored'),blue)>.005,'Cancellation lost selection'
    keys('-k','Escape');wait_for(lambda:app.poll() is not None,'Cancelled picker stuck')
    # Installation failure after expansion restores the original picker scene.
    configure('slices','ghostly-tear');app=launch('slices','failed-install')
    keys('-k','Return');time.sleep(.3)
    selected=LIBRARY/'00.png';original=selected.read_bytes();selected.unlink()
    time.sleep(2)
    assert app.poll() is None and current()==str(LIBRARY/'01.png'),'Failed install changed assignment'
    assert coverage(frame('failure-restored'),blue)>.005,'Failed install did not restore picker'
    selected.write_bytes(original);keys('-k','Escape');wait_for(lambda:app.poll() is not None,'Failed picker stuck')
    # Preview is an in-app composition and must not apply a wallpaper.
    stop(window)
    configure('slices','ghostly-tear');app=start([str(BIN/'ballpaper'),'--settings','--view','slices','--directory',str(LIBRARY)],env,'preview-ui')
    time.sleep(.8)
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True);processes.append(pointer)
    assert pointer.stdout.readline().strip()=='ready'
    def click(x,y):
        for cmd in (f'move {x} {y} 1024 768','click'):
            pointer.stdin.write(cmd+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
    click(500,142);time.sleep(.8);frame('preview-ui')
    assert app.poll() is None,'Preview app exited'
    assert coverage(frame(),green)<.05,'Preview test is still looking at the underlying window'
    assert current()==str(LIBRARY/'01.png'),'Preview changed wallpaper'
    stop(app);stop(pointer)
    (ARTIFACTS/'selection-results.json').write_text(json.dumps(results,indent=2))
    # Rendering failures can otherwise silently take the fallback path.
    for log in logs:log.flush()
    for path in ARTIFACTS.glob('*.log'):
        message=path.read_text(errors='replace')
        assert not any(word in message for word in ('Shader compilation failed','Shader link failed','framebuffer unavailable','using plain selection')),(path,message)
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
