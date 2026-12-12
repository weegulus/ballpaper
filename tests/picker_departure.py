#!/usr/bin/env python3
"""Pixel-test all layer departures over a real window in an isolated compositor."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_STATE_HOME=str(ARTIFACTS/'state'),
           XDG_CONFIG_HOME=str(ARTIFACTS/'config'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='gles2',
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'NIRI_SOCKET', 'UMBRIEL_SOCKET',
            'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
if 'BALLPAPER_TEST_BIN' in os.environ:
    env.pop('BALLPAPER_LIBRARY_ASSETS_DIR', None)
red, green, blue = (230, 40, 50), (40, 210, 70), (35, 95, 210)
views = ['slices', 'depth', 'wall', 'hex', 'sandy', 'hand', 'collection', 'fan']
settings = ARTIFACTS/'config/ballpaper/transitions.toml'
settings.parent.mkdir(parents=True)

def configure(effect):
    write_data(settings, dict(version=1, effect=effect, direction='left', duration_ms=300,
        preview_interval_ms=30000, window_reveal_start_percent=0, window_reveal_duration_ms=700))

def ctl(*args):
    return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))

def frame():
    raw = sp.check_output(['grim', '-o', 'HEADLESS-1', '-t', 'ppm', '-'], env=env)
    return raw, raw.split(b'\n', 3)[3]

def coverage(pixels, color):
    # Sample the entire output, not just the centre (selected cards can start anywhere).
    return sum(tuple(pixels[i:i+3]) == color for i in range(0, len(pixels), 3*37)) / len(range(0, len(pixels), 3*37))

def keys(*args):
    sp.run(['wtype', '-s', '100', *args, '-s', '50'], env=env, check=True)

def current():
    row = ctl('status')['outputs'][0]
    return row['current']['path'] if row['current'] and not row['pending'] else None

try:
    for i in range(12):
        png(LIBRARY/f'{i:02d}.png', 320, 180, lambda x, y, c=blue if i == 0 else red: c)
    preview = ARTIFACTS/'preview'; preview.mkdir()
    png(preview/'green.png', 320, 180, lambda x, y: green)
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\n'
                    'focus_follows_mouse no\nfor_window [app_id="ballpaper"] border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'Compositor failed')
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock')))
    daemon = start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(), 'Daemon failed')
    configure('instant'); ctl('apply', LIBRARY/'01.png')
    wait_for(lambda: current() == str(LIBRARY/'01.png'), 'Baseline failed')
    window = start([str(BIN/'ballpaper'), '--effects', '--directory', str(preview)], env, 'window')
    time.sleep(1.5); keys('-k', 'Return', '-k', 'F11')
    wait_for(lambda: coverage(frame()[1], green) > .3, 'Window missing')
    window_coverage = coverage(frame()[1], green)
    configure('wipe')
    results = {}
    for view in views:
        duration = 2.6 if view == 'hex' else 2.2
        app = start([str(BIN/'ballpaper'), '--layer', '--view', view, '--directory', str(LIBRARY)], env, view)
        time.sleep(.65)
        raw, before = frame(); (ARTIFACTS/f'{view}-before.ppm').write_bytes(raw)
        initial = coverage(before, blue)
        assert initial > .005, (view, 'Selected image missing', initial)
        keys('-k', 'Return')
        begin = time.monotonic(); rows = []; saved = set()
        while time.monotonic()-begin < 4.2:
            raw, pixels = frame(); t = time.monotonic()-begin
            rows.append((round(t, 3), coverage(pixels, blue), coverage(pixels, green), coverage(pixels, red)))
            for phase, at in [('lift', .3), ('expand', 1.3), ('fullscreen', duration+.05), ('reveal', duration+.6)]:
                if t >= at and phase not in saved:
                    (ARTIFACTS/f'{view}-{phase}.ppm').write_bytes(raw); saved.add(phase)
        results[view] = rows
        write_data(ARTIFACTS/'samples.json', results)
        assert any(b > .98 for t, b, g, r in rows), (view, 'Selection never filled the screen', rows)
        assert next(t for t, b, g, r in rows if b > .98) > duration-.3, (view, 'Departure rushed to fullscreen')
        assert all(abs(b-initial) < .02 for t, b, g, r in rows if t < .3), (view, 'Selection zoomed before separating')
        full_times = [t for t, b, g, r in rows if b > .98]
        assert full_times[-1]-full_times[0] >= .25, (view, 'Fullscreen image did not settle before fading')
        assert any(initial+.06 < b < .92 for t, b, g, r in rows if t < duration), (view, 'No visible expansion', rows)
        assert all(r < .95 for t, b, g, r in rows), (view, 'Old wallpaper replaced the scene', rows)
        assert any(g > .002 for t, b, g, r in rows if .15 < t < duration*.6), (view, 'Window disappeared during separation', rows)
        assert rows[-1][2] > window_coverage-.02, (view, 'Window failed to return', rows[-1])
        wait_for(lambda: app.poll() is not None, view+' did not close after reveal')
        assert app.returncode == 0
        assert current() == str(LIBRARY/'00.png')
        assert ctl('status')['outputs'][0]['current']['picker'] == view
        print(view, 'passed', flush=True)
    # Remove the window to verify the picker installed a real background.
    stop(window)
    wait_for(lambda: coverage(frame()[1], blue) > .98, 'Settled background missing')
    # Enter during carousel travel must carry the newly chosen identity, without
    # waiting for the carousel to reach its centred resting position.
    for view in ('slices', 'depth', 'fan'):
        app = start([str(BIN/'ballpaper'), '--layer', '--view', view, '--directory', str(LIBRARY)], env, view+'-moving')
        time.sleep(.6); keys('-k', 'Right', '-s', '40', '-k', 'Return')
        time.sleep(.25)
        assert app.poll() is None, view+' closed before its departure'
        wait_for(lambda: app.poll() is not None, view+' moving selection did not finish')
        assert current() == str(LIBRARY/'01.png'), view+' applied the previous selection'
        assert coverage(frame()[1], red) > .98
    # Click an off-centre hex directly; pointer and keyboard use the same handoff.
    pointer = sp.Popen([str(ROOT/'build/pointer-test-driver'), 'HEADLESS-1'], env=env,
                       stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(pointer); assert pointer.stdout.readline().strip() == 'ready'
    app = start([str(BIN/'ballpaper'), '--layer', '--view', 'hex', '--directory', str(LIBRARY)], env, 'hex-click')
    time.sleep(.6)
    for command in ('move 607 202 1440 1000', 'click'):
        pointer.stdin.write(command+'\n'); pointer.stdin.flush()
        assert pointer.stdout.readline().strip() == 'ok'
    wait_for(lambda: app.poll() is not None, 'Click departure did not finish')
    assert current() == str(LIBRARY/'02.png'), 'Click departed with the wrong hex'
    stop(pointer)
    # Escape during motion restores the picker and does not apply the wallpaper.
    configure('instant'); ctl('apply', LIBRARY/'01.png')
    wait_for(lambda: current() == str(LIBRARY/'01.png'), 'Reset failed')
    configure('wipe')
    app = start([str(BIN/'ballpaper'), '--layer', '--view', 'hex', '--directory', str(LIBRARY)], env, 'cancel')
    time.sleep(.6); keys('-k', 'Return'); time.sleep(.3); keys('-k', 'Escape'); time.sleep(.3)
    assert app.poll() is None, 'Cancellation closed the picker'
    assert current() == str(LIBRARY/'01.png'), 'Cancelled departure changed wallpaper'
    assert .005 < coverage(frame()[1], blue) < .5, 'Cancellation did not restore cards'
    keys('-k', 'Escape'); wait_for(lambda: app.poll() is not None, 'Picker did not close')
    # A service failure after expansion must restore the selection instead of leaving an overlay.
    app = start([str(BIN/'ballpaper'), '--layer', '--view', 'slices', '--directory', str(LIBRARY)], env, 'failed-apply')
    time.sleep(.6); keys('-k', 'Return'); time.sleep(.3)
    selected = LIBRARY/'00.png'; original = selected.read_bytes(); selected.unlink()
    time.sleep(3)
    assert app.poll() is None, 'Failed installation closed the picker'
    assert current() == str(LIBRARY/'01.png'), 'Failed installation changed wallpaper'
    assert .005 < coverage(frame()[1], blue) < .8, 'Failed installation did not restore cards'
    selected.write_bytes(original)
    keys('-k', 'Escape'); wait_for(lambda: app.poll() is not None, 'Failed picker did not close')
    assert daemon.poll() is None
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS))), flush=True)
finally:
    for process in reversed(processes): stop(process)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
