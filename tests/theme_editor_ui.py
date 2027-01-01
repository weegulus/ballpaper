#!/usr/bin/env python3
"""Private-Sway portable theme workflow; never touches the active desktop."""
import json,os,subprocess as sp,time,shutil
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,ROOT,start,stop,wait_for,processes,logs
from settings_io import write_data
source=LIBRARY/'Colours.png';shutil.copyfile(ROOT/'tests/fixtures/themes/source.png',source)
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),XDG_CONFIG_DIRS=str(ARTIFACTS/'system'),BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='pixman',LIBGL_ALWAYS_SOFTWARE='1')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','NIRI_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','UMBRIEL_SOCKET','DBUS_SESSION_BUS_ADDRESS','NOCTALIA_CONFIG_HOME','NOCTALIA_STATE_HOME','BALLPAPER_LIBRARY_ASSETS_DIR','PAPERS_LIBRARY_ASSETS_DIR'):env.pop(key,None)
helpers=ARTIFACTS/'no-helpers';helpers.mkdir()
for name in ('noctalia','hellwal'):
    p=helpers/name;p.write_text('#!/bin/sh\necho unexpected-helper >> "'+str(ARTIFACTS/'helper-calls')+'"\nexit 127\n');p.chmod(0o755)
env['PATH']=str(helpers)+os.pathsep+env['PATH']
def ctl(*args):
    out=sp.check_output([str(BIN/'ballpaperctl'),*map(str,args)],env=env)
    return json.loads(out) if out.strip() else None
def keys(*args):sp.run(['wtype','-s','80',*args,'-s','100'],env=env,check=True)
def point(command):
    pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok'
def click(x,y):point(f'move {x} {y} 1280 900');point('click');time.sleep(.12)
def pixel(x,y):
    raw=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env).split(b'\n',3)[3]
    return tuple(raw[(y*1280+x)*3:(y*1280+x)*3+3])
def shot(name):time.sleep(.3);sp.run(['grim','-o','HEADLESS-1',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
def luminance(hex_value):
    channels = [int(hex_value[i:i+2], 16) / 255 for i in (1, 3, 5)]
    linear = [c/12.92 if c <= 0.04045 else ((c+0.055)/1.055)**2.4 for c in channels]
    return sum(c*w for c,w in zip(linear, (0.2126, 0.7152, 0.0722)))

def save():
    path=ARTIFACTS/'state/ballpaper/palette.json';before=path.stat().st_mtime_ns
    keys('-M','ctrl','s','-m','ctrl')
    wait_for(lambda:path.stat().st_mtime_ns!=before,'Editor did not complete save')
    time.sleep(.12)
try:
    ctl('colors','generate',source);original=ctl('colors','show')
    (ARTIFACTS/'config/ballpaper').mkdir(parents=True,exist_ok=True)
    write_data(ARTIFACTS/'config/ballpaper/appearance.toml',dict(version=1,background_opacity=100,glass_buttons=False))
    conf=ARTIFACTS/'sway.conf';conf.write_text('output HEADLESS-1 mode 1280x900\nseat seat0 fallback true\ndefault_border none\nfocus_follows_mouse no\n')
    start(['sway','-c',str(conf)],env,'sway');env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor');env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    os.chdir('/tmp') # Asset resolution cannot depend on the launch directory.
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(LIBRARY)],env,'editor')
    wait_for(lambda:b'"ballpaper"' in sp.check_output(['swaymsg','-t','get_tree','-r'],env=env),'Editor window did not open')
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 1280 px height 900 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    pointer=sp.Popen([str(BIN/'pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True);processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    time.sleep(.5);click(90,338);shot('theme-comparison')
    assert app.poll() is None, 'Nested build failed to resolve its assets'
    click(465,515);shot('theme-selected-role')
    click(1050,437);keys('#123456','-k','Return');save()
    edited=ctl('colors','show');assert edited['colors']['primary']['dark']['color']=='#123456',edited['theme']['overrides']
    assert edited['colors']['primary']['light']==original['colors']['primary']['light']
    # Divider changes only comparison; it must not write a mode or blend either saved variant.
    point('move 565 500 1280 900');point('down');point('move 220 500 1280 900');point('up');shot('theme-light-preview')
    click(465,515);click(1050,437);keys('#abcdef','-k','Return');save()
    both=ctl('colors','show');assert both['colors']['primary']['dark']['color']=='#123456' and both['colors']['primary']['light']['color']=='#abcdef'
    assert both['theme']['mode_policy']==original['theme']['mode_policy']=='dark'
    keys('-M','ctrl','z','-m','ctrl');save();assert ctl('colors','show')['colors']['primary']['light']==original['colors']['primary']['light']
    keys('-M','ctrl','y','-m','ctrl');save();assert ctl('colors','show')['colors']['primary']['light']['color']=='#abcdef'
    # Reset and the swatch picker operate on the actual selected role.
    click(1000,497);save();assert 'primary' not in ctl('colors','show')['theme']['overrides']['light']
    click(1200,437);shot('theme-colour-picker');click(1050,530);save()
    assert ctl('colors','show')['theme']['overrides']['light']['primary']!='#abcdef'
    click(1200,437)
    # Start with identical colours. An active hex draft must not undo the contrast fix.
    background=ctl('colors','show')['colors']['on_primary']['light']['color']
    click(1050,437);keys(background,'-k','Return')
    click(1050,437);click(1050,673);keys('-k','Return');save()
    colours=ctl('colors','show')['colors']
    assert colours['on_primary']['light']['color']==background
    low,high=sorted(map(luminance,(background,colours['primary']['light']['color'])))
    assert (high+.05)/(low+.05)>=4.5, 'Contrast adjustment did not reach AA'
    shot('theme-contrast')
    ctl('colors','mode','light');ctl('colors','apply','ballpaper')
    applied=ctl('colors','show')['colors']['surface']['light']['color'];expected=tuple(int(applied[i:i+2],16) for i in (1,3,5))
    wait_for(lambda:pixel(900,247)==expected,'Applying Ballpaper theme did not recolour the open window')
    shot('theme-light-application')
    # Visual choices use actual local palette output, with source metadata intact.
    before_choice=ctl('colors','show')
    click(720,146);time.sleep(2);shot('theme-wallpaper-choices')
    click(340,330);save()
    sampled=ctl('colors','show');assert sampled['theme']['source']['kind']=='wallpaper-generated'
    assert sampled['theme']['source']['wallpaper']==str(source)
    assert sampled['theme']['overrides']==before_choice['theme']['overrides']
    click(720,146);click(720,193);time.sleep(1);shot('theme-builtin-choices')
    click(340,330);save();assert ctl('colors','show')['theme']['source']['kind']=='builtin'
    shot('theme-builtin-source')
    click(1090,146);shot("theme-import-save");click(500,336);keys('-M','ctrl','a','-m','ctrl','UI theme','-k','Return');click(1160,336)
    wait_for(lambda:'UI theme' in ctl('palettes','list'),'Named theme UI did not save')
    # A second save needs explicit confirmation before overwriting the original.
    saved_file=next((ARTIFACTS/'config/ballpaper/palettes').glob('*.toml'))
    modified=saved_file.stat().st_mtime_ns
    click(1160,336);shot('theme-confirm-replace')
    assert saved_file.stat().st_mtime_ns==modified, 'Overwrote named theme without confirmation'
    click(800,493)
    wait_for(lambda:saved_file.stat().st_mtime_ns!=modified,'Confirmed replacement failed')
    installed=ARTIFACTS/'config/noctalia';installed.mkdir(parents=True,exist_ok=True)
    write_data(installed/'test.toml',dict(wallpaper=dict(favorite=[dict(path=str(source),palette_source='builtin',builtin_palette=ctl('colors','builtins')[0],theme_mode='auto')])))
    click(500,610)
    wait_for(lambda:len(ctl('colors','associations')['associations'])==1,'UI installation import did not complete')
    shot('theme-library-import')
    click(720,146);click(1100,193);time.sleep(1);shot('theme-saved-choices')
    # Application target controls must not overlap the automatic-generation controls.
    click(410,99);shot('theme-application-targets')
    click(1000,308);assert ctl('colors','targets')['follow_wallpaper']
    shot('automatic-colours-matching')
    click(450,547);shot('automatic-colours-options')
    click(450,547)
    click(450,308);assert not ctl('colors','targets')['follow_wallpaper']
    sp.run(['swaymsg','[app_id="ballpaper"] resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    shot('automatic-colours-compact');keys('-k','Page_Down');shot('automatic-colours-compact-scrolled')
    click(580,400);shot('theme-compact-import-shortcut')
    click(270,99);click(290,146)
    sp.run(['swaymsg','[app_id="ballpaper"] resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL);shot('theme-compact-preview')
    click(600,235);shot('theme-compact-inspector')
    keys('-k','Page_Down');shot('theme-compact-contrast')
    assert app.poll() is None and not (ARTIFACTS/'helper-calls').exists()
    # CLI-only association restoration; editor is closed throughout.
    stop(app);ctl('palettes','bind',source);saved=ctl('colors','show');ctl('colors','targets','none');ctl('colors','follow','off')
    daemon=start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No daemon');ctl('apply',source)
    wait_for(lambda:ctl('status')['theme']['wallpaper']==str(source),'Association did not follow wallpaper without editor')
    assert ctl('colors','show')['colors']==saved['colors']
    print('Passed: clickable roles, independent variants, hex edits, undo/redo, colour picker, divider, compact layout, helper-free generation and following')
finally:
    for p in reversed(processes):stop(p)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
