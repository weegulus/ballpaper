#!/usr/bin/env python3
"""Shared scheduling uses one selection and persisted timer across two displays."""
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
prefs = ARTIFACTS/'config/ballpaper'
state_path = ARTIFACTS/'state/ballpaper/state.json'
shared_context = '["schedule","all-outputs"]'
outputs = ['HEADLESS-1', 'HEADLESS-2']

def ctl(*args): return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))
def config(): return json.loads((prefs/'buckets.json').read_text())
def status(): return {row['name']: row for row in ctl('status')['outputs']}
def checkpoint(): return json.loads(state_path.read_text())['contexts'][shared_context]
def paths():
    rows = status()
    if len(rows) != 2 or any(row['pending'] or row['error'] or not row['current'] for row in rows.values()): return None
    return [rows[name]['current']['path'] for name in outputs]
def synchronized():
    current = paths()
    return current and current[0] == current[1] and current[0]
def configure(low, high, order='shuffle'):
    data = config()
    data['buckets']['all'].update(interval_seconds=low, interval_max_seconds=high, rotation_enabled=True, order=order)
    temporary = prefs/'buckets.new'
    temporary.write_text(json.dumps(data)); temporary.replace(prefs/'buckets.json')
def shot(name): sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/(name+'.png'))], env=env, check=True)

try:
    files = [LIBRARY/f'{i}.png' for i in range(3)]
    colours = [(210, 40, 30), (30, 190, 70), (35, 80, 210)]
    for path, colour in zip(files, colours): png(path, 96, 64, lambda x, y, c=colour: c)
    prefs.mkdir(parents=True)
    (prefs/'transitions.json').write_text(json.dumps(dict(effect='instant')))
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1280x800 pos 0 0\noutput HEADLESS-2 mode 800x600 pos 1280 0\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'No compositor')
    env['SWAYSOCK'] = str(next(RUNTIME.glob('sway-ipc.*.sock')))
    ctl('buckets', 'directory', LIBRARY)
    ctl('buckets', 'rotation', 'all', 60, 'name')
    daemon = start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: (RUNTIME/'ballpaper.sock').exists(), 'No service')
    wait_for(lambda: paths() is not None, 'Initial schedule did not settle')
    assert not config().get('same_wallpaper_on_outputs', False)

    def independent():
        ctl('apply', files[0], '--output', outputs[0]); ctl('apply', files[1], '--output', outputs[1])
        wait_for(lambda: paths() == list(map(str, files[:2])), 'Independent wallpapers did not settle')
        ctl('rotation', 'next')
        wait_for(lambda: paths() == list(map(str, files[1:])), 'Independent rotation stopped advancing separately')
    independent()
    sp.run(['swaymsg', 'focus output HEADLESS-1'], env=env, check=True, stdout=sp.DEVNULL)
    app = start([str(BIN/'ballpaper'), '--windowed', '--directory', str(LIBRARY)], env, 'app')
    time.sleep(.8)
    pointer = sp.Popen([str(BIN/'pointer-test-driver'), 'HEADLESS-1'], env=env, stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(pointer)
    assert pointer.stdout.readline().strip() == 'ready'
    def click(x, y):
        for command in (f'move {x} {y} 1280 800', 'click'):
            pointer.stdin.write(command+'\n'); pointer.stdin.flush()
            assert pointer.stdout.readline().strip() == 'ok'
        time.sleep(.15)
    click(75, 269); click(1200, 92)
    wait_for(lambda: config().get('same_wallpaper_on_outputs'), 'Schedule switch did not save')
    wait_for(synchronized, 'Enabling shared scheduling did not align the monitors')
    shot('shared-schedule-wide')
    configure(2, 3)
    wait_for(lambda: checkpoint().get('rotation_timer', {}).get('minimum') == 2, 'Shared random timer was not saved')
    changes = []
    previous = synchronized()
    deadline = time.monotonic()+12
    while time.monotonic() < deadline and len(changes) < 4:
        rows = status()
        if all(not row['pending'] and not row['error'] and row['current'] for row in rows.values()):
            current = [rows[name]['current']['path'] for name in outputs]
            assert current[0] == current[1], ('Shared schedule diverged', status())
            assignments = [rows[output]['current'] for output in outputs]
            assert assignments[0]['changed_at'] == assignments[1]['changed_at'], 'Outputs used different schedule clocks'
            if current[0] != previous:
                changes.append(current[0]); previous = current[0]
        time.sleep(.08)
    assert len(changes) >= 3 and len(set(changes[:3])) == 3, ('Shared shuffle repeated before exhausting the bucket', changes)

    configure(30, 40)
    wait_for(lambda: checkpoint().get('rotation_timer', {}).get('minimum') == 30, 'Long random range was not loaded')
    before = checkpoint()
    time.sleep(.5)
    assert checkpoint()['rotation_timer'] == before['rotation_timer'], 'Polling redrew shared timer'
    stop(daemon)
    daemon = start([str(BIN/'ballpaperd')], env, 'restarted-daemon')
    wait_for(synchronized, 'Restart did not restore matching wallpapers')
    time.sleep(.7)
    after = checkpoint()
    assert after['rotation_timer'] == before['rotation_timer'] and after['changed_at'] == before['changed_at'], 'Restart reset the shared schedule'

    # An all-display manual apply starts the next shared wait from that choice.
    ctl('apply', files[0]); wait_for(lambda: paths() == [str(files[0])]*2, 'Manual all-display apply failed')
    wait_for(lambda: checkpoint()['assignment']['path'] == str(files[0]), 'Manual all-display apply did not update shared history')
    ctl('apply', files[1], '--output', outputs[0])
    wait_for(lambda: paths() == [str(files[1]), str(files[0])], 'Explicit manual output selection was lost')
    time.sleep(.6)
    assert paths() == [str(files[1]), str(files[0])], 'Shared polling undid an explicit manual choice before the next cycle'
    ctl('rotation', 'next'); wait_for(synchronized, 'Next now did not use a shared selection')
    held = synchronized()
    ctl('rotation', 'pause', outputs[1]); ctl('rotation', 'next', outputs[0])
    wait_for(lambda: paths() and paths()[0] != held, 'Unpaused monitor did not advance')
    assert paths()[1] == held, 'Shared schedule ignored a paused display'
    ctl('rotation', 'resume', outputs[1]); wait_for(synchronized, 'Resumed monitor did not join the current selection')
    ctl('stop', outputs[1]); ctl('rotation', 'next', outputs[0])
    time.sleep(.5)
    assert status()[outputs[1]]['current'] is None, 'Shared schedule restarted a stopped display'
    ctl('rotation', 'resume', outputs[1]); wait_for(synchronized, 'Stopped display did not rejoin on resume')

    sp.run(['swaymsg', '[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'], env=env, check=True, stdout=sp.DEVNULL)
    time.sleep(.3); shot('shared-schedule-compact')
    sp.run(['swaymsg', '[app_id="ballpaper"] floating disable'], env=env, check=True, stdout=sp.DEVNULL)
    time.sleep(.3)
    click(1200, 92)
    wait_for(lambda: not config()['same_wallpaper_on_outputs'], 'Switch did not disable shared scheduling')
    ctl('buckets', 'rotation', 'all', 60, 'name')
    time.sleep(1.2)
    independent()
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS), checks=[
        'Schedule toggle and persistence', 'shared shuffle and random timer', 'restart retains shared clock',
        'manual all-display and explicit-output choices', 'pause/stop/resume', 'independent mode restored',
        'wide and compact layouts'], changes=changes)), flush=True)
except Exception:
    if 'WAYLAND_DISPLAY' in env: shot('failure')
    raise
finally:
    for proc in reversed(processes): stop(proc)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
