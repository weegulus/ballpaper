#!/usr/bin/env python3
"""Curved desktop cards remain visible and clickable outside the placement band."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='gles2',
           LIBGL_ALWAYS_SOFTWARE='1', BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
           DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'NIRI_SOCKET', 'UMBRIEL_SOCKET',
            'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
settings = ARTIFACTS/'config/ballpaper'
settings.mkdir(parents=True)
gold = (240, 180, 90)

def keys(*args): sp.run(['wtype', '-s', '100', *args, '-s', '100'], env=env, check=True)
def ctl(*args): return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))
def frame(): return sp.check_output(['grim', '-t', 'ppm', '-'], env=env).split(b'\n', 3)[3]
def points(pixels, edge):
    # 45% band at the centre: y=220..580. Leave 15px for antialiasing/shadows.
    rows = range(595, 790, 4) if edge == 'bottom' else range(10, 205, 4)
    return [(x, y) for y in rows for x in range(20, 1260, 4)
            if tuple(pixels[(y*1280+x)*3:(y*1280+x)*3+3]) == gold]

try:
    for i in range(24): png(LIBRARY/f'{i:02}.png', 320, 180, lambda x, y: gold)
    background = ARTIFACTS/'desktop.png'
    png(background, 96, 64, lambda x, y: (25, 50, 100))
    write_data(settings/'transitions.toml', dict(version=1, effect='instant', window_reveal_duration_ms=100))
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1280x800\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'No compositor')
    start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(), 'No service')
    driver = sp.Popen([str(BIN/'pointer-test-driver'), 'HEADLESS-1'], env=env, stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(driver)
    assert driver.stdout.readline().strip() == 'ready'
    for edge in ('bottom', 'top'):
        ctl('apply', background)
        wait_for(lambda: ctl('status')['outputs'][0]['pending'] is None, 'Background not ready')
        style = dict(height_percent=45, position_percent=50, edge=edge, gap=44,
                     departure_duration_ms=600, expansion_duration_ms=600, fullscreen_hold_ms=100)
        write_data(settings/'layer.toml', dict(version=1, view='hand', layouts=dict(hand=style)))
        app = start([str(BIN/'ballpaper'), '--layer', '--view', 'hand', '--directory', str(LIBRARY)], env, edge+'-picker')
        visible = wait_for(lambda: points(frame(), edge), 'Curved cards were clipped to the '+edge+' of the band')
        assert len(visible) > 100, 'Only shadows escaped the band'
        sp.run(['grim', str(ARTIFACTS/(edge+'-overflow.png'))], env=env, check=True)
        x, y = visible[len(visible)//2]
        for command in (f'move {x} {y} 1280 800', 'click'):
            driver.stdin.write(command+'\n'); driver.stdin.flush()
            assert driver.stdout.readline().strip() == 'ok'
            time.sleep(.1)
        wait_for(lambda: app.poll() is not None, 'Visible card outside the band did not accept pointer selection')
        assert app.returncode == 0
        current = ctl('status')['outputs'][0]['current']['path']
        assert str(LIBRARY) in current, 'Pointer selection did not apply a wallpaper'
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS), checks=[
        'curved cards visible above and below band', 'overflow accepts pointer selection',
        'selection expansion and installation complete']), indent=2), flush=True)
except Exception:
    sp.run(['grim', str(ARTIFACTS/'failure.png')], env=env)
    raise
finally:
    for proc in reversed(processes): stop(proc)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
