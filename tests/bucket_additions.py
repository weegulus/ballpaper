#!/usr/bin/env python3
"""Exercise file-portal and Library additions without a second confirmation click."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER=os.environ.get('WLR_RENDERER', 'gles2'),
           LIBGL_ALWAYS_SOFTWARE='1', BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
           DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'NIRI_SOCKET', 'UMBRIEL_SOCKET',
            'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
config_path = ARTIFACTS/'config/ballpaper/buckets.toml'

def config(): return read_data(config_path)
def bucket(name): return next((b for b in config()['buckets'].values() if b['name'] == name), None)
def keys(*args): sp.run(['wtype', '-s', '100', *args, '-s', '150'], env=env, check=True)
def shot(name): sp.run(['grim', str(ARTIFACTS/(name+'.png'))], env=env, check=True)

try:
    outside = ARTIFACTS/'elsewhere'
    outside.mkdir()
    files = [outside/'space name.png', outside/'second.png']
    for path in files: png(path, 96, 64, lambda x, y: (100, 80, 200))
    for name in ('a', 'b', 'c'): png(LIBRARY/(name+'.png'), 96, 64, lambda x, y: (40, 120, 80))
    portal = sp.Popen([str(BIN/'file-chooser-test'), '--serve', *map(str, files)], env=env,
                      stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(portal)
    env['DBUS_SESSION_BUS_ADDRESS'] = portal.stdout.readline().strip()
    assert env['DBUS_SESSION_BUS_ADDRESS'].startswith('unix:')
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1280x800\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'No compositor')
    start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(), 'No service')
    app = start([str(BIN/'ballpaper'), '--windowed', '--directory', str(ARTIFACTS/'missing-library')], env, 'missing-library-app')
    time.sleep(.8)
    driver = sp.Popen([str(BIN/'pointer-test-driver'), 'HEADLESS-1'], env=env, stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(driver)
    assert driver.stdout.readline().strip() == 'ready'
    def click(x, y):
        for command in (f'move {x} {y} 1280 800', 'click'):
            driver.stdin.write(command+'\n'); driver.stdin.flush()
            assert driver.stdout.readline().strip() == 'ok'
            time.sleep(.15)

    keys('b', 'n', 'Files', '-k', 'Return')
    wait_for(lambda: bucket('Files') is not None, 'Creating a bucket required a Library folder')
    click(400, 316)
    wait_for(lambda: bucket('Files')['members'] == list(map(str, files)), 'Accepted files were not added immediately')
    assert 'directory' not in config(), 'Adding files changed the Library folder'
    shot('files-added-without-library')
    click(400, 316)
    time.sleep(.4)
    assert len(bucket('Files')['members']) == 2, 'Duplicate additions duplicated membership'
    click(400, 210)
    click(75, 125)
    time.sleep(.4)
    shot('active-bucket-without-library')
    stop(app)

    app = start([str(BIN/'ballpaper'), '--windowed', '--directory', str(LIBRARY)], env, 'library-app')
    time.sleep(.8)
    keys('b', 'n', 'Target', '-k', 'Return')
    wait_for(lambda: bucket('Target') is not None, 'Target was not created')
    click(1000, 316)  # Select from Library, retaining this destination.
    time.sleep(.4)
    click(270, 752)
    click(800, 752)  # Add to Target, once.
    wait_for(lambda: len(bucket('Target')['members']) == 3, 'Returning from Library needed another click')
    shot('target-added-directly')

    click(75, 125)
    click(1060, 190)
    time.sleep(.4)
    click(270, 752)
    click(800, 752)
    click(400, 202)  # Files is the first writable destination; All is omitted.
    wait_for(lambda: len(bucket('Files')['members']) == 5, 'Choosing a destination did not add the selection')
    shot('destination-added-immediately')

    click(75, 125)
    click(1060, 190)
    time.sleep(.4)
    click(270, 752)
    click(800, 752)
    click(430, 758)  # New bucket within the destination chooser.
    keys('New destination', '-k', 'Return')
    wait_for(lambda: bucket('New destination') is not None and len(bucket('New destination')['members']) == 3,
             'Creating a destination did not add the selection')
    assert all(path.exists() for path in files)
    assert len(list(LIBRARY.glob('*.png'))) == 3
    shot('new-destination-added')
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS), checks=[
        'file chooser acceptance adds immediately', 'files outside Library and missing Library',
        'duplicate additions', 'known destination from Library', 'choose or create destination adds once',
        'original files preserved']), indent=2), flush=True)
except Exception:
    shot('failure')
    raise
finally:
    for proc in reversed(processes): stop(proc)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
