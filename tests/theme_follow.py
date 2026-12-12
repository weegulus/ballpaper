#!/usr/bin/env python3
"""Theme exports and committed-wallpaper updates in an isolated headless session."""
from settings_io import read_data, write_data
import json
import os
from pathlib import Path
import shutil
import subprocess as sp
import sys
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           NOCTALIA_CONFIG_HOME=str(ARTIFACTS/'noctalia'), BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='2', WLR_RENDERER='pixman', LIBGL_ALWAYS_SOFTWARE='1',
           THEME_TEST_ROOT=str(ARTIFACTS))
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'DBUS_SESSION_BUS_ADDRESS', 'UMBRIEL_SOCKET', 'NIRI_SOCKET', 'HYPRLAND_INSTANCE_SIGNATURE'):
    env.pop(key, None)
if 'BALLPAPER_TEST_BIN' in os.environ:
    env.pop('BALLPAPER_LIBRARY_ASSETS_DIR', None)
helpers = ARTIFACTS/'helpers'; helpers.mkdir()
real_hellwal = shutil.which('hellwal')
assert real_hellwal
(helpers/'hellwal').write_text(f'''#!{sys.executable}
import os, pathlib, sys, time
root = pathlib.Path(os.environ['THEME_TEST_ROOT'])
if '--image' in sys.argv:
    source = sys.argv[sys.argv.index('--image') + 1]
    with (root/'generation.log').open('a') as log: log.write(source + '\\n')
    if 'slow' in source:
        (root/'started').touch()
        time.sleep(2)
    if (root/'fail-generation').exists(): sys.exit(1)
os.execv({real_hellwal!r}, [{real_hellwal!r}, *sys.argv[1:]])
''')
(helpers/'noctalia').write_text(f'''#!{sys.executable}
import json, os, pathlib, sys, time
root = pathlib.Path(os.environ['THEME_TEST_ROOT'])
if sys.argv[1:] == ['config', 'export', 'merged', '--credentials', 'omit']:
    if (root/'slow-lookup').exists():
        (root/'lookup-started').touch(); time.sleep(2)
    if (root/'bad-lookup').exists(): print('[broken'); sys.exit(0)
    favorites = root/'favorites.toml'
    print('[wallpaper]\\nfavorite=' + favorites.read_text() if favorites.exists() else '')
    sys.exit(0)
if sys.argv[2] == 'theme-mode-set' or (sys.argv[2] == 'color-scheme-set' and sys.argv[3:] != ['custom', 'ballpaper']):
    with (root/'saved-palettes.log').open('a') as log: log.write(json.dumps(sys.argv[2:]) + '\\n')
    print('ok'); sys.exit(0)
assert sys.argv[1:] == ['msg', 'color-scheme-set', 'custom', 'ballpaper'], sys.argv
if (root/'fail-refresh').exists():
    print('error: test refresh failure'); sys.exit(0)
palette = json.loads((pathlib.Path(os.environ['NOCTALIA_CONFIG_HOME'])/'noctalia/palettes/ballpaper.json').read_text())
with (root/'refresh.log').open('a') as log: log.write(json.dumps(palette) + '\\n')
print('ok')
''')
for helper in helpers.iterdir(): helper.chmod(0o755)
env['PATH'] = str(helpers) + ':' + env['PATH']
palette_file = ARTIFACTS/'noctalia/noctalia/palettes/ballpaper.json'

def ctl(*args):
    return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))

def refreshes():
    path = ARTIFACTS/'refresh.log'
    return path.read_text().splitlines() if path.exists() else []

def settled(path, output='HEADLESS-1'):
    return any(row['name'] == output and not row['pending'] and row['current'] and row['current']['path'] == str(path)
               for row in ctl('status')['outputs'])

def keys(*args):
    sp.run(['wtype', '-s', '100', *args, '-s', '100'], env=env, check=True)

def idle():
    return not ctl('status')['theme']['busy']

try:
    images = []
    for name, seed in [('00-red', 0), ('01-blue', 80), ('02-slow', 160), ('03-green', 220)]:
        path = LIBRARY/(name + '.png'); images.append(path)
        png(path, 160, 100, lambda x, y, seed=seed: ((x*2+seed)%256, (y*3+seed)%256, (x+y+seed)%256))
    red, blue, slow, green = images
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1160x760 position 0 0\noutput HEADLESS-2 mode 1160x760 position 1160 0\n'
                    'seat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'Compositor failed')
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock')))
    transitions = ARTIFACTS/'config/ballpaper/transitions.toml'; transitions.parent.mkdir(parents=True)
    write_data(transitions, dict(version=1, effect='instant', duration_ms=300))
    daemon = start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: len(ctl('status')['outputs']) == 2, 'Daemon failed')
    ctl('apply', red); wait_for(lambda: settled(red), 'Initial wallpaper failed')
    assert idle() and not palette_file.exists(), 'Theming was not opt-in'

    # Preview generation and saving must not export. Apply preserves manual edits in both modes.
    ctl('colors', 'generate', red)
    ctl('colors', 'set', 'color4', '#123456')
    assert not palette_file.exists()
    ctl('colors', 'targets', 'noctalia'); ctl('colors', 'apply')
    exported = read_data(palette_file)
    assert exported['dark']['terminal']['normal']['blue'] == '#123456'
    assert exported['light']['terminal']['normal']['blue'] == ctl('colors', 'show')['colors']['color4']['light']['color']
    assert not (ARTIFACTS/'config/noctalia').exists(), 'NOCTALIA_CONFIG_HOME was ignored'
    # A missing Hellwal template must not prevent another enabled target from applying.
    ctl('colors', 'targets', 'hellwal', 'noctalia')
    count = len(refreshes())
    failed = sp.run([str(BIN/'ballpaperctl'), 'colors', 'apply'], env=env, capture_output=True)
    assert failed.returncode and len(refreshes()) == count+1
    assert b'hellwal:' in failed.stderr
    ctl('colors', 'targets', 'noctalia')
    ctl('colors', 'follow', 'on')
    count = len(refreshes())
    ctl('apply', blue)
    wait_for(lambda: settled(blue) and settled(blue, 'HEADLESS-2') and idle() and len(refreshes()) == count+1, 'Automatic theme failed or applied twice')
    baseline = palette_file.read_bytes()
    time.sleep(.3); assert len(refreshes()) == count+1, 'Multi-output apply generated duplicate themes'

    # Picker navigation/cancellation must never generate or publish a theme.
    app = start([str(BIN/'ballpaper'), '--layer', '--view', 'slices', '--directory', str(LIBRARY)], env, 'layer')
    time.sleep(.6); keys('-k', 'Right', '-k', 'Left', '-k', 'Escape')
    wait_for(lambda: app.poll() is not None, 'Layer did not cancel')
    assert palette_file.read_bytes() == baseline and len(refreshes()) == count+1
    broken = ARTIFACTS/'broken.png'; broken.write_bytes(b'not an image')
    ctl('apply', broken)
    wait_for(lambda: any(row['error'] for row in ctl('status')['outputs']), 'Failed image was not rejected')
    assert palette_file.read_bytes() == baseline and len(refreshes()) == count+1

    # Slow generation must not block IPC/rendering and must lose to a newer successful apply.
    ctl('apply', slow); wait_for(lambda: (ARTIFACTS/'started').exists(), 'Slow generator did not start')
    begin = time.monotonic(); ctl('status'); assert time.monotonic()-begin < .5, 'Palette work blocked daemon IPC'
    ctl('apply', green)
    wait_for(lambda: settled(green) and idle() and len(refreshes()) == count+2, 'Newest wallpaper did not win')
    assert ctl('status')['theme']['wallpaper'] == str(green)
    assert ctl('colors', 'show')['wallpaper'] == str(green), 'Shared palette did not follow the wallpaper'
    time.sleep(2.2); assert len(refreshes()) == count+2, 'Stale generation overwrote current theme'
    baseline = palette_file.read_bytes()

    # Disabling follow while generation is in flight prevents its export.
    (ARTIFACTS/'started').unlink()
    ctl('apply', slow); wait_for(lambda: (ARTIFACTS/'started').exists(), 'Second slow job missing')
    ctl('colors', 'follow', 'off'); wait_for(idle, 'Disabled job did not finish')
    assert palette_file.read_bytes() == baseline
    ctl('apply', blue); wait_for(lambda: settled(blue), 'Disabled apply failed')
    assert palette_file.read_bytes() == baseline
    ctl('colors', 'follow', 'on')

    # Helper errors retain the last file and do not turn a successful wallpaper into an error.
    (ARTIFACTS/'fail-generation').touch()
    ctl('apply', red); wait_for(lambda: settled(red) and idle() and ctl('status')['theme']['error'], 'Generation failure not reported')
    assert palette_file.read_bytes() == baseline
    assert all(not row['error'] for row in ctl('status')['outputs'])
    (ARTIFACTS/'fail-generation').unlink()
    (ARTIFACTS/'fail-refresh').touch()
    ctl('apply', blue); wait_for(lambda: settled(blue) and idle() and 'refresh failed' in ctl('status')['theme']['error'], 'Refresh error not reported')
    (ARTIFACTS/'fail-refresh').unlink()
    ctl('apply', green); wait_for(lambda: settled(green) and idle() and not ctl('status')['theme']['error'], 'Retry failed')

    # Saved palettes take priority over generated Noctalia exports, including misses.
    ctl('colors', 'noctalia-saved', 'on')
    favorites = ARTIFACTS/'favorites.toml'
    favorites.write_text('[{path=' + json.dumps(str(red)) + ", palette_source='community', community_palette='Jiva', theme_mode='dark'}]")
    saved_log = ARTIFACTS/'saved-palettes.log'
    def saved_calls():
        return [json.loads(line) for line in saved_log.read_text().splitlines()] if saved_log.exists() else []
    count = len(refreshes())
    ctl('apply', red)
    wait_for(lambda: settled(red) and idle() and len(saved_calls()) == 2, 'Saved palette was not applied')
    assert saved_calls() == [['color-scheme-set', 'community', 'Jiva'], ['theme-mode-set', 'dark']]
    assert len(refreshes()) == count, 'Generated export replaced saved palette'
    ctl('apply', blue)
    wait_for(lambda: settled(blue) and idle(), 'Unmatched wallpaper did not settle')
    assert len(saved_calls()) == 2 and len(refreshes()) == count, 'Unmatched wallpaper changed palette'
    # No favourites, malformed replies and disabled lookups cannot write a palette.
    favorites.unlink()
    ctl('apply', green); wait_for(lambda: settled(green) and idle(), 'Missing favourites did not settle')
    assert not ctl('status')['theme']['error'] and len(saved_calls()) == 2
    (ARTIFACTS/'bad-lookup').touch()
    ctl('apply', red); wait_for(lambda: settled(red) and idle() and ctl('status')['theme']['error'], 'Malformed favourites not reported')
    (ARTIFACTS/'bad-lookup').unlink()
    favorites.write_text('[{path=' + json.dumps(str(red)) + ", palette_source='community', community_palette='Jiva'}]")
    (ARTIFACTS/'slow-lookup').touch()
    ctl('apply', red); wait_for(lambda: (ARTIFACTS/'lookup-started').exists(), 'Lookup did not start')
    ctl('colors', 'noctalia-saved', 'off'); ctl('colors', 'follow', 'off')
    wait_for(idle, 'Disabled lookup did not finish')
    assert len(saved_calls()) == 2, 'Disabled lookup applied stale palette'
    (ARTIFACTS/'slow-lookup').unlink()
    ctl('colors', 'follow', 'on')
    ctl('apply', green); wait_for(lambda: settled(green) and idle(), 'Restore baseline failed')

    # Startup restoration is not a new wallpaper selection.
    count = len(refreshes()); stop(daemon)
    daemon = start([str(BIN/'ballpaperd')], env, 'restored')
    wait_for(lambda: settled(green) and settled(green, 'HEADLESS-2'), 'Wallpaper restore failed')
    time.sleep(.5); assert len(refreshes()) == count

    # Target page at minimum window size; persistent toggles and Apply now via real pointer input.
    sp.run(['swaymsg', 'focus output HEADLESS-1'], env=env, check=True, stdout=sp.DEVNULL)
    app = start([str(BIN/'ballpaper'), '--windowed', '--directory', str(LIBRARY)], env, 'settings')
    time.sleep(.7)
    sp.run(['swaymsg', '[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'], env=env, check=True, stdout=sp.DEVNULL)
    keys('c')
    pointer = sp.Popen([str(ROOT/'build/pointer-test-driver'), 'HEADLESS-1'], env=env, stdin=sp.PIPE, stdout=sp.PIPE, text=True)
    assert pointer.stdout.readline().strip() == 'ready'
    def point(command):
        pointer.stdin.write(command+'\n'); pointer.stdin.flush(); assert pointer.stdout.readline().strip() == 'ok'
    point('move 610 500 1160 760'); point('click'); time.sleep(.3)
    sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/'theme-targets-compact.png')], env=env, check=True)
    # Change wallpaper with the palette editor still open. Apply now must not restore
    # the snapshot loaded when this window first opened.
    ctl('apply', red)
    wait_for(lambda: settled(red) and idle() and len(refreshes()) == count+1, 'Wallpaper did not update with editor open')
    latest = palette_file.read_bytes()
    assert ctl('colors', 'show')['wallpaper'] == str(red)
    point('move 400 300 1160 760'); point('click')
    wait_for(lambda: not ctl('colors', 'targets')['follow_wallpaper'], 'UI follow toggle did not persist')
    keys('-k', 'Return'); wait_for(lambda: len(refreshes()) == count+2, 'Apply now failed')
    assert palette_file.read_bytes() == latest, 'Apply now restored a stale editor snapshot'
    keys('-k', 'Escape', '-k', 'Escape', '-k', 'Escape')
    wait_for(lambda: app.poll() is not None, 'UI did not close')
    pointer.stdin.write('quit\n'); pointer.stdin.flush(); pointer.wait(timeout=3)
    print('Passed: exact exports, refresh, opt-in, multi-output deduplication, picker cancellation, failed loads, latest-wins, disable-in-flight, error reporting, restore, compact target UI')
finally:
    for process in reversed(processes): stop(process)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS)
