#!/usr/bin/env python3
"""Pixel-check shared surface opacity across pages in an isolated compositor."""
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
settings = ARTIFACTS/'config/ballpaper/appearance.toml'
settings.parent.mkdir(parents=True)
background = (40, 100, 180)
container, elevated, hover = (32, 37, 44), (34, 42, 52), (52, 56, 62)

def screen():
    data = sp.check_output(['grim', '-o', 'HEADLESS-1', '-t', 'ppm', '-'], env=env)
    _, size, _, pixels = data.split(b'\n', 3)
    assert size == b'1024 768'
    return pixels

def matches(samples, opacity):
    pixels = screen()
    for x, y, color in samples:
        actual = tuple(pixels[(y*1024+x)*3:(y*1024+x)*3+3])
        expected = tuple(round(c*opacity/100+b*(1-opacity/100)) for c, b in zip(color, background))
        if any(abs(a-b) > 2 for a, b in zip(actual, expected)):
            return False
    return True

def shot(name):
    sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/(name+'.png'))], env=env, check=True)

try:
    png(LIBRARY/'blue.png', 96, 64, lambda x, y: background)
    config = ARTIFACTS/'sway.conf'
    config.write_text('output HEADLESS-1 mode 1024x768\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway', '-c', str(config)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'No compositor')
    start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(), 'No service')
    sp.run([str(BIN/'ballpaperctl'), 'apply', str(LIBRARY/'blue.png')], env=env, check=True, stdout=sp.DEVNULL)
    wait_for(lambda: matches([(700, 650, background)], 0), 'Wallpaper missing')
    driver = sp.Popen([str(BIN/'pointer-test-driver'), 'HEADLESS-1'], env=env, stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(driver)
    assert driver.stdout.readline().strip() == 'ready'
    def click(x, y):
        for command in (f'move {x} {y} 1024 768', 'click', 'move 1010 740 1024 768'):
            driver.stdin.write(command+'\n'); driver.stdin.flush()
            assert driver.stdout.readline().strip() == 'ok'
            time.sleep(.08)
        time.sleep(.2)

    for glass in (True, False):
        for opacity in (0, 50, 100):
            write_data(settings, dict(background_opacity=opacity, glass_buttons=glass, frosting=50))
            app = start([str(BIN/'ballpaper'), '--windowed', '--directory', str(LIBRARY)], env, f'app-{glass}-{opacity}')
            wait_for(lambda: matches([(780, 110, container)], opacity), 'Search field opacity incorrect')
            time.sleep(.3)
            click(75, 269)
            wait_for(lambda: matches([(700, 320, container), (700, 390, container),
                                      (700, 650, (21, 25, 31)), (50, 600, (16, 19, 25)),
                                      (160, 280, hover)], opacity), 'Schedule card/sidebar opacity incorrect')
            shot(f'schedule-{glass}-{opacity}')
            # Dropdowns overlap cards, and their rows overlap the menu background.
            click(280, 418)
            wait_for(lambda: matches([(440, 500, elevated), (440, 475, hover)], opacity), 'Dropdown opacity stacked over its card')
            sp.run(['wtype', '-s', '100', '-k', 'Escape', '-s', '150'], env=env, check=True)
            sp.run(['wtype', '-s', '100', '-k', 'F2', '-s', '150'], env=env, check=True)
            wait_for(lambda: matches([(450, 315, elevated)], opacity), 'Picker card opacity incorrect')
            sp.run(['wtype', '-s', '100', '-k', 'F4', '-s', '150'], env=env, check=True)
            wait_for(lambda: matches([(780, 196, elevated), (450, 397, elevated)], opacity), 'Effects card/search opacity incorrect')
            shot(f'effects-{glass}-{opacity}')
            stop(app)
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS), checks=[
        '0/50/100% on Schedule, picker and effects cards', 'search fields and navigation',
        'overlapping dropdown surfaces', 'glass and flat button finishes']), indent=2))
except Exception:
    shot('failure')
    raise
finally:
    for proc in reversed(processes): stop(proc)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
