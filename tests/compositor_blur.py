#!/usr/bin/env python3
"""Pixel-check real desktop blur regions in isolated Umbriel or nested Niri."""
from settings_io import read_data, write_data
import argparse
import json
import os
import subprocess as sp
import time
from pathlib import Path
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs
parser=argparse.ArgumentParser()
parser.add_argument('--umbriel',type=Path)
parser.add_argument('--niri',type=Path)
args=parser.parse_args()
assert bool(args.umbriel) != bool(args.niri), 'Choose one compositor'
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_STATE_HOME=str(ARTIFACTS/'state'),
         XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1',
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):env.pop(key,None)
if 'BALLPAPER_TEST_BIN' in os.environ:env.pop('BALLPAPER_LIBRARY_ASSETS_DIR',None)
settings=ARTIFACTS/'config/ballpaper/appearance.toml';settings.parent.mkdir(parents=True)
write_data(settings, dict(background_opacity=0,glass_buttons=True,frosting=50,sidebar_logo=0))
def sockets():return {p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()}
def key(*keys):sp.run(['wtype','-s','100',*keys,'-s','150'],env=env,check=True)
def screen(name=None):
    if name:sp.run(['grim',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
    data=sp.check_output(['grim','-t','ppm','-'],env=env)
    _,size,_,pixels=data.split(b'\n',3);w,h=map(int,size.split())
    return w,h,pixels
def pixel(frame,x,y):
    w,h,p=frame;return tuple(p[(y*w+x)*3:(y*w+x)*3+3])
def contrast(frame,x,y):
    a=[sum(pixel(frame,i,y)) for i in range(x,x+70)];return max(a)-min(a)
try:
    config=ARTIFACTS/'compositor.conf'
    if args.umbriel:
        config.write_text('''[general]
xwayland = false
show_cheatsheet = false
autostart = []
[output.HEADLESS-1]
mode = "1600x1000"
[animation]
enabled = false
[appearance]
border_width = 0
outer_border_width = 0
corner_radius = 0
[appearance.title_bar]
mode = "off"
[appearance.shadow]
enabled = false
[appearance.blur]
enabled = true
client_requests = true
optimized = false
passes = 2
radius = 6
noise = 0.0
brightness = 1.0
contrast = 1.0
saturation = 1.0
[[window_rule]]
match.app_id = "^ballpaper$"
default_floating = true
default_floating_size_px = { width = 900, height = 600 }
default_position = { x = 100, y = 50, anchor = "top_left" }
''')
        start([str(args.umbriel),'-c',str(config)],env,'umbriel')
        env['WAYLAND_DISPLAY']=wait_for(lambda:next(iter(sockets()),None),'Umbriel failed to start')
        env['UMBRIEL_SOCKET']=str(RUNTIME/('umbriel-'+env['WAYLAND_DISPLAY']+'.sock'))
    else:
        config.write_text('output HEADLESS-1 mode 1600x1000\nseat seat0 fallback true\n')
        start(['sway','-c',str(config)],env,'host')
        env['WAYLAND_DISPLAY']=wait_for(lambda:next(iter(sockets()),None),'Host failed to start')
        before=sockets()
        config=ARTIFACTS/'niri.kdl'
        config.write_text('''hotkey-overlay { skip-at-startup; }
xwayland-satellite { off; }
animations { off; }
window-rule {
    match app-id="^ballpaper$"
    open-floating true
    default-column-width { fixed 900; }
    default-window-height { fixed 600; }
    default-floating-position x=100 y=50 relative-to="top-left"
    border { off; }
    focus-ring { off; }
}
''')
        start([str(args.niri),'-c',str(config)],env,'niri')
        env['WAYLAND_DISPLAY']=wait_for(lambda:next(iter(sockets()-before),None),'Niri failed to start')
    start([str(BIN/'ballpaperd')],env,'daemon')
    wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon not ready')
    w,h,_=screen()
    png(LIBRARY/'stripes.png',w,h,lambda x,y:(235,190,100) if (x//8)%2 else (20,60,130))
    sp.run([str(BIN/'ballpaperctl'),'apply',str(LIBRARY/'stripes.png')],env=env,check=True,stdout=sp.DEVNULL)
    wait_for(lambda:pixel(screen(),12,900)==(235,190,100),'Wallpaper not ready')
    app=start([str(BIN/'ballpaper'),'--settings','--directory',str(LIBRARY)],dict(env,WAYLAND_DEBUG='client'),'ballpaper')
    wait_for(lambda:'set_blur_region' in (ARTIFACTS/'ballpaper.log').read_text(),'Client did not request blur')
    time.sleep(.4);key('-k','F3');time.sleep(.3)
    on=screen('desktop-blurred')
    # Locate the opaque header badge so compositor floating placement cannot invalidate our samples.
    badge=[(x,y) for y in range(10,200) for x in range(10,500) if pixel(on,x,y)==(234,197,155)]
    assert badge,'App badge missing'
    ox=min(x for x,y in badge)-24;oy=min(y for x,y in badge)-26
    print('Window origin:',ox,oy,flush=True)
    # Both the glass controls and the surrounding background should be frosted.
    inside=(ox+700,oy+300);body=(ox+500,oy+250);outside=(20,900)
    on_inside=contrast(on,*inside)
    driver=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(driver)
    assert driver.stdout.readline().strip()=='ready'
    def click(x,y):
        for command in (f'move {ox+x} {oy+y} {w} {h}','click'):
            driver.stdin.write(command+'\n');driver.stdin.flush();assert driver.stdout.readline().strip()=='ok'
        time.sleep(.2)
    # Flat buttons do not switch off frosting on the window background.
    key('g');flat=screen('flat-background-blurred')
    assert contrast(flat,*body)<=contrast(on,*body)+3,'Flat buttons disabled background blur'
    key('g')
    click(75,269);on_cards=screen('schedule-blurred')
    key('-k','F3')
    key(*sum((['-k','Down'] for _ in range(10)),[]));time.sleep(.2)
    off=screen('desktop-clear')
    assert contrast(off,*inside)>on_inside*1.5,(on_inside,contrast(off,*inside),'Desktop blur missing')
    assert contrast(off,*body)>contrast(on,*body)*1.5,'Window background stayed sharp'
    assert [pixel(on,x,outside[1]) for x in range(outside[0],outside[0]+70)]==[pixel(off,x,outside[1]) for x in range(outside[0],outside[0]+70)],'Blur leaked outside window'
    click(75,269);off_cards=screen('schedule-clear')
    for point in ((ox+650,oy+320),(ox+650,oy+390)):
        assert contrast(off_cards,*point)>contrast(on_cards,*point)*1.5,'Schedule card stayed sharp'
    key('-k','F3')
    assert any(pixel(on,x,y)==(243,240,232) for y in range(oy+28,oy+58) for x in range(ox+68,ox+180)), 'Text was blurred'
    # A capability change/config reload must not kill the client.
    if args.umbriel:
        text=config.read_text();config.write_text(text.replace('enabled = true\nclient_requests', 'enabled = false\nclient_requests'))
        time.sleep(.5);assert app.poll() is None
        config.write_text(text);time.sleep(.5)
        key('-k','Up');time.sleep(.2)
        assert contrast(screen(),*inside)<contrast(off,*inside)/1.5,'Blur did not return after capability change'
        # Exercise the merged backdrop shader with the same client regions.
        preset=ROOT/'data/umbriel/ballpaper-glass.toml'
        config.write_text('[include]\nfiles = ["'+str(preset)+'"]\n'+text+'\n[effects]\nin_capture = true\n')
        time.sleep(.6);screen('umbriel-backdrop')
        assert app.poll() is None,'Backdrop preset killed the client'
        effects=sp.check_output([str(args.umbriel),'effects','--json'],env=env,text=True)
        (ARTIFACTS/'effects.toml').write_text(effects)
        assert 'ballpaper_glass' in effects and 'compiled' in effects,'Backdrop shader did not compile'
    key('-k','Escape','-k','Escape')
    wait_for(lambda:app.poll() is not None,'Client did not close')
    assert app.returncode==0
    print(json.dumps({'result':'passed','artifacts':str(ARTIFACTS),'checks':['real desktop diffusion across background and cards','blur independent of button finish','clear outside window','crisp foreground','clear at zero frosting','clean shutdown']},indent=2))
finally:
    for proc in reversed(processes):stop(proc)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
