#!/usr/bin/env python3
"""Pixel/input tests for the chrome-free layer picker, in a private compositor."""
from settings_io import read_data, write_data
import argparse
import json
import os
from pathlib import Path
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

parser = argparse.ArgumentParser()
parser.add_argument('--umbriel')
parser.add_argument('--niri')
parser.add_argument('--pointer', default=str(Path(__file__).resolve().parent.parent / 'build' / 'pointer-test-driver'))
args = parser.parse_args()
colors = [(210, 45, 55), (35, 100, 220), (45, 190, 100), (225, 165, 30), (150, 65, 210), (25, 190, 190), (180, 100, 65)]
for i, color in enumerate(colors):
    png(LIBRARY / f'{i}.png', 96, 64, lambda x, y, c=color: c)
env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_STATE_HOME=str(ARTIFACTS / 'state'),
           XDG_CACHE_HOME=str(ARTIFACTS / 'cache'), XDG_CONFIG_HOME=str(ARTIFACTS / 'config'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='2', WLR_RENDERER='gles2', LIBGL_ALWAYS_SOFTWARE='1',
           BALLPAPER_SOCKET=str(RUNTIME / 'ballpaper.sock'), DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'DBUS_SESSION_BUS_ADDRESS', 'SWAYSOCK', 'NIRI_SOCKET'):
    env.pop(key, None)
if 'BALLPAPER_TEST_BIN' in os.environ:
    env.pop('BALLPAPER_LIBRARY_ASSETS_DIR', None)

def sockets():
    return {p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()}

def ctl(*args):
    return json.loads(sp.check_output([str(BIN / 'ballpaperctl'), *map(str, args)], env=env, stderr=sp.DEVNULL))

def status():
    return {row['name']: row for row in ctl('status')['outputs']}

def screen():
    raw = sp.check_output(['grim', '-o', output, '-t', 'ppm', '-'], env=env)
    magic, size, depth, pixels = raw.split(b'\n', 3)
    width, height = map(int, size.split())
    return width, height, pixels

def segments():
    width, height, pixels = screen()
    row = pixels[width * 3 * 20:width * 3 * 21]
    runs = []
    for x in range(width):
        color = tuple(row[x*3:x*3+3])
        if runs and runs[-1][0] == color:
            runs[-1][1] += 1
        else:
            runs.append([color, 1])
    return runs

def selected():
    runs = segments()
    return max(runs, key=lambda row: row[1])[0]

def centre():
    w, h, pixels = screen()
    return tuple(pixels[(20*w+w//2)*3:(20*w+w//2)*3+3])

def keys(*args):
    sp.run(['wtype', '-s', '300', *args, '-s', '150'], env=env, check=True)

def layer(name, explicit=True):
    command = [str(BIN / 'ballpaper'), '--layer', '--directory', str(LIBRARY)]
    if explicit:
        command += ['--output', output]
    proc = start(command, env, name)
    try:
        wait_for(lambda: len(segments()) == 5 and selected() == colors[0], 'Layer did not fill output with five wallpaper slices', timeout=5)
    except Exception:
        print('Observed segments:', segments(), flush=True)
        sp.run(['grim', '-o', output, str(ARTIFACTS / 'layer-failure.png')], env=env)
        raise
    return proc

try:
    config = ARTIFACTS / 'compositor.conf'
    if args.umbriel:
        config.write_text('[general]\nxwayland = false\nshow_cheatsheet = false\nautostart = []\n')
        compositor = start([args.umbriel, '-c', str(config)], env, 'umbriel')
    else:
        config.write_text('output HEADLESS-1 mode 1440x1000 position 0 0\noutput HEADLESS-2 mode 1280x720 position 1440 0\nseat seat0 fallback true\n')
        compositor = start(['sway', '-c', str(config)], env, 'sway')
    display = wait_for(lambda: next(iter(sockets()), None), 'Private compositor did not start')
    if args.niri:
        before = sockets(); env['WAYLAND_DISPLAY'] = display
        config = ARTIFACTS / 'niri.kdl'; config.write_text('hotkey-overlay { skip-at-startup; }\nxwayland-satellite { off; }\n')
        compositor = start([args.niri, '-c', str(config)], env, 'niri')
        display = wait_for(lambda: next(iter(sockets() - before), None), 'Nested Niri did not start')
    env['WAYLAND_DISPLAY'] = display
    daemon = start([str(BIN / 'ballpaperd')], env, 'daemon')
    outputs = wait_for(lambda: list(status()), 'Service did not start')
    output = 'HEADLESS-1' if 'HEADLESS-1' in outputs else outputs[0]
    ctl('apply', LIBRARY / '6.png')
    wait_for(lambda: all(row['current'] and row['current']['path'].endswith('/6.png') and not row['pending'] for row in status().values()), 'Initial wallpapers failed')
    picker = layer('keyboard-layer')
    width, height, pixels = screen()
    for y in (0, height // 2, height - 1):
        bad = [(x, tuple(pixels[(y*width+x)*3:(y*width+x)*3+3])) for x in range(width) if tuple(pixels[(y*width+x)*3:(y*width+x)*3+3]) not in colors]
        if bad:
            sp.run(['grim', '-o', output, str(ARTIFACTS / 'pixel-failure.png')], env=env)
            raise AssertionError(f'Chrome or uncovered pixels at row {y}: {bad[:12]}')
    keys('-k', 'Right')
    wait_for(lambda: centre() == colors[1] and selected() == colors[1], 'Expanded selection did not stay centred')
    keys('-k', 'Left')
    wait_for(lambda: centre() == colors[0], 'Reverse selection did not recenter')
    time.sleep(.5)  # Let the requested neighbour animation settle before checking idle.
    before = segments(); time.sleep(.5)
    assert segments() == before, 'Slices moved without input'
    keys(*sum((['-k', 'Right'] for _ in range(8)), []))
    wait_for(lambda: selected() == colors[1], 'Arrow wrap did not select expected wallpaper')
    assert all(row['current']['path'].endswith('/6.png') for row in status().values()), 'Browsing applied a wallpaper'
    sp.run(['grim', '-o', output, str(ARTIFACTS / 'layer-keyboard.png')], env=env, check=True)
    keys('-k', 'Return')
    wait_for(lambda: picker.poll() is not None, 'Enter did not close successful layer')
    assert picker.returncode == 0
    wait_for(lambda: status()[output]['current']['path'].endswith('/1.png'), 'Enter did not apply selected wallpaper')
    assert all(row['current']['path'].endswith('/6.png') for name, row in status().items() if name != output), 'Layer changed another output'

    picker = layer('cancel-layer')
    keys('-k', 'Left', '-k', 'Escape')
    wait_for(lambda: picker.poll() is not None, 'Escape did not close layer')
    assert status()[output]['current']['path'].endswith('/1.png'), 'Escape changed the wallpaper'

    driver = sp.Popen([args.pointer, output], env=env, stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(driver)
    has_pointer = driver.stdout.readline().strip() == 'ready'
    assert has_pointer or args.niri, 'Virtual pointer unavailable'
    if has_pointer:
        def pointer(command):
            driver.stdin.write(command + '\n'); driver.stdin.flush()
            assert driver.stdout.readline().strip() == 'ok'
        pointer(f'move {width // 2} {height // 2} {width} {height}')
        picker = layer('pointer-layer')
        pointer(f'move {width - 20} {height // 2} {width} {height}')
        wait_for(lambda: selected() == colors[2], 'Hover did not select rightmost wallpaper')
        assert status()[output]['current']['path'].endswith('/1.png'), 'Hover applied a wallpaper'
        assert centre() == colors[2], 'Hovered wallpaper expanded away from centre'
        pointer(f'move {width - 19} {height // 2} {width} {height}')
        time.sleep(.3)
        assert selected() == colors[2], 'Hover ran away while staying in the same slot'
        sp.run(['grim', '-o', output, str(ARTIFACTS / 'layer-hover.png')], env=env, check=True)
        pointer('click')
        wait_for(lambda: picker.poll() is not None, 'Click did not close successful layer')
        wait_for(lambda: status()[output]['current']['path'].endswith('/2.png'), 'Click did not apply hovered wallpaper')
    if has_pointer:
        pointer(f'move {width // 2} {height // 2} {width} {height}')
        picker = layer('default-output-layer', explicit=False)
        keys('-k', 'Return')
        wait_for(lambda: picker.poll() is not None, 'Default-output layer did not activate')
        assert status()[output]['current']['path'].endswith('/0.png'), 'Default-output layer applied incorrectly'
    # Styled band: transparent outside/cutouts/gaps, slanted edges, rounded corners and borders.
    ctl('apply', LIBRARY / '6.png')
    wait_for(lambda: all(row['current']['path'].endswith('/6.png') and not row['pending'] for row in status().values()), 'Background did not reset')
    settings_file = ARTIFACTS / 'config/ballpaper/layer.toml'
    settings_file.parent.mkdir(parents=True, exist_ok=True)
    settings = dict(version=1, height_percent=60, position_percent=50, gap=18, angle=12,
                    corner_radius=24, border_width=3, border_color='#ffffff', directory=str(LIBRARY))
    write_data(settings_file, settings)
    if has_pointer:
        pointer(f'move {width // 2} {height // 2} {width} {height}')
    styled = start([str(BIN / 'ballpaper'), '--layer', '--output', output], env, 'styled-layer')
    def pixel(x, y, capture=None):
        capture = capture or screen()
        return tuple(capture[2][(int(y)*capture[0]+int(x))*3:(int(y)*capture[0]+int(x))*3+3])
    wait_for(lambda: pixel(width//2, height//2) == colors[0], 'Styled layer did not load saved library/settings')
    time.sleep(.4)
    capture = screen()
    assert pixel(width//2, 5, capture) == colors[6] and pixel(width//2, height-5, capture) == colors[6], 'Band outside was not transparent'
    top = height * .2
    def selected_left(y):
        return next(x for x in range(width) if pixel(x, y, capture) == colors[0])
    y1, y2 = int(height*.35), int(height*.65)
    import math
    assert abs((selected_left(y2)-selected_left(y1)) - math.tan(math.radians(12))*(y2-y1)) <= 3, 'Slice angle did not affect edges'
    assert any(pixel(x, height//2, capture) == (255,255,255) for x in range(width)), 'Slice borders missing'
    side = next(x for x in range(width//2, width) if pixel(x, height//2, capture) == colors[6])
    assert pixel(side+3, height//2, capture) == colors[6], 'Gap did not expose desktop'
    # Top-left of the central parallelogram is cut away by its corner radius.
    raw_left = selected_left(y1) - math.tan(math.radians(12))*(y1-top) - 3
    assert pixel(int(raw_left+2), int(top+1), capture) == colors[6], 'Rounded corner did not expose desktop'
    sp.run(['grim', '-o', output, str(ARTIFACTS / 'styled-layer.png')], env=env, check=True)
    if has_pointer:
        pointer(f'move {side+3} {height//2} {width} {height}'); pointer('click'); time.sleep(.2)
        assert styled.poll() is None, 'Clicking gap activated a wallpaper'
    keys('-k', 'Escape'); wait_for(lambda: styled.poll() is not None, 'Styled layer did not close')
    assert status()[output]['current']['path'].endswith('/6.png'), 'Styled browsing changed wallpaper'

    # Function keys must release the exclusive layer and hand keyboard focus to settings.
    original_settings = settings_file.read_text()
    appearance_file = ARTIFACTS / 'config/ballpaper/appearance.toml'
    for shortcut in ('F3', 'F2'):
        editor = start([str(BIN / 'ballpaper'), '--layer', '--directory', str(LIBRARY), '--output', output], env, 'handoff-' + shortcut)
        wait_for(lambda: pixel(width//2, height//2) == colors[0], 'Handoff layer did not appear')
        keys('-k', shortcut); time.sleep(.8)
        assert editor.poll() is None, 'Settings shortcut closed the process'
        if shortcut == 'F3':
            keys('-k', 'Home', '-M', 'ctrl', 's', '-m', 'ctrl')
            wait_for(lambda: appearance_file.exists() and read_data(appearance_file)['background_opacity'] == 0,
                     'F3 did not open Appearance and receive keyboard focus')
        else:
            keys('-k', 'Left', '-M', 'ctrl', 's', '-m', 'ctrl')
            wait_for(lambda: read_data(settings_file)['height_percent'] == 55,
                     'F2 did not open Selector settings and receive keyboard focus')
        assert status()[output]['current']['path'].endswith('/6.png'), 'Opening settings applied a wallpaper'
        keys('-k', 'Escape', '-k', 'Escape')
        wait_for(lambda: editor.poll() is not None, 'Settings handoff did not close cleanly')
        assert editor.returncode == 0
    settings_file.write_text(original_settings)
    editor = start([str(BIN / 'ballpaper'), '--appearance', '--directory', str(LIBRARY)], env, 'direct-appearance')
    time.sleep(.8); keys('-k', 'End', '-M', 'ctrl', 's', '-m', 'ctrl')
    wait_for(lambda: read_data(appearance_file)['background_opacity'] == 100, '--appearance opened the wrong page')
    keys('-k', 'Escape', '-k', 'Escape')
    wait_for(lambda: editor.poll() is not None, 'Direct Appearance launch did not close')

    # All controls are in the application, persist, and launch the independent layer.
    editor = start([str(BIN / 'ballpaper'), '--settings', '--directory', str(LIBRARY)], env, 'layer-settings-ui')
    time.sleep(.8)
    keys('-k', 'Left', *sum((['-k', 'Down', '-k', 'Right'] for _ in range(6)), []), '#123456', '-k', 'Return', '-M', 'ctrl', 's', '-m', 'ctrl')
    wait_for(lambda: read_data(settings_file)['border_color'] == '#123456', 'In-app settings did not save')
    saved = read_data(settings_file)
    assert [saved[k] for k in ('height_percent','position_percent','gap','angle','corner_radius','border_width')] == [55,55,20,14,28,4], saved
    sp.run(['grim', '-o', output, str(ARTIFACTS / 'layer-settings-ui.png')], env=env, check=True)
    if has_pointer:
        pointer(f'move {width//2} {height//2} {width} {height}')
    keys('-k', 'Return')
    wait_for(lambda: pixel(width//2, height//2) == colors[0], 'In-app preview did not launch the layer')
    keys('-k', 'Escape'); time.sleep(.3)
    assert editor.poll() is None, 'Closing layer closed settings application'
    keys('-k', 'Escape', '-k', 'Escape'); wait_for(lambda: editor.poll() is not None, 'Settings app did not close')
    print(json.dumps({'result': 'passed', 'output': output, 'artifacts': str(ARTIFACTS), 'checks': [
        'F2/F3 layer-to-settings handoff', 'direct Appearance launch', 'centred carousel', 'saved band/gaps/angle/corners/borders', 'in-app settings and preview', 'full-bleed pixels', 'no automatic rotation', 'arrow wrap', 'browse does not apply',
        'Enter applies and closes', 'only target output changed', 'Escape cancels',
        'hover/click and default output' if has_pointer else 'virtual pointer unavailable; manual pointer test needed']}, indent=2))
finally:
    for proc in reversed(processes):
        stop(proc)
    for log in logs:
        log.close()
    print('Artifacts:', ARTIFACTS)
