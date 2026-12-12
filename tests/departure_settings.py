#!/usr/bin/env python3
"""Save per-picker departures through the UI and verify their actual layer timings."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_STATE_HOME=str(ARTIFACTS/'state'),
           XDG_CONFIG_HOME=str(ARTIFACTS/'config'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER=os.environ.get('BALLPAPER_TEST_RENDERER','gles2'),
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'NIRI_SOCKET', 'UMBRIEL_SOCKET', 'HYPRLAND_INSTANCE_SIGNATURE'):
    env.pop(key, None)
if 'BALLPAPER_TEST_BIN' in os.environ:
    env.pop('BALLPAPER_LIBRARY_ASSETS_DIR', None)
views = ['slices', 'depth', 'wall', 'hex', 'sandy', 'hand', 'collection', 'fan']
effects = ['spin', 'scatter', 'peel', 'lift', 'drop', 'unfold', 'fold', 'slide']
choices = ['default', 'unfold', 'lift', 'drop', 'spin', 'scatter', 'fold', 'slide', 'peel']
config = ARTIFACTS/'config/ballpaper/layer.toml'
settings = config.with_name('transitions.toml')
red, blue = (230, 40, 50), (35, 95, 210)

def keys(*args):
    sp.run(['wtype', '-s', '100', *args, '-s', '50'], env=env, check=True)

def steps(key, count):
    return ['-k', key]*count

def save():
    keys('-M', 'ctrl', 's', '-m', 'ctrl')
    return read_data(config)

def ctl(*args):
    return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))

def current():
    row = ctl('status')['outputs'][0]
    return row['current']['path'] if row['current'] and not row['pending'] else None

def frame():
    return sp.check_output(['grim', '-o', 'HEADLESS-1', '-t', 'ppm', '-'], env=env).split(b'\n', 3)[3]

def blue_area(data):
    return sum(tuple(data[i:i+3]) == blue for i in range(0, len(data), 111)) / len(range(0, len(data), 111))

def shot(name):
    sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/(name+'.png'))], env=env, check=True)

try:
    for i in range(12):
        png(LIBRARY/f'{i:02d}.png', 320, 180, lambda x, y, c=blue if i == 0 else red: c)
    settings.parent.mkdir(parents=True)
    write_data(settings, dict(version=1, effect='instant', duration_ms=300, window_reveal_duration_ms=200))
    original_global = settings.read_bytes()
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\nfocus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'Compositor failed')
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock')))
    daemon = start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(), 'Daemon failed')
    app = start([str(BIN/'ballpaper'), '--settings', '--directory', str(LIBRARY)], env, 'settings')
    time.sleep(.7)
    keys('-k', '1'); previous = save()
    for i, view in enumerate(views):
        # Card layouts append four independent-preview controls after departure.
        keys('-k', str(i+1), *steps('Up', 7 if view in ('depth', 'sandy', 'hand', 'collection') else 3), *steps('Right', choices.index(effects[i])))
        duration = 800+100*i
        original_duration = previous['layouts'][view]['departure_duration_ms']
        keys('-k', 'Down', *steps('Left', (original_duration-duration)//100), '-k', 'Down',
             *steps('Right' if i >= 3 else 'Left', abs(i-3)))
        state = save(); profile = state['layouts'][view]
        assert (profile['departure_effect'], profile['departure_duration_ms'], profile['fullscreen_hold_ms']) == (effects[i], duration, i*100)
        assert 'transition' not in profile and 'transition_duration_ms' not in profile
        for other in views:
            if other != view: assert state['layouts'][other] == previous['layouts'][other], (view, 'Changed another picker', other)
        previous = state
    shot('departure-controls')
    keys('-k', 'Escape', '-k', 'Escape', '-k', 'Escape'); wait_for(lambda: app.poll() is not None, 'Settings did not close')
    assert settings.read_bytes() == original_global
    samples = {}
    for i, view in enumerate(views):
        ctl('apply', LIBRARY/'01.png'); wait_for(lambda: current() == str(LIBRARY/'01.png'), 'Baseline failed')
        app = start([str(BIN/'ballpaper'), '--layer', '--view', view, '--directory', str(LIBRARY)], env, view)
        time.sleep(.6); keys('-k', 'Return')
        begin = time.monotonic(); rows = []; captured = False
        while app.poll() is None and time.monotonic()-begin < 5:
            elapsed = time.monotonic()-begin
            rows.append((elapsed, blue_area(frame())))
            if not captured and elapsed >= (800+100*i)/2000:
                shot(view+'-'+effects[i]); captured = True
        elapsed = time.monotonic()-begin
        expected = (800+100*i+i*100+200)/1000
        assert app.poll() == 0, (view, 'Layer did not close')
        assert expected-.15 <= elapsed <= expected+.7, (view, 'Configured timing ignored', elapsed, expected)
        assert any(b > .97 for _, b in rows), (view, 'Did not reach fullscreen')
        assert current() == str(LIBRARY/'00.png') and blue_area(frame()) > .98
        samples[view] = dict(effect=effects[i], elapsed=elapsed, expected=expected, frames=rows)
        print(view, effects[i], 'passed', flush=True)
    write_data(ARTIFACTS/'samples.json', samples)
    # Reopening, resetting one picker and compact settings keep profiles separate.
    app = start([str(BIN/'ballpaper'), '--settings', '--view', 'hex', '--directory', str(LIBRARY)], env, 'reset-settings')
    time.sleep(.6); assert save()['layouts'] == previous['layouts']
    pointer = sp.Popen([str(ROOT/'build/pointer-test-driver'), 'HEADLESS-1'], env=env,
                       stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(pointer); assert pointer.stdout.readline().strip() == 'ready'
    for command in ('move 250 958 1440 1000', 'click'):
        pointer.stdin.write(command+'\n'); pointer.stdin.flush(); assert pointer.stdout.readline().strip() == 'ok'
    reset = save()
    assert (reset['layouts']['hex']['departure_effect'], reset['layouts']['hex']['departure_duration_ms'], reset['layouts']['hex']['fullscreen_hold_ms']) == ('default', 2600, 300)
    for view in views:
        if view != 'hex': assert reset['layouts'][view] == previous['layouts'][view], 'Reset affected another picker'
    sp.run(['swaymsg', '[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position center'], env=env, check=True, stdout=sp.DEVNULL)
    keys('-k', '8', *steps('Up', 3)); shot('compact-departure-effect')
    keys('-k', 'Down', '-k', 'Down'); shot('compact-departure-timing')
    keys('-k', 'Escape', '-k', 'Escape', '-k', 'Escape'); wait_for(lambda: app.poll() is not None, 'Settings did not close')
    assert settings.read_bytes() == original_global and daemon.poll() is None
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS))), flush=True)
finally:
    for process in reversed(processes): stop(process)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
