#!/usr/bin/env python3
"""Isolated Wayland smoke test. Run via nix develop --command python3 tests/integration.py.
Creates a headless Sway session and never connects Ballpaper to the user's compositor.
"""
import json
import math
import os
from pathlib import Path
import signal
import socket
import struct
import subprocess
import sys
import tempfile
import time
import zlib

ROOT = Path(__file__).resolve().parent.parent
BIN = Path(os.environ.get('BALLPAPER_TEST_BIN', ROOT / 'build'))
ARTIFACTS = Path(tempfile.mkdtemp(prefix='ballpaper-integration-', dir='/tmp'))
RUNTIME = ARTIFACTS / 'runtime'
RUNTIME.mkdir(mode=0o700)
LIBRARY = ARTIFACTS / 'library'
LIBRARY.mkdir()
processes = []
logs = []


def png(path, width, height, pixel):
    def chunk(kind, value):
        return struct.pack('!I', len(value)) + kind + value + struct.pack('!I', zlib.crc32(kind + value))
    rows = b''.join(b'\0' + bytes(v for x in range(width) for v in pixel(x, y)) for y in range(height))
    path.write_bytes(b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('!IIBBBBB', width, height, 8, 2, 0, 0, 0))
                    + chunk(b'IDAT', zlib.compress(rows)) + chunk(b'IEND', b''))


def start(args, env, name):
    log = open(ARTIFACTS / (name + '.log'), 'wb')
    logs.append(log)
    proc = subprocess.Popen(args, env=env, stdout=log, stderr=log, start_new_session=True)
    processes.append(proc)
    return proc


def wait_for(test, message, timeout=15):
    deadline = time.monotonic() + timeout
    while time.monotonic() < deadline:
        try:
            result = test()
            if result:
                return result
        except (OSError, subprocess.CalledProcessError, KeyError, ValueError):
            pass
        time.sleep(0.08)
    raise RuntimeError(message)


def stop(proc):
    try:
        os.killpg(proc.pid, signal.SIGTERM)
    except ProcessLookupError:
        return
    try:
        proc.wait(timeout=5)
    except subprocess.TimeoutExpired:
        pass
    try:
        os.killpg(proc.pid, signal.SIGKILL)
    except ProcessLookupError:
        pass
    proc.wait()


def main():
    env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_STATE_HOME=str(ARTIFACTS / 'state'), XDG_CONFIG_HOME=str(ARTIFACTS / 'config'), XDG_CACHE_HOME=str(ARTIFACTS / 'cache'),
               WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='2', WLR_RENDERER='pixman',
               LIBGL_ALWAYS_SOFTWARE='1', BALLPAPER_SOCKET=str(RUNTIME / 'ballpaper.sock'))
    env.pop('WAYLAND_DISPLAY', None)
    env.pop('UMBRIEL_SOCKET', None)
    env.pop('DISPLAY', None)
    env.pop('DBUS_SESSION_BUS_ADDRESS', None)
    env.pop('SWAYSOCK', None)
    if 'BALLPAPER_TEST_BIN' in os.environ:
        env.pop('BALLPAPER_LIBRARY_ASSETS_DIR', None)
    config = ARTIFACTS / 'sway.conf'
    config.write_text('output HEADLESS-1 mode 1440x1000 position 0 0\n'
                      'output HEADLESS-2 mode 1920x1080 scale 1.5 transform 90 position 1440 0\n'
                      'seat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    compositor = start(['sway', '-c', str(config)], env, 'sway')
    def compositor_socket():
        if compositor.poll() is not None:
            detail = (ARTIFACTS / 'sway.log').read_text(errors='replace')[-4000:]
            raise RuntimeError(f'Headless compositor exited ({compositor.returncode}):\n{detail}')
        return next((p for p in RUNTIME.glob('wayland-*') if p.is_socket()), None)
    wayland = wait_for(compositor_socket, 'Headless compositor did not start')
    env['WAYLAND_DISPLAY'] = wayland.name
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock')))

    def ctl(*args):
        return json.loads(subprocess.check_output([str(BIN / 'ballpaperctl'), *map(str, args)], env=env, stderr=subprocess.DEVNULL))

    def status():
        return {entry['name']: entry for entry in ctl('status')['outputs']}

    def settled(name, path):
        entry = status()[name]
        return not entry['pending'] and entry['current'] and entry['current']['path'] == str(path)

    def screen(name):
        raw = subprocess.check_output(['grim', '-o', name, '-t', 'ppm', '-'], env=env)
        magic, size, depth, pixels = raw.split(b'\n', 3)
        assert magic == b'P6' and depth == b'255'
        w, h = map(int, size.split())
        index = ((h // 2) * w + w // 2) * 3
        return tuple(pixels[index:index + 3])

    red, blue = LIBRARY / '01 Ember.png', LIBRARY / '02 Blue hour.png'
    png(red, 96, 64, lambda x, y: (230, 40, 50))
    png(blue, 96, 64, lambda x, y: (35, 95, 210))
    for i in range(3, 9):
        def landscape(x, y, phase=i):
            horizon = 220 + 80 * math.sin(x / 160 + phase)
            if y > horizon:
                return (25 + phase * 5, 55 + phase * 6, 65 + phase * 4)
            t = y / 420
            return (int(130 + 80 * t), int(80 + 90 * t), int(160 + 20 * t))
        png(LIBRARY / f'{i:02} Landscape study.png', 640, 420, landscape)
    daemon = start([str(BIN / 'ballpaperd')], env, 'daemon')
    wait_for(lambda: len(status()) == 2, 'Service did not discover both outputs')
    assert ctl('apply', red, '--output', 'HEADLESS-1')['queued']
    assert ctl('apply', blue, '--output', 'HEADLESS-2')['queued']
    wait_for(lambda: settled('HEADLESS-1', red) and settled('HEADLESS-2', blue), 'Images failed to apply')
    wait_for(lambda: screen('HEADLESS-1') == (230, 40, 50), 'First output did not render expected pixels')
    wait_for(lambda: screen('HEADLESS-2') == (35, 95, 210), 'Rotated/scaled output did not render expected pixels')
    time.sleep(0.4)
    def usage(proc):
        fields = Path(f'/proc/{proc.pid}/stat').read_text().split()
        return (int(fields[13]) + int(fields[14])) / os.sysconf('SC_CLK_TCK')
    cpu_before = usage(daemon); time.sleep(1)
    daemon_idle_cpu = round(usage(daemon) - cpu_before, 4)
    daemon_rss = int(Path(f'/proc/{daemon.pid}/statm').read_text().split()[1]) * os.sysconf('SC_PAGE_SIZE')
    broken = ARTIFACTS / 'broken.png'
    broken.write_bytes(b'invalid image')
    ctl('apply', broken, '--output', 'HEADLESS-1')
    wait_for(lambda: status()['HEADLESS-1']['error'], 'Corrupt image was not rejected')
    assert settled('HEADLESS-1', red), 'Failure discarded previous assignment'
    assert screen('HEADLESS-1') == (230, 40, 50), 'Failure discarded previous pixels'
    png(broken, 96, 64, lambda x, y: (230, 40, 50))
    ctl('apply', broken, '--output', 'HEADLESS-1')
    wait_for(lambda: settled('HEADLESS-1', broken), 'Fixed image could not be retried')
    for mode in ('contain', 'stretch', 'center', 'cover'):
        ctl('apply', red, '--output', 'HEADLESS-1', '--mode', mode)
        wait_for(lambda: status()['HEADLESS-1']['current']['mode'] == mode and not status()['HEADLESS-1']['pending'],
                 f'Fit mode {mode} did not complete')
    # Reconnect an output without changing the service or persistent assignment.
    subprocess.run(['swaymsg', 'output HEADLESS-2 disable'], env=env, check=True, stdout=subprocess.DEVNULL)
    wait_for(lambda: 'HEADLESS-2' not in status(), 'Disabled output remained live')
    subprocess.run(['swaymsg', 'output HEADLESS-2 enable'], env=env, check=True, stdout=subprocess.DEVNULL)
    wait_for(lambda: settled('HEADLESS-2', blue), 'Output assignment did not restore after reconnect')
    stop(daemon)
    daemon = start([str(BIN / 'ballpaperd')], env, 'daemon-restored')
    wait_for(lambda: settled('HEADLESS-1', red) and settled('HEADLESS-2', blue), 'Assignments did not survive daemon restart')

    # Local video uses a separately supervised C/libmpv helper, then returns to images.
    video = LIBRARY / '09 Motion study.mkv'
    subprocess.run(['ffmpeg', '-nostdin', '-v', 'error', '-f', 'lavfi', '-i', 'testsrc2=size=160x100:rate=8',
                    '-t', '3', '-c:v', 'ffv1', '-threads', '1', str(video)], env=env, check=True)
    ctl('apply', video, '--output', 'HEADLESS-1')
    wait_for(lambda: settled('HEADLESS-1', video), 'Video failed to start', timeout=25)
    before = screen('HEADLESS-1')
    wait_for(lambda: screen('HEADLESS-1') != before, 'Video frames did not advance')
    ctl('pause', 'HEADLESS-1')
    time.sleep(0.4)
    paused = screen('HEADLESS-1'); time.sleep(0.5)
    assert screen('HEADLESS-1') == paused, 'Paused video kept advancing'
    ctl('volume', '30', 'HEADLESS-1'); ctl('unmute', 'HEADLESS-1'); ctl('mute', 'HEADLESS-1')
    assert status()['HEADLESS-1']['current']['volume'] == 30
    ctl('resume', 'HEADLESS-1')
    wait_for(lambda: screen('HEADLESS-1') != paused, 'Video did not resume')
    badvideo = ARTIFACTS / 'broken.mp4'; badvideo.write_bytes(b'not video')
    ctl('apply', badvideo, '--output', 'HEADLESS-1')
    wait_for(lambda: bool(status()['HEADLESS-1']['error']), 'Broken video was not rejected', timeout=25)
    assert settled('HEADLESS-1', video), 'Broken video replaced valid assignment'
    ctl('pause', 'HEADLESS-1')
    children = [int(pid) for pid in Path(f'/proc/{daemon.pid}/task/{daemon.pid}/children').read_text().split()]
    assert children, 'No supervised video child found'
    os.kill(daemon.pid, signal.SIGKILL); daemon.wait()
    def child_exited(pid):
        try:
            return Path(f'/proc/{pid}/stat').read_text().split()[2] == 'Z'
        except FileNotFoundError:
            return True
    wait_for(lambda: all(child_exited(pid) for pid in children), 'Video helper survived its owner')
    daemon = start([str(BIN / 'ballpaperd')], env, 'daemon-video-restored')
    wait_for(lambda: settled('HEADLESS-1', video), 'Video assignment did not restore', timeout=25)
    assert status()['HEADLESS-1']['current']['paused'] and status()['HEADLESS-1']['current']['volume'] == 30
    time.sleep(0.3); paused = screen('HEADLESS-1'); time.sleep(0.4)
    assert screen('HEADLESS-1') == paused, 'Saved pause state was lost'
    ctl('resume', 'HEADLESS-1')
    wait_for(lambda: screen('HEADLESS-1') != paused, 'Restored video did not resume')
    ctl('apply', red, '--output', 'HEADLESS-1')
    wait_for(lambda: settled('HEADLESS-1', red), 'Image did not replace video')
    wait_for(lambda: screen('HEADLESS-1') == (230, 40, 50), 'Video helper obscures replacement image')

    # Hellwal generation, exact edited exports and light/dark isolation in private config.
    configdir = ARTIFACTS / 'config/hellwal/templates'; configdir.mkdir(parents=True)
    template = configdir / 'check.txt'; template.write_text('#%%color4.hex%%|%%wallpaper%%')
    rendered = ARTIFACTS / 'cache/hellwal/check.txt'
    assert ctl('colors', 'generate', red)['roles'] == 16
    assert not rendered.exists(), 'Palette preview exported templates'
    palette = ctl('colors', 'show'); original_light = palette['colors']['color4']['light']['color']
    assert palette['generator'] == 'hellwal'
    ctl('colors', 'set', 'color4', '#123456')
    palette = ctl('colors', 'show')
    assert palette['colors']['color4']['dark']['color'] == '#123456'
    assert palette['colors']['color4']['default']['color'] == '#123456'
    assert palette['colors']['color4']['light']['color'] == original_light
    ctl('colors', 'apply')
    assert rendered.read_text() == '#123456|' + str(red), 'Edited palette/source not exported exactly'
    ctl('colors', 'mode', 'light'); ctl('colors', 'apply')
    assert rendered.read_text() == original_light + '|' + str(red), 'Light palette was not applied independently'
    ctl('colors', 'mode', 'dark')

    # Smoke the actual UI, input, resize, and independent picker/service lifetimes.
    subprocess.run(['swaymsg', 'focus output HEADLESS-1'], env=env, check=True, stdout=subprocess.DEVNULL)
    picker = start([str(BIN / 'ballpaper'), '--directory', str(LIBRARY)], env, 'picker')
    def picker_window():
        tree = json.loads(subprocess.check_output(['swaymsg', '-t', 'get_tree'], env=env))
        def find(node):
            if node.get('app_id') == 'ballpaper':
                return node
            for child in node.get('nodes', []) + node.get('floating_nodes', []):
                if result := find(child):
                    return result
        return find(tree)
    wait_for(lambda: picker_window() and not picker_window()['fullscreen_mode'],
             'Picker did not start in a normal window')
    subprocess.run(['wtype', '-s', '200', '-k', 'F11', '-s', '200'], env=env, check=True)
    wait_for(lambda: picker_window()['fullscreen_mode'], 'F11 did not enter fullscreen')
    time.sleep(1)
    subprocess.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS / 'picker-slices.png')], env=env, check=True)
    subprocess.run(['wl-copy'], input=b'Blue', env=env, check=True)
    subprocess.run(['wtype', '-s', '200', '-M', 'ctrl', 'f', 'v', '-m', 'ctrl', '-s', '600',
                    '-k', 'Return', '-k', 'Return', '-s', '200'], env=env, check=True)
    wait_for(lambda: settled('HEADLESS-1', blue), 'Clipboard search did not select the blue image')
    subprocess.run(['wtype', '-s', '200', '-M', 'ctrl', 'f', '-m', 'ctrl', '-k', 'BackSpace', '-k', 'Return', '-s', '200'], env=env, check=True)
    subprocess.run(['wtype', '-s', '300', '-k', 'Right', '-s', '200', '-k', 'Return', '-s', '200'], env=env, check=True)
    wait_for(lambda: settled('HEADLESS-1', blue), 'Picker apply did not reach the background service')
    subprocess.run(['wtype', '-s', '200', '-k', '3', '-s', '200'], env=env, check=True)
    time.sleep(0.4)
    subprocess.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS / 'picker-grid.png')], env=env, check=True)
    subprocess.run(['wtype', '-s', '200', '-M', 'ctrl', 'f', '-m', 'ctrl', 'Landscape', '-s', '200'], env=env, check=True)
    time.sleep(0.3)
    subprocess.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS / 'picker-search.png')], env=env, check=True)
    subprocess.run(['wtype', '-s', '200', '-k', 'Escape', 'c', '-s', '200'], env=env, check=True)
    time.sleep(0.4)
    subprocess.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS / 'picker-colours.png')], env=env, check=True)
    subprocess.run(['wtype', '-s', '200', '-k', 'Return', '#654321', '-k', 'Return', '-M', 'ctrl', 's', '-m', 'ctrl', '-s', '200'], env=env, check=True)
    wait_for(lambda: ctl('colors', 'show')['colors']['color0']['dark']['color'] == '#654321',
             'Colour editor did not save its edited role')
    # Give the compositor time to bind the new virtual keyboard before its first key.
    subprocess.run(['wtype', '-s', '200', '-k', 'F11', '-s', '200'], env=env, check=True)
    wait_for(lambda: picker_window() and not picker_window()['fullscreen_mode'],
             'F11 did not leave fullscreen before resizing the colour editor')
    subprocess.run(['swaymsg', '[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px'], env=env,
                   check=True, stdout=subprocess.DEVNULL)
    wait_for(lambda: picker_window()['rect']['height'] == 540,
             'Compositor did not resize the colour editor')
    time.sleep(0.3)
    subprocess.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS / 'picker-compact-colours.png')], env=env, check=True)
    subprocess.run(['wtype', '-s', '200', '-k', 'Page_Up', '-k', 'Page_Up', '-k', 'Page_Up', '-k', 'Page_Down', '-k', 'Return', '#456789', '-k', 'Return',
                    '-M', 'ctrl', 's', '-m', 'ctrl', '-s', '200'], env=env, check=True)
    wait_for(lambda: ctl('colors', 'show')['colors']['color8']['dark']['color'] == '#456789',
             'Scrolled editor keyboard order differs from visible colour order')
    subprocess.run(['wtype', '-s', '200', '-k', 'Escape', '-s', '100', '-k', 'Escape', '-s', '100'], env=env, check=True)
    wait_for(lambda: picker.poll() is not None, 'Picker did not exit')
    assert picker.returncode == 0, 'Picker crashed on shutdown'
    assert daemon.poll() is None, 'Closing picker stopped service'
    wait_for(lambda: screen('HEADLESS-1') == (35, 95, 210), 'Wallpaper did not remain after picker closed')
    if '--online' in sys.argv:
        picker = start([str(BIN / 'ballpaper'), '--directory', str(LIBRARY)], env, 'picker-online')
        time.sleep(1)
        subprocess.run(['wtype', '-s', '300', 'w', '-k', 'Return', '-s', '200'], env=env, check=True)
        wait_for(lambda: len(list((ARTIFACTS / 'cache/ballpaper/wallhaven').glob('*.jpg'))) >= 5,
                 'Wallhaven thumbnails did not load', timeout=35)
        time.sleep(0.5)
        subprocess.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS / 'picker-wallhaven.png')], env=env, check=True)
        subprocess.run(['wtype', '-s', '200', '-k', 'Return', '-s', '200'], env=env, check=True)
        wait_for(lambda: '/Wallhaven/' in status()['HEADLESS-1']['current']['path'] and not status()['HEADLESS-1']['pending'],
                 'Wallhaven download did not apply', timeout=40)
        downloaded = Path(status()['HEADLESS-1']['current']['path'])
        assert downloaded.is_file() and Path(str(downloaded) + '.source.json').is_file()
        subprocess.run(['wtype', '-s', '200', '-k', 'Escape', '-s', '200'], env=env, check=True)
        wait_for(lambda: picker.poll() is not None, 'Online picker did not close')
    ctl('stop')
    assert not any(entry['running'] for entry in status().values())
    report = {'result': 'passed', 'artifacts': str(ARTIFACTS), 'online': '--online' in sys.argv,
              'image_daemon_idle_cpu_seconds_over_1s': daemon_idle_cpu, 'image_daemon_rss_bytes': daemon_rss, 'checks': [
        'two outputs', 'rotated fractional scale', 'pixel capture', 'corrupt-image rollback',
        'four fit modes', 'output reconnect', 'restart restore', 'picker keyboard apply',
        'grid and search', 'picker/service lifetime', 'stop', 'fixed-image retry',
        'video frames', 'pause/resume/mute/volume', 'failed-video rollback', 'video-to-image replacement',
        'Hellwal 16 colours', 'edited template output', 'light/dark isolation', 'clipboard paste', 'compact colour editor',
        'helper parent-death cleanup', 'video settings restore']}
    (ARTIFACTS / 'result.json').write_text(json.dumps(report, indent=2))
    print(json.dumps(report, indent=2))


if __name__ == '__main__':
    try:
        main()
    finally:
        for process in reversed(processes):
            stop(process)
        for log in logs:
            log.close()
        print('Artifacts:', ARTIFACTS)
