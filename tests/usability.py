#!/usr/bin/env python3
"""Exercise the shared navigation and scroll hit-testing in private Sway."""
from settings_io import read_data, write_data
import json
import os
import subprocess as sp
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_STATE_HOME=str(ARTIFACTS/'state'),
           XDG_CONFIG_HOME=str(ARTIFACTS/'config'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='gles2',
           LIBGL_ALWAYS_SOFTWARE='1', BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'))
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'NIRI_SOCKET', 'UMBRIEL_SOCKET', 'HYPRLAND_INSTANCE_SIGNATURE'):
    env.pop(key, None)


def keys(*args):
    sp.run(['wtype', '-s', '100', *args, '-s', '80'], env=env, check=True)


def pointer(command):
    driver.stdin.write(command+'\n'); driver.stdin.flush()
    assert driver.stdout.readline().strip() == 'ok'
    time.sleep(.12)


def move(x, y):
    pointer(f'move {x} {y} 720 540')


def click(x, y):
    move(x, y); pointer('click')


def shot(name):
    time.sleep(.2)
    sp.run(['grim', '-o', 'HEADLESS-1', str(ARTIFACTS/(name+'.png'))], env=env, check=True)


def save():
    keys('-M', 'ctrl', 's', '-m', 'ctrl')
    return read_data(ARTIFACTS/'config/ballpaper/layer.toml')


try:
    for i in range(12):
        png(LIBRARY/f'{i:02d}-landscape.png', 320, 180,
            lambda x, y, i=i: ((30+i*17+x//5)%256, (70+y//2)%256, (140+i*5)%256))
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 720x540\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'Sway failed')
    env['SWAYSOCK'] = str(wait_for(lambda: next(RUNTIME.glob('sway-ipc.*.sock'), None), 'Sway IPC failed'))
    app = start([str(BIN/'ballpaper'), '--settings', '--directory', str(LIBRARY)], env, 'app')
    time.sleep(.7)
    driver = sp.Popen([str(ROOT/'build/pointer-test-driver'), 'HEADLESS-1'], env=env,
                      stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(driver); assert driver.stdout.readline().strip() == 'ready'
    keys('-k', '1'); click(620, 145)
    before = save(); shot('compact-layer-top')
    # Wheel to the bottom, edit a formerly paginated control, then save via fixed footer.
    move(450, 330); pointer('wheel 100'); shot('compact-layer-bottom')
    click(500, 368); click(460, 500)
    state = save()
    assert state['layouts']['slices']['fullscreen_hold_ms'] != before['layouts']['slices']['fullscreen_hold_ms']
    # The old row beneath the fixed header is clipped and must not intercept this click.
    click(675, 170)
    assert save() == state, 'Clipped row received a click above its viewport'
    # Drag the scrollbar to the beginning and edit the first row.
    move(708, 400); pointer('down'); move(708, 175); pointer('up')
    shot('compact-layer-dragged')
    click(466, 260)
    assert save()['height_percent'] != before['height_percent'], 'Scrollbar drag or scrolled hit geometry failed'
    # The same sidebar reaches each screen at the minimum supported size.
    click(75, 445); shot('compact-appearance-top')
    move(450, 330); pointer('smooth 120'); shot('compact-appearance-bottom')
    # Frosting moves with its content; Save remains at the same screen position.
    click(477, 251); click(620, 500)
    appearance = read_data(ARTIFACTS/'config/ballpaper/appearance.toml')
    assert appearance['frosting']==55, 'Scrolled appearance control was not clickable'
    click(75, 410); click(580, 250); shot('compact-effects')
    click(400, 166); shot('compact-effect-list-top')
    move(450, 330); pointer('wheel 100'); shot('compact-effect-list-bottom')
    click(580, 250)  # Last effect in the scrollable catalogue.
    click(620, 500)
    effects = read_data(ARTIFACTS/'config/ballpaper/transitions.toml')
    assert effects['effect'] == 'workspace-wipe', effects
    click(590, 98); shot('compact-window-reveal')
    click(75, 125); keys('-k', '3'); shot('compact-library')
    # Folder editing is reachable even when invoked from another page.
    click(75, 445); keys('-M', 'ctrl', 'l', '-m', 'ctrl'); shot('compact-folder-editor')
    keys(str(LIBRARY)); click(650, 98)
    click(75, 338); time.sleep(1.5); shot('compact-colours-top')
    move(450, 330); pointer('wheel 100'); shot('compact-colours-bottom')
    click(300, 302); shot('compact-colour-editor')
    click(75, 125); keys('-M', 'ctrl', 'f', '-m', 'ctrl', 'landscape', '-k', 'Return')
    shot('compact-library-return')
    click(75, 338); click(425, 98); shot('compact-theme-targets')
    click(75, 494); shot('compact-about')
    assert app.poll() is None, 'Navigation crashed the app'
    # Repeat representative pages at a larger size to verify resizing/clamping.
    sp.run(['swaymsg', 'output HEADLESS-1 mode 1160x760'], env=env, check=True, stdout=sp.DEVNULL)
    keys('-k', 'F2'); shot('wide-layer')
    keys('-k', 'F3'); shot('wide-appearance')
    keys('-k', 'F4'); time.sleep(1); shot('wide-effects')
    keys('-k', 'Escape'); shot('wide-library')
    keys('-k', 'Escape'); wait_for(lambda: app.poll() is not None, 'App did not close')
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS))), flush=True)
finally:
    for process in reversed(processes): stop(process)
    for log in logs: log.close()
    print('Artifacts:', ARTIFACTS, flush=True)
