#!/usr/bin/env python3
"""Folder persistence, independent preview controls and exclusive layer launches."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env = dict(os.environ, HOME=str(ARTIFACTS), XDG_RUNTIME_DIR=str(RUNTIME),
           XDG_CONFIG_HOME=str(ARTIFACTS/'config'), XDG_STATE_HOME=str(ARTIFACTS/'state'),
           XDG_CACHE_HOME=str(ARTIFACTS/'cache'), BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='gles2')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
config = ARTIFACTS/'config/ballpaper/layer.toml'
new_library = ARTIFACTS/'saved wallpapers'
new_library.mkdir()

def keys(*args):
    sp.run(['wtype', '-s', '100', *args, '-s', '100'], env=env, check=True)

def saved():
    return read_data(config)

def layer(name, *args):
    app = start([str(BIN/'ballpaper'), '--layer', *args], env, name)
    time.sleep(.8)
    assert app.poll() is None, (name, (ARTIFACTS/(name+'.log')).read_text())
    return app

try:
    for i in range(16):
        png(new_library/f'{i:02d}.png', 160, 100, lambda x, y, i=i: (40+i*10, 60+y, 80+x))
    config.parent.mkdir(parents=True)
    write_data(config, dict(version=1, directory=str(LIBRARY), view='depth',
                                     layouts={'depth': {'card_width_percent': 29}}))
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\ndefault_border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'No compositor')
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock')))
    app = start([str(BIN/'ballpaper'), '--settings'], env, 'settings')
    time.sleep(.8)
    # Make an unsaved geometry edit, then save just the library via Folder.
    keys('-k', '2', '-k', 'Down', '-k', 'Down', '-k', 'Right')
    keys('-M', 'ctrl', 'l', '-m', 'ctrl', '~/saved wallpapers', '-k', 'Return')
    wait_for(lambda: saved()['directory'] == str(new_library), 'Folder was not saved')
    assert saved()['layouts']['depth']['card_width_percent'] == 29, 'Folder committed unsaved layout changes'
    keys('-M', 'ctrl', 'l', '-m', 'ctrl', '/does/not/exist', '-k', 'Return')
    assert saved()['directory'] == str(new_library), 'Invalid folder replaced default'
    keys('-k', 'Escape', '-k', 'Escape')
    wait_for(lambda: app.poll() is not None, 'App did not close')
    # A fresh app reads the saved folder and exposes the new controls.
    app = start([str(BIN/'ballpaper'), '--settings'], env, 'reopened')
    time.sleep(.8)
    keys('-k', '2', '-k', 'Up', '-k', 'Right', '-M', 'ctrl', 's', '-m', 'ctrl')
    state = saved()
    assert state['layouts']['depth']['separate_preview']
    assert state['layouts']['depth']['preview_aspect'] == '16:9'
    assert state['layouts']['depth']['card_width_percent'] == 29
    assert state['directory'] == str(new_library), 'Fresh app did not load saved folder'
    sp.run(['swaymsg', '[app_id="ballpaper"] fullscreen disable, floating enable, resize set width 720 px height 540 px'], env=env, check=True, stdout=sp.DEVNULL)
    time.sleep(.2)
    keys('-k', 'Up', '-k', 'Down')
    sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/'preview-controls-compact.png')], env=env, check=True)
    keys('-k', 'Escape', '-k', 'Escape', '-k', 'Escape')
    wait_for(lambda: app.poll() is not None, 'Settings did not close')
    first = layer('first')
    sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/'independent-preview.png')], env=env, check=True)
    duplicates = [sp.Popen([str(BIN/'ballpaper'), '--layer'], env=env, stdout=sp.PIPE, stderr=sp.PIPE) for _ in range(5)]
    processes.extend(duplicates)
    for duplicate in duplicates:
        _, error = duplicate.communicate(timeout=5)
        assert duplicate.returncode == 0 and b'already open' in error, error
    assert first.poll() is None, 'Duplicate launch closed original picker'
    keys('-k', 'Escape')
    wait_for(lambda: first.poll() is not None, 'Original layer did not close')
    crashed = layer('crashed')
    crashed.kill()
    crashed.wait(timeout=5)
    recovered = layer('recovered', '--directory', str(new_library), '--view', 'hand')
    assert saved() == state, 'CLI override changed saved settings'
    keys('-k', 'Escape')
    wait_for(lambda: recovered.poll() is not None, 'Recovered layer did not close')
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS)), indent=2))
finally:
    for process in reversed(processes):
        stop(process)
    for log in logs:
        log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
