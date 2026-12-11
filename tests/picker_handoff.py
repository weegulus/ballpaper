#!/usr/bin/env python3
"""The actual desktop must blend under a transparent picker, never cut at handoff."""
import json, os, socket, subprocess as sp, time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
    XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
    BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),WLR_BACKENDS='headless',
    WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1',DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
settings=ARTIFACTS/'config/ballpaper';settings.mkdir(parents=True)
red,blue=(230,40,50),(35,95,210)
def request(**message):
    with socket.socket(socket.AF_UNIX,socket.SOCK_STREAM) as s:
        s.settimeout(5);s.connect(env['BALLPAPER_SOCKET']);s.sendall(json.dumps(message).encode()+b'\n');data=b''
        while b'\n' not in data:data+=s.recv(65536)
        return json.loads(data)
def status():return request(command='status')['outputs'][0]
def frame():return sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env).split(b'\n',3)[3]
def pixel(data,x,y):
    i=(y*1024+x)*3;return tuple(data[i:i+3])
def corner():return pixel(frame(),30,30)
def baseline():
    assert request(command='apply',path=str(LIBRARY/'01.png'),present=False)['ok']
    wait_for(lambda:status()['pending'] is None and corner()==red,'Old desktop did not settle')
def collect(done,inspect=None):
    samples=[];begin=time.monotonic()
    while time.monotonic()-begin<7:
        data=frame();elapsed=time.monotonic()-begin
        samples.append((elapsed,pixel(data,30,30)))
        if inspect:inspect(elapsed,data)
        if done():break
        time.sleep(.02)
    if not done():(ARTIFACTS/'stalled-samples.json').write_text(json.dumps(samples))
    assert done(),('Handoff did not complete',status())
    return samples
def smooth(samples,require_blend=True):
    mixed=[c for t,c in samples if blue[0]+15<c[0]<red[0]-15]
    if require_blend:assert len(set(mixed))>=3,('Desktop changed without intermediate frames',samples)
    jumps=[max(abs(x-y) for x,y in zip(a[1],b[1])) for a,b in zip(samples,samples[1:]) if b[0]-a[0]<.12]
    assert not jumps or max(jumps)<100,('Abrupt desktop replacement',samples)

try:
    for i in range(8):png(LIBRARY/f'{i:02d}.png',320,180,lambda x,y,c=blue if i==0 else red:c)
    (settings/'transitions.json').write_text(json.dumps(dict(version=1,effect='instant')))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1024x768\nseat seat0 fallback true\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Service failed')
    baseline()
    assert not request(command='apply',path=str(LIBRARY/'00.png'),picker='slices',present=False,handoff_ms=-1)['ok']
    assert request(command='apply',path=str(LIBRARY/'00.png'),picker='slices',present=False,handoff_ms=800)['ok']
    samples=collect(lambda:status()['pending'] is None)
    smooth(samples);assert corner()==blue,'Acknowledged handoff before desktop settled'
    (ARTIFACTS/'background-samples.json').write_text(json.dumps(samples))
    # Reproduce the recording: equal expansion/crossfade durations and a hold.
    baseline()
    (settings/'layer.json').write_text(json.dumps(dict(version=1,view='slices',directory=str(LIBRARY),layouts=dict(slices=dict(
        departure_effect='spin',departure_duration_ms=1200,expansion_effect='slat-turn',expansion_duration_ms=1600,
        selection_effect='crossfade',selection_duration_ms=1600,fullscreen_hold_ms=700)))))
    app=start([str(BIN/'ballpaper'),'--layer','--view','slices','--directory',str(LIBRARY)],env,'picker')
    time.sleep(.6);sp.run(['wtype','-s','100','-k','Return','-s','50'],env=env,check=True)
    selected=[]
    samples=collect(lambda:app.poll() is not None,lambda t,data:selected.append((t,pixel(data,512,384))))
    assert app.returncode==0;assert corner()==blue
    smooth([(t,c) for t,c in samples if t>1.55],require_blend=False)
    settling=[c for t,c in selected if 1.3<t<1.5]
    assert settling and all(c[2]>180 and c[0]<75 for c in settling),('Slats faded before their image settled',selected)
    tail=[c for t,c in selected if t>1.5]
    assert all(c[2]>180 and c[0]<75 for c in tail),('Settled image faded out and returned during handoff',selected)
    (ARTIFACTS/'picker-samples.json').write_text(json.dumps(samples))
    (ARTIFACTS/'selected-image-samples.json').write_text(json.dumps(selected))
    # A fully occluded background must still finish and acknowledge the handoff.
    window=start([str(BIN/'ballpaper'),'--settings'],env,'opaque-window');time.sleep(.8)
    sp.run(['swaymsg','[app_id="ballpaper"] opacity 1'],env=env,check=True,stdout=sp.DEVNULL)
    assert request(command='apply',path=str(LIBRARY/'01.png'),picker='slices',present=False,handoff_ms=500)['ok']
    wait_for(lambda:status()['pending'] is None,'Occluded handoff stalled')
    stop(window);wait_for(lambda:corner()==red,'Occluded desktop was not committed')
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))),flush=True)
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
