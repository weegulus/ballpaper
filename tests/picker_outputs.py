#!/usr/bin/env python3
"""Layer placement stays separate from all-display and explicit-output applies."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), WLR_BACKENDS='headless',
           WLR_HEADLESS_OUTPUTS='2', WLR_RENDERER='pixman', LIBGL_ALWAYS_SOFTWARE='1',
           DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'UMBRIEL_SOCKET', 'NIRI_SOCKET',
            'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
outputs = ['HEADLESS-1', 'HEADLESS-2']
red, green, blue = (210, 40, 30), (30, 190, 70), (35, 80, 210)

def ctl(*args): return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))
def status(): return {row['name']: row for row in ctl('status')['outputs']}
def settled(expected):
    rows = status()
    return all(name in rows and not rows[name]['pending'] and not rows[name]['error']
               and (rows[name]['current'] or {}).get('path') == str(path) for name, path in expected.items())
def keys(*args): sp.run(['wtype', '-s', '100', *args, '-s', '100'], env=env, check=True)
def pixel(output):
    data = sp.check_output(['grim', '-o', output, '-t', 'ppm', '-'], env=env)
    _, size, _, pixels = data.split(b'\n', 3)
    width, height = map(int, size.split())
    at = ((height//2)*width+width//2)*3
    return tuple(pixels[at:at+3])

try:
    selected = LIBRARY/'selected.png'
    baseline = [ARTIFACTS/'red.png', ARTIFACTS/'green.png']
    for path, colour in [(selected, blue), *zip(baseline, [red, green])]:
        png(path, 96, 64, lambda x, y, c=colour: c)
    settings = ARTIFACTS/'config/ballpaper'
    settings.mkdir(parents=True)
    write_data(settings/'transitions.toml', dict(version=1, effect='instant', window_reveal_duration_ms=100))
    write_data(settings/'layer.toml', dict(version=1, directory=str(LIBRARY), layouts={
        view: dict(departure_duration_ms=500, expansion_duration_ms=500, fullscreen_hold_ms=0)
        for view in ('slices', 'wall')}))
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 800x600 pos 0 0\noutput HEADLESS-2 mode 1024x768 pos 800 0\nseat seat0 fallback true\nfocus_follows_mouse no\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'No compositor')
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(), 'No service')
    wait_for(lambda: len(status()) == 2, 'Service did not discover both displays')

    def reset():
        for output, path in zip(outputs, baseline): ctl('apply', path, '--output', output)
        wait_for(lambda: settled(dict(zip(outputs, baseline))), 'Baseline did not settle')
    def choose(name, view, target=None, cancel=False):
        command = [str(BIN/'ballpaper'), '--layer', '--view', view, '--directory', str(LIBRARY)]
        if target: command += ['--output', target]
        app = start(command, env, name)
        time.sleep(.8)
        assert app.poll() is None, 'Layer picker exited before input'
        keys('-k', 'Escape' if cancel else 'Return')
        wait_for(lambda: app.poll() is not None, 'Layer picker did not finish')
        assert app.returncode == 0

    for view in ('slices', 'wall'):
        reset()
        # Opening on the second monitor must not restrict the apply to it.
        sp.run(['swaymsg', 'focus output HEADLESS-2'], env=env, check=True, stdout=sp.DEVNULL)
        choose(view+'-all', view)
        wait_for(lambda: settled({output: selected for output in outputs}), 'Default picker did not update every display')
        assert all(pixel(output) == blue for output in outputs), 'A display kept its old rendered wallpaper'
        sp.run(['grim', str(ARTIFACTS/(view+'-all-displays.png'))], env=env, check=True)
        reset()
        choose(view+'-explicit', view, 'HEADLESS-2')
        wait_for(lambda: settled({'HEADLESS-1': baseline[0], 'HEADLESS-2': selected}), 'Explicit output scope was not preserved')
        assert pixel('HEADLESS-1') == red and pixel('HEADLESS-2') == blue
        reset()
        choose(view+'-cancel', view, cancel=True)
        assert settled(dict(zip(outputs, baseline))), 'Cancelling changed a wallpaper'
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS), checks=[
        'default apply updates both displays', 'explicit output changes only that display',
        'slices and gallery picker paths', 'rendered pixels on both monitors', 'cancel preserves both wallpapers'])), flush=True)
finally:
    for proc in reversed(processes): stop(proc)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
