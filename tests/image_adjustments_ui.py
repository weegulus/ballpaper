#!/usr/bin/env python3
"""Image editor preview, matching, persistence and desktop pixels in private Sway."""
from settings_io import read_data, write_data
import json, os, subprocess as sp, time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), WLR_BACKENDS='headless',
           WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='pixman', LIBGL_ALWAYS_SOFTWARE='1')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','UMBRIEL_SOCKET','NIRI_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
source = LIBRARY/'TAKT test.png'
png(source, 160, 100, lambda x,y: (220,20,30))
original = source.read_bytes()
settings = ARTIFACTS/'config/ballpaper'
settings.mkdir(parents=True)
write_data(settings/'transitions.toml', dict(version=1,effect='instant',duration_ms=300))
write_data(settings/'appearance.toml', dict(version=1,background_opacity=100,glass_buttons=False))
conf = ARTIFACTS/'sway.conf'
conf.write_text('output HEADLESS-1 mode 1200x1000\nseat seat0 fallback true\ndefault_border none\nfocus_follows_mouse no\n')
def ctl(*args): return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env))
def keys(*args): sp.run(['wtype','-s','100',*args,'-s','100'],env=env,check=True)
def point(command):
    pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
def click(x,y):
    point(f'move {x} {y} 1200 1000');point('click');time.sleep(.1)
def pixel(x,y):
    raw=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env).split(b'\n',3)[3]
    return tuple(raw[(y*1200+x)*3:(y*1200+x)*3+3])
def shot(name):sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def saved():return read_data(next((settings/'image-adjustments').glob('*.toml')))['adjustments']
try:
    start(['sway','-c',str(conf)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Sway did not start')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start([str(BIN/'ballpaperd')],env,'daemon')
    wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon did not start')
    ctl('apply',source)
    wait_for(lambda:pixel(600,350)==(220,20,30),'Original wallpaper did not render')
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(LIBRARY)],env,'editor')
    wait_for(lambda:b'"ballpaper"' in sp.check_output(['swaymsg','-t','get_tree','-r'],env=env),'Editor did not open')
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 1200 px height 1000 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    # The wallpaper behind the window and the Library thumbnail also have red pixels.
    # Wait for each navigation control before checking the preview.
    wait_for(lambda:pixel(24,117)!=pixel(24,337),'Library did not finish rendering')
    click(90,338)  # Theme colours
    wait_for(lambda:min(pixel(230,95))>100,'Palette tab did not appear')
    click(600,99)  # Image adjustments
    wait_for(lambda:min(pixel(1156,143))>100 and pixel(600,350)==(220,20,30),'Editor original preview missing')
    click(604,692)
    assert pixel(600,350)==(220,20,30),'Adjustments active before opt-in'
    click(1080,143)
    wait_for(lambda:min(pixel(1070,143))>100,'On toggle was not selected')
    click(604,692) # Hue +120 degrees.
    wait_for(lambda:pixel(600,350)[1]>200 and pixel(600,350)[0]<40,'Hue slider did not update preview')
    edited=pixel(600,350);shot('image-adjustments-edited')
    assert not (settings/'image-adjustments').exists(),'Preview persisted settings'
    click(400,620);wait_for(lambda:pixel(600,350)==(220,20,30),'Original toggle did not bypass draft')
    click(400,620);wait_for(lambda:pixel(600,350)==edited,'Draft was lost during comparison')
    click(270,99)  # Palette
    wait_for(lambda:pixel(600,350)!=edited,'No unsaved changes prompt on tab switch')
    shot('image-unsaved-changes')
    click(530,543)  # Cancel
    wait_for(lambda:pixel(600,350)==edited,'Cancel lost edits')
    assert not (settings/'image-adjustments').exists()
    click(410,99)  # Theme updates
    click(765,543)  # Save and leave
    wait_for(lambda:saved()['hue']==120,'Save on exit did not persist')
    wait_for(lambda:pixel(600,350)!=edited,'Save did not leave the editor')
    click(600,99)
    wait_for(lambda:pixel(600,350)==edited,'Saved edits missing after returning')
    assert source.read_bytes()==original,'Original file was changed'
    click(1144,143)  # Off
    wait_for(lambda:pixel(600,350)==(220,20,30),'Disabling did not restore original')
    keys('-M','ctrl','s','-m','ctrl')
    wait_for(lambda:not saved()['enabled'] and saved()['hue']==120,'Disabling lost saved edits')
    click(1080,143)
    wait_for(lambda:pixel(600,350)==edited,'Enabling lost saved edits')
    keys('-M','ctrl','s','-m','ctrl')
    wait_for(lambda:saved()['enabled'],'Enabling did not persist')
    click(900,620);wait_for(lambda:pixel(600,350)==(220,20,30),'Reset did not preview original')
    assert saved()['hue']==120,'Reset saved without approval'
    click(250,960);wait_for(lambda:pixel(600,350)==edited,'Revert did not restore saved edits')
    click(1144,143)
    keys('-k','Escape')
    click(650,543)  # Don't Save
    click(600,99)
    wait_for(lambda:pixel(600,350)==edited,'Back did not discard the toggle change')
    assert saved()['enabled']
    click(1144,143)
    for x,y in [(90,124),(1150,40)]:  # Sidebar and window close
        click(x,y)
        keys('-k','Escape')  # Cancel
        assert app.poll() is None and pixel(600,350)==(220,20,30)
    click(1080,143)
    # Automatic match, followed by a manual edit, remains an unsaved draft.
    keys('-k','Page_Down');click(360,675) # Primary match, content scrolled 272px with the effect stack below.
    wait_for(lambda:pixel(600,200)[0]>200 and pixel(600,200)[1]>160 and pixel(600,200)[2]>100,'Automatic match did not approach the theme accent')
    shot('image-adjustments-matched')
    assert saved()['hue']==120,'Automatic match saved the draft'
    keys('-k','Page_Up');click(250,960)
    click(1100,960)
    wait_for(lambda:not ctl('status')['outputs'][0]['pending'],'Edited wallpaper did not settle')
    stop(app);wait_for(lambda:pixel(600,350)==edited,'Desktop did not use saved adjustments')
    # Reopening and minimum-size layout keep the same saved controls.
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(LIBRARY)],env,'compact')
    time.sleep(.6)
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    keys('i');time.sleep(.3);shot('image-adjustments-compact-preview')
    keys('-k','Page_Down','-k','Page_Down','-k','Page_Down');time.sleep(.2);shot('image-adjustments-compact-controls')
    assert source.read_bytes()==original and saved()['hue']==120
    stop(app)
    empty=ARTIFACTS/'empty'
    empty.mkdir()
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(empty)],env,'empty')
    wait_for(lambda:b'"ballpaper"' in sp.check_output(['swaymsg','-t','get_tree','-r'],env=env),'Empty library did not open')
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 1200 px height 1000 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.5)
    library_colour=pixel(24,117)
    click(90,338)
    click(410,99)  # Theme updates
    inactive=pixel(520,95)
    click(600,99)
    wait_for(lambda:pixel(520,95)!=inactive,'Image adjustments tab ignored empty library')
    shot('image-adjustments-empty')
    click(440,275)  # Open Library
    wait_for(lambda:pixel(24,117)==library_colour,'Library navigation did not respond')
    print('Passed: per-image toggle, unsaved changes, empty library, live hue, original comparison, unsaved reset/match, save/revert, desktop pixels, reopen and compact layout')
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS)
