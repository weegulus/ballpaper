#!/usr/bin/env python3
"""Exercise the installed package and its assets in a fresh distro container."""
from settings_io import read_data, write_data
import json
import os
from pathlib import Path
import subprocess as sp
import sys
import time
from integration import ARTIFACTS,RUNTIME,LIBRARY,BIN,png,start,stop,wait_for,processes,logs
output=Path(sys.argv[1])
env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/'state'),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',
         WLR_RENDERER='pixman',LIBGL_ALWAYS_SOFTWARE='1')
for key in ('WAYLAND_DISPLAY','DISPLAY','DBUS_SESSION_BUS_ADDRESS','BALLPAPER_LIBRARY_ASSETS_DIR','SWAYSOCK'):env.pop(key,None)
try:
    config=ARTIFACTS/'sway.conf';config.write_text('output HEADLESS-1 mode 1160x760\nseat seat0 fallback true\ndefault_border none\n')
    start(['sway','-c',str(config)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'Sway failed')
    env['SWAYSOCK']=wait_for(lambda:next((str(p) for p in RUNTIME.glob('sway-ipc.*.sock') if p.is_socket()),None),'Sway IPC failed')
    wallpaper=LIBRARY/'test.png';png(wallpaper,64,64,lambda x,y:(40,100,180))
    settings=Path(env['XDG_CONFIG_HOME'])/'ballpaper';settings.mkdir(parents=True)
    write_data(settings/'transitions.toml', dict(effect='instant'))
    start([str(BIN/'ballpaperd')],env,'daemon');wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'Daemon failed')
    sp.run([str(BIN/'ballpaperctl'),'apply',str(wallpaper)],env=env,check=True)
    def applied():
        data=sp.check_output(['grim','-t','ppm','-'],env=env).split(b'\n',3)[3]
        return tuple(data[:3])==(40,100,180)
    wait_for(applied,'Installed wallpaper renderer failed')
    app=start([str(BIN/'ballpaper'),'--appearance','--directory',str(LIBRARY)],env,'app')
    def mapped(node):
        return node.get('app_id')=='ballpaper' or any(mapped(child) for key in ('nodes','floating_nodes') for child in node.get(key,[]))
    def window_ready():
        tree=sp.check_output(['swaymsg','-t','get_tree'],env=env)
        (output/'window-tree.json').write_bytes(tree)
        return mapped(json.loads(tree))
    wait_for(window_ready,'Installed app did not map a window')
    time.sleep(0.2)
    assert app.poll() is None,'Installed app failed to open'
    sp.run(['grim',str(output/'appearance.png')],env=env,check=True)
    # Allow Sway to advertise the new virtual keyboard before sending input.
    sp.run(['wtype','-s','200','-k','Escape','-s','100','-k','Escape','-s','100'],env=env,check=True)
    wait_for(lambda:app.poll() is not None,'App did not close')
    assert app.returncode==0
    (output/'result.json').write_text(json.dumps(dict(result='passed',checks=['dependencies','commands','installed assets','wallpaper pixels','app launch','clean exit']))+'\n')
finally:
    for process in reversed(processes):stop(process)
    for log in logs:log.close()
    for path in ARTIFACTS.glob('*.log'):(output/path.name).write_bytes(path.read_bytes())
