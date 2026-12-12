#!/usr/bin/env python3
"""Windowed startup, single-instance activation and visible Library transitions."""
from settings_io import read_data, write_data
import json
import os
import shlex
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), WLR_BACKENDS='headless',
           WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='pixman', LIBGL_ALWAYS_SOFTWARE='1',
           DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'UMBRIEL_SOCKET', 'NIRI_SOCKET',
            'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS', 'XDG_ACTIVATION_TOKEN'):
    env.pop(key, None)
if 'BALLPAPER_TEST_BIN' in os.environ:
    env.pop('BALLPAPER_LIBRARY_ASSETS_DIR', None)

def sway(command):
    return json.loads(sp.check_output(['swaymsg', '-r', command], env=env))

def windows():
    def walk(node):
        if node.get('app_id') == 'ballpaper': yield node
        for child in node.get('nodes', []) + node.get('floating_nodes', []): yield from walk(child)
    return list(walk(json.loads(sp.check_output(['swaymsg', '-t', 'get_tree', '-r'], env=env))))

def keys(*args): sp.run(['wtype', '-s', '100', *args, '-s', '50'], env=env, check=True)
def ctl(*args): return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))
def settled(path):
    row = ctl('status')['outputs'][0]
    return not row['pending'] and (row['current'] or {}).get('path') == str(path)
def frame():
    raw = sp.check_output(['grim', '-o', 'HEADLESS-1', '-t', 'ppm', '-'], env=env)
    _, size, _, pixels = raw.split(b'\n', 3)
    assert size == b'1440 1000'
    return pixels
def pixel(data, x, y): return tuple(data[(y*1440+x)*3:(y*1440+x)*3+3])
def relaunch(*args):
    result = sp.run([str(BIN/'ballpaper'), *args], env=env, capture_output=True, timeout=15)
    assert result.returncode == 0, result.stderr.decode()
    assert len(windows()) == 1, 'Relaunch created a duplicate window'
def concurrent_launches(label):
    launches = [start([str(BIN/'ballpaper'), '--directory', str(LIBRARY)], env, label+str(i)) for i in range(4)]
    wait_for(lambda: sum(p.poll() is None for p in launches) == 1 and len(windows()) == 1,
             'Simultaneous launches did not converge to one window')
    assert all(p.returncode in (None, 0) for p in launches), 'A forwarded launch failed'
    return next(p for p in launches if p.poll() is None)

try:
    red, green = (230, 40, 50), (40, 210, 70)
    baseline, chosen = ARTIFACTS/'red.png', LIBRARY/'green.png'
    for path, colour in ((baseline, red), (chosen, green)):
        png(path, 160, 100, lambda x, y, c=colour: c)
    settings = ARTIFACTS/'config/ballpaper'
    settings.mkdir(parents=True)
    def configure(effect):
        write_data(settings/'library-transitions.toml', dict(version=1, effect=effect,
            duration_ms=1800, window_reveal_start_percent=100, window_reveal_duration_ms=200))
    configure('crossfade')
    write_data(settings/'transitions.toml', dict(version=1, effect='instant'))
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1440x1000\nseat seat0 fallback true\n'
                    'focus_follows_mouse no\nfocus_on_window_activation focus\n'
                    'for_window [app_id="ballpaper"] floating enable, border none, resize set 1160 760, move position center\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'No compositor')
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock')))
    start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(), 'No daemon')
    ctl('apply', baseline)
    wait_for(lambda: settled(baseline), 'Baseline failed')
    app = concurrent_launches('startup-')
    window = windows()[0]
    assert not window['fullscreen_mode'], 'App started fullscreen'
    window_id = window['id']
    time.sleep(1)
    def title_pixels():
        data = frame()
        left, top = window['rect']['x']+216, window['rect']['y']+27
        return b''.join(data[((top+row)*1440+left)*3:((top+row)*1440+left+270)*3] for row in range(30))
    titles = []
    for args in (('--settings',), ('--appearance',), ('--effects',), ()):
        relaunch(*args)
        assert windows()[0]['id'] == window_id
        time.sleep(.2)
        titles.append(title_pixels())
    assert len(set(titles[:3])) == 3, 'Page arguments were not forwarded'
    assert titles[2] == titles[3], 'Plain relaunch changed the current page'
    # Launch through Sway to exercise forwarding of a compositor activation token.
    sway('workspace 2')
    sway('exec ' + shlex.quote(str(BIN/'ballpaper')))
    wait_for(lambda: len(windows()) == 1 and windows()[0]['focused'], 'Relaunch did not focus the existing window')
    relaunch('--directory', str(LIBRARY), '--view', 'wall')
    time.sleep(1)
    x, y = window['rect']['x']+40, window['rect']['y']+100
    keys('-k', 'Return')
    samples = []
    begin = time.monotonic()
    while time.monotonic()-begin < 1.4:
        data = frame()
        samples.append((pixel(data, x, y), pixel(data, 20, 20)))
    assert any(a == b and 45 < a[0] < 225 and 45 < a[1] < 205 for a, b in samples), samples
    wait_for(lambda: settled(chosen), 'Library did not apply selected wallpaper')
    def app_visible():
        data = frame()
        return pixel(data, x, y) != pixel(data, 20, 20)
    wait_for(app_visible, 'Transition did not reveal the app')
    time.sleep(1)
    assert app_visible(), 'App did not remain visible after the transition'
    assert windows()[0]['focused'], 'Transition stole keyboard focus'
    sp.run(['grim', str(ARTIFACTS/'library-after-transition.png')], env=env, check=True)
    # CLI and Instant keep the app visible.
    ctl('apply', baseline)
    wait_for(lambda: settled(baseline), 'CLI apply failed')
    assert app_visible()
    configure('instant'); keys('-k', 'Return')
    wait_for(lambda: settled(chosen), 'Instant apply failed')
    assert app_visible()
    keys('-k', 'F11')
    wait_for(lambda: windows()[0]['fullscreen_mode'], 'F11 did not enter fullscreen')
    relaunch()
    assert windows()[0]['fullscreen_mode'], 'Relaunch reset the existing window state'
    keys('-k', 'F11')
    layer = start([str(BIN/'ballpaper'), '--layer', '--directory', str(LIBRARY)], env, 'layer')
    time.sleep(1)
    assert layer.poll() is None and len(windows()) == 1, 'Layer picker could not coexist with the app'
    keys('-k', 'Escape')
    wait_for(lambda: layer.poll() is not None, 'Layer picker did not close')
    assert app.poll() is None
    # Abrupt exit leaves the socket behind; concurrent restart must still work.
    app.kill(); app.wait()
    wait_for(lambda: not windows(), 'Killed window remained')
    app = concurrent_launches('restart-')
    assert not windows()[0]['fullscreen_mode']
    stop(app)
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS), checks=[
        'windowed startup and F11', 'concurrent startup and stale socket recovery',
        'repeat launch and settings forwarding', 'activation across workspaces',
        'Library transition visible above app and reveals it again', 'Instant and CLI stay quiet',
        'independent layer picker'])), flush=True)
finally:
    for proc in reversed(processes): stop(proc)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
