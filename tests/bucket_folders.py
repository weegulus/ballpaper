#!/usr/bin/env python3
"""Link folders through the native chooser and rotate their changing contents."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, BIN, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='pixman',
           LIBGL_ALWAYS_SOFTWARE='1', WLR_RENDERER_ALLOW_SOFTWARE='1', BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
           DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'NIRI_SOCKET', 'UMBRIEL_SOCKET',
            'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
config_path = ARTIFACTS/'config/ballpaper/buckets.toml'

def config(): return read_data(config_path)
def bucket(): return next((b for b in config()['buckets'].values() if b['name'] == 'Folders'), None)
def ctl(*args): return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))
def keys(*args): sp.run(['wtype', '-s', '100', *args, '-s', '150'], env=env, check=True)
def shot(name): sp.run(['grim', str(ARTIFACTS/(name+'.png'))], env=env, check=True)
def current(): return (ctl('status')['outputs'][0].get('current') or {}).get('path')

try:
    folder = ARTIFACTS/'sorted wallpapers'
    nested = folder/'nested'
    nested.mkdir(parents=True)
    first, second = folder/'a.png', nested/'b.png'
    png(first, 96, 64, lambda x, y: (100, 80, 200))
    portal = sp.Popen([str(BIN/'file-chooser-test'), '--serve', str(folder), str(nested)], env=env,
                      stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(portal)
    env['DBUS_SESSION_BUS_ADDRESS'] = portal.stdout.readline().strip()
    assert env['DBUS_SESSION_BUS_ADDRESS'].startswith('unix:')
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1280x800\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'No compositor')
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(), 'No service')
    app = start([str(BIN/'ballpaper'), '--windowed', '--directory', str(ARTIFACTS/'missing-library')], env, 'app')
    time.sleep(.8)
    driver = sp.Popen([str(BIN/'pointer-test-driver'), 'HEADLESS-1'], env=env, stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(driver)
    assert driver.stdout.readline().strip() == 'ready'
    def click(x, y, width=1280, height=800):
        for command in (f'move {x} {y} {width} {height}', 'click'):
            driver.stdin.write(command+'\n'); driver.stdin.flush()
            assert driver.stdout.readline().strip() == 'ok'
            time.sleep(.15)

    keys('b', 'n', 'Folders', '-k', 'Return')
    wait_for(lambda: bucket() is not None, 'Bucket was not created')
    click(400, 364)
    wait_for(lambda: bucket().get('folders') == [str(folder), str(nested)], 'Chooser did not link both folders immediately')
    assert bucket()['members'] == [] and 'directory' not in config()
    click(400, 364)
    time.sleep(.3)
    assert len(bucket()['folders']) == 2, 'Duplicate folder selection was not ignored'
    shot('linked-folders-wide')
    click(400, 210)
    ctl('buckets', 'rotation', 'Folders', 1, 'name')
    wait_for(lambda: current() == str(first), 'Linked folder did not supply rotation')
    png(second, 96, 64, lambda x, y: (40, 160, 80))
    first.unlink()
    wait_for(lambda: current() == str(second), 'Rotation did not discover new nested wallpaper')
    stop(app)
    app = start([str(BIN/'ballpaper'), '--windowed', '--directory', str(ARTIFACTS/'missing-library')], env, 'reopened-app')
    time.sleep(.8)
    keys('b')
    assert bucket()['folders'] == [str(folder), str(nested)], 'Folder links were not persisted'
    shot('linked-folders-reopened')
    sp.run(['swaymsg', '[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'], env=env, check=True, stdout=sp.DEVNULL)
    time.sleep(.3)
    shot('linked-folders-compact')
    keys('-k', 'Page_Down')
    shot('linked-folders-compact-scrolled')
    # Return to the large layout and unlink both overlapping sources.
    sp.run(['swaymsg', '[app_id="ballpaper"] floating disable'], env=env, check=True, stdout=sp.DEVNULL)
    time.sleep(.3)
    keys('-k', 'Page_Up', '-k', 'Page_Up')
    click(1190, 486)
    wait_for(lambda: bucket()['folders'] == [str(nested)], 'Folder Remove did not unlink the source')
    click(1190, 486)
    wait_for(lambda: bucket()['folders'] == [], 'Last folder could not be unlinked')
    assert second.exists(), 'Unlinking deleted an original wallpaper'
    shot('folders-unlinked')
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS), checks=[
        'multiple folder selection', 'overlapping folder links', 'duplicate selection',
        'missing Library', 'new nested wallpaper used for rotation', 'persistence',
        'compact layout', 'unlink preserves files'])), flush=True)
except Exception:
    if 'WAYLAND_DISPLAY' in env:
        shot('failure')
    raise
finally:
    for proc in reversed(processes): stop(proc)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
