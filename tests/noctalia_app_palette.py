#!/usr/bin/env python3
"""Real Noctalia -> Ballpaper colours, isolated from the user's desktop/config."""
from settings_io import read_data, write_data
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,start,stop,wait_for,processes,logs

noctalia=shutil.which('noctalia')
if not noctalia:raise SystemExit('This compatibility test requires Noctalia on PATH')
env=dict(os.environ,HOME=str(ARTIFACTS),XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config with spaces'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         NOCTALIA_CONFIG_HOME=str(ARTIFACTS/'shell-config'),NOCTALIA_STATE_HOME=str(ARTIFACTS/'shell-state'),
         NOCTALIA_DATA_HOME=str(ARTIFACTS/'data'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',
         WLR_RENDERER='gles2',LIBGL_ALWAYS_SOFTWARE='1',DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','DBUS_SESSION_BUS_ADDRESS','SWAYSOCK','NIRI_SOCKET','UMBRIEL_SOCKET','HYPRLAND_INSTANCE_SIGNATURE'):env.pop(key,None)
settings=Path(env['XDG_CONFIG_HOME'])/'ballpaper/appearance.toml'
palette=settings.parent/'noctalia-ui.json'
def keys(*args):sp.run(['wtype','-s','150',*args,'-s','150'],env=env,check=True)
def msg(*args):return sp.check_output([noctalia,'msg',*args],env=env,text=True).strip()
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*args],env=env,text=True))
def screen():
    data=sp.check_output(['grim','-o','HEADLESS-1','-t','ppm','-'],env=env)
    _,size,_,pixels=data.split(b'\n',3);w,h=map(int,size.split());return w,pixels
def pixel(frame,x,y):
    w,p=frame;return tuple(p[(y*w+x)*3:(y*w+x)*3+3])
def rgb(hex):return tuple(bytes.fromhex(hex[1:]))
def matches():
    colors=read_data(palette)['colors'];frame=screen()
    return pixel(frame,30,40)==rgb(colors['primary']) and pixel(frame,1100,850)==rgb(colors['surface'])
def shot(name):sp.run(['grim',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
try:
    config=ARTIFACTS/'sway.conf'
    config.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway','-c',str(config)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')))
    shell_config=Path(env['NOCTALIA_CONFIG_HOME'])/'noctalia';shell_config.mkdir(parents=True)
    (shell_config/'config.toml').write_text('[theme]\nsource="builtin"\nbuiltin="Noctalia"\nmode="dark"\nshell_mode="dark"\n'
        '[[plugins.source]]\nname="community"\nlocation="https://github.com/noctalia-dev/community-plugins"\nenabled=false\n')
    shell_state=Path(env['NOCTALIA_STATE_HOME'])/'noctalia';shell_state.mkdir(parents=True)
    (shell_state/'.setup-complete').touch()
    shell=start([noctalia],env,'noctalia')
    wait_for(lambda:(RUNTIME/('noctalia-'+env['WAYLAND_DISPLAY']+'.sock')).exists(),'Noctalia did not start')
    msg('bar-hide')
    original_scheme=msg('color-scheme-get')
    settings.parent.mkdir(parents=True)
    write_data(settings, dict(background_opacity=100,glass_buttons=False))
    app=start([str(BIN/'ballpaper'),'--appearance','--directory',str(LIBRARY)],env,'app');time.sleep(.8)
    # The same source control available by pointer also has a keyboard shortcut.
    keys('c')
    wait_for(lambda:palette.exists(),'Source selection did not register Noctalia template',timeout=30)
    wait_for(matches,'App did not render incoming Noctalia palette')
    assert msg('color-scheme-get')==original_scheme,'Following changed the shell palette'
    assert not (shell_config/'palettes/ballpaper.json').exists(),'Following exported a palette to Noctalia'
    keys('-M','ctrl','s','-m','ctrl')
    assert read_data(settings)['colour_source']=='noctalia'
    shot('noctalia-dark')
    # Apps can use light colours while the shell itself remains dark.
    msg('theme-mode-set','light')
    wait_for(lambda:read_data(palette)['mode']=='light','Noctalia did not update exported mode')
    wait_for(matches,'App did not follow light colours');shot('noctalia-light')
    colors=read_data(palette)['colors'];frame=screen()
    assert any(pixel(frame,x,y)==rgb(colors['on_surface']) for y in range(28,58) for x in range(216,430)),'Foreground ignored Noctalia text colour'
    assert pixel(frame,1380,957)==rgb(colors['primary']),'Selected flat button ignored accent'
    keys('g');time.sleep(.3);shot('noctalia-light-glass')
    keys('g')
    # A different palette in the same mode must also refresh the open app.
    old_primary=colors['primary']
    msg('color-scheme-set','builtin','Catppuccin')
    wait_for(lambda:read_data(palette)['colors']['primary']!=old_primary,'Same-mode palette did not export')
    wait_for(matches,'App ignored a same-mode palette change')
    assert read_data(palette)['mode']=='light'
    msg('color-scheme-set','builtin','Noctalia')
    wait_for(lambda:read_data(palette)['colors']['primary']==old_primary,'Original palette did not return')
    wait_for(matches,'App did not return to original palette')
    # Corrupt/deleted writes retain the last complete palette until a valid export returns.
    palette.write_text('{partial');time.sleep(1.3)
    assert pixel(screen(),30,40)==rgb(colors['primary'])
    palette.unlink();time.sleep(1.2);assert pixel(screen(),30,40)==rgb(colors['primary'])
    ctl('appearance','connect-noctalia')
    wait_for(lambda:palette.exists(),'Reconnect did not recover a deleted export');wait_for(matches,'Reconnect did not refresh')
    assert msg('color-scheme-get')==original_scheme
    keys('-k','Escape','-k','Escape');wait_for(lambda:app.poll() is not None,'App did not close')
    app=start([str(BIN/'ballpaper'),'--appearance','--directory',str(LIBRARY)],env,'reopened')
    wait_for(matches,'Noctalia source did not persist')
    keys('c');wait_for(lambda:pixel(screen(),30,40)==(234,197,155),'Built-in did not restore colours')
    keys('-M','ctrl','s','-m','ctrl');assert read_data(settings)['colour_source']=='builtin'
    msg('theme-mode-set','dark');time.sleep(1.4)
    assert pixel(screen(),30,40)==(234,197,155),'Built-in followed incoming palette'
    keys('c');wait_for(matches,'Reselecting Noctalia did not refresh')
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    keys('-k','Page_Down','-k','Page_Down','-k','Page_Down');time.sleep(.3);shot('noctalia-compact')
    assert app.poll() is None and shell.poll() is None
    print(json.dumps(dict(result='passed',artifacts=str(ARTIFACTS))))
except Exception:
    shot('failure');raise
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS)
