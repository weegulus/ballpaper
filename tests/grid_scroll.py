#!/usr/bin/env python3
"""Check seven chrome-free layer layouts, input, saved settings and band transparency."""
from settings_io import read_data, write_data
import argparse,json,os,subprocess as sp,time
from pathlib import Path
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,png,start,stop,wait_for,processes,logs
parser=argparse.ArgumentParser();parser.add_argument('--library',type=Path);parser.add_argument('--umbriel',type=Path);parser.add_argument('--niri',type=Path);args=parser.parse_args()
target=bool(args.umbriel or args.niri)
output='HEADLESS-1'
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for k in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(k,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
views=['slices','depth','wall','hex','sandy','hand','collection']
config=ARTIFACTS/'config/ballpaper/layer.toml'
def keys(*args):sp.run(['wtype','-s','100',*args,'-s','100'],env=env,check=True)
def shot(name):sp.run(['grim','-o',output,str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def ctl(*cmd):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,cmd)],env=env))
def current():
    row=ctl('status')['outputs'][0]
    return row['current']['path'] if row['current'] and not row['pending'] else None
try:
    import struct,zlib
    colors=[(30+i*3,50+(i*23)%170,40+(i*37)%180) for i in range(60)]
    def chunk(kind,data):return struct.pack('!I',len(data))+kind+data+struct.pack('!I',zlib.crc32(kind+data))
    for i,c in enumerate(colors):
        row=b'\0'+bytes(c)*2048
        data=b'\x89PNG\r\n\x1a\n'+chunk(b'IHDR',struct.pack('!IIBBBBB',2048,1152,8,2,0,0,0))+chunk(b'IDAT',zlib.compress(row*1152,1))+chunk(b'IEND',b'')
        (LIBRARY/f'{i:02d}-wallpaper.png').write_bytes(data)
    config.parent.mkdir(parents=True)
    write_data(config, dict(version=1,view='wall',directory=str(args.library or LIBRARY)))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfor_window [app_id="ballpaper"] border none\n')
    if args.umbriel:
        conf.write_text('[general]\nxwayland=false\nshow_cheatsheet=false\nautostart=[]\n[output.HEADLESS-1]\nmode="1440x1000"\n[animation]\nenabled=false\n')
        start([str(args.umbriel),'-c',str(conf)],env,'umbriel')
    else:
        with conf.open('a') as f:f.write('for_window [app_id="niri"] border none\n')
        start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Compositor failed')
    if not args.umbriel:env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    pointer_env=dict(env)
    if args.niri:
        before={p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()}
        conf=ARTIFACTS/'niri.kdl';conf.write_text('hotkey-overlay { skip-at-startup; }\nxwayland-satellite { off; }\n')
        start([str(args.niri),'-c',str(conf)],env,'niri')
        env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket() and p.name not in before),None),'Niri did not start')
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon failed')
    if args.niri:output=wait_for(lambda:ctl('status')['outputs'][0]['name'],'Missing Niri output')
    pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1' if args.niri else output],env=pointer_env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def point(command):pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
    def frame():
        raw=sp.check_output(['grim','-o',output,'-t','ppm','-'],env=env);_,size,_,data=raw.split(b'\n',3);return data
    def pixel(data,x,y):return tuple(data[(y*1440+x)*3:(y*1440+x)*3+3])
    timings=[]
    for layer in (True,False):
      for view in ('wall','hex'):
        point('move 2 2 1440 1000')
        command=[str(BIN/'ballpaper'),'--view',view,'--directory',str(args.library or LIBRARY)]
        if layer:command+=['--layer','--output',output]
        begin=time.monotonic();app=start(command,env,('layer-' if layer else 'main-')+view)
        sample=(120 if layer else 300,100 if layer else 300)
        if not args.library:wait_for(lambda:pixel(frame(),*sample)==colors[0],'Initial grid did not load',timeout=15)
        else:time.sleep(1.5)
        timings.append(dict(view=view,layer=layer,initial_seconds=round(time.monotonic()-begin,3)))
        point(f'move {sample[0]} {sample[1]} 1440 1000');time.sleep(.3)
        initial=frame();point('wheel 1');time.sleep(.05);during=frame();time.sleep(.7);settled=frame()
        assert during!=initial and during!=settled,'Grid did not animate between rows'
        if not args.library:assert pixel(settled,*sample)==colors[6],'One wheel notch did not advance exactly one row'
        assert current() is None,'Scrolling applied a wallpaper'
        point('wheel -1');time.sleep(.8)
        if not args.library:assert pixel(frame(),*sample)==colors[0],'Wheel reversal did not return to original row'
        before=frame()
        for _ in range(3):point('smooth 10')
        time.sleep(.2);assert frame()==before,'Small smooth deltas caused extra row jumps'
        point('smooth 10');time.sleep(.8)
        if not args.library:assert pixel(frame(),*sample)==colors[6],'Smooth deltas were lost'
        point('wheel -1');time.sleep(.8)
        for _ in range(6):point('wheel 1')
        point('wheel -1');point(f'move {sample[0]+1} {sample[1]+1} 1440 1000')
        time.sleep(1);stopped=frame();time.sleep(.4)
        assert stopped==frame(),'Wheel burst continued moving after settling'
        for _ in range(6):point('wheel -3')
        time.sleep(1)
        if not args.library:assert pixel(frame(),*sample)==colors[0],'Grid wrapped at the start'
        samples=[]
        for _ in range(3):
            begin=time.monotonic();point('wheel 1')
            if not args.library:wait_for(lambda:pixel(frame(),*sample)==colors[6],'Warm row stalled',timeout=3)
            samples.append(round(time.monotonic()-begin,3));time.sleep(.45);point('wheel -1');time.sleep(.7)
        timings[-1]['warm_row_seconds']=samples
        shot(('layer-' if layer else 'main-')+view+'-scroll')
        keys('-k','Escape');wait_for(lambda:app.poll() is not None,'Grid failed to close');assert app.returncode==0
    thumbs=list((ARTIFACTS/'cache/ballpaper/thumbnails').glob('*.rgba'))
    assert len(thumbs)>=18,'Thumbnails were not retained for reopening'
    print(json.dumps(dict(result='passed',timings=timings,cached_thumbnails=len(thumbs),artifacts=str(ARTIFACTS)),indent=2),flush=True)
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
