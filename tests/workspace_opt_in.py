#!/usr/bin/env python3
"""Workspace routing is opt-in, reversible, persistent, and independent of rotation."""
from settings_io import read_data, write_data
import json
import os
import socket
import subprocess as sp
import threading
import time
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, png, start, stop, wait_for, processes, logs

env = dict(os.environ, XDG_RUNTIME_DIR=str(RUNTIME), XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
           XDG_STATE_HOME=str(ARTIFACTS/'state'), XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
           BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'), UMBRIEL_SOCKET=str(RUNTIME/'umbriel.sock'),
           WLR_BACKENDS='headless', WLR_HEADLESS_OUTPUTS='1', WLR_RENDERER='gles2',
           LIBGL_ALWAYS_SOFTWARE='1', DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY', 'DISPLAY', 'SWAYSOCK', 'NIRI_SOCKET', 'HYPRLAND_INSTANCE_SIGNATURE', 'DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key, None)
prefs = ARTIFACTS/'config/ballpaper'
prefs.mkdir(parents=True)
red, blue, green = [LIBRARY/(name+'.png') for name in ('red', 'blue', 'green')]
for path, color in ((red, (220, 40, 30)), (blue, (30, 70, 220)), (green, (30, 210, 70))):
    png(path, 96, 64, lambda x, y, c=color: c)
selector = lambda name: json.dumps(['name', name], separators=(',', ':'))
bindings = {selector('A'): {'path': str(red)}, selector('B'): {'path': str(blue)}}
settings = prefs/'buckets.toml'
# Existing saved bindings do not silently turn the feature on after upgrading.
write_data(settings, dict(version=1, active_bucket='all', directory=str(LIBRARY),
    buckets={'all': dict(name='All wallpapers', members=[], interval_seconds=0, order='name')}, workspaces=bindings))
write_data(prefs/'transitions.toml', dict(effect='instant'))
active = 'A'
clients = []
server = socket.socket(socket.AF_UNIX)
server.bind(env['UMBRIEL_SOCKET']); server.listen()
def snapshot():
    return (json.dumps(dict(event='workspaces', data=[dict(id='ws-'+name, name=name, named=True,
        active=name == active, focused=name == active, output='HEADLESS-1', index=i+1, window_count=0)
        for i, name in enumerate(('A', 'B'))]))+'\n').encode()
def serve():
    while True:
        try:
            client, _ = server.accept(); clients.append(client); client.sendall(snapshot())
        except OSError: return
threading.Thread(target=serve, daemon=True).start()
def ctl(*args): return json.loads(sp.check_output([str(BIN/'ballpaperctl'), *map(str, args)], env=env))
def switch(name):
    global active
    active = name
    for client in clients[:]:
        try: client.sendall(snapshot())
        except OSError: clients.remove(client); client.close()
    wait_for(lambda: any(w['name'] == name and w['active'] for w in ctl('workspaces')['workspaces']), 'Workspace event not received')
    time.sleep(.4)
def row(): return ctl('status')['outputs'][0]
def current():
    state = row()
    return (state['current'] or {}).get('path') if state['pending'] is None else None
def config(): return read_data(settings)
def shot(name): sp.run(['grim', str(ARTIFACTS/(name+'.png'))], env=env, check=True)
try:
    conf = ARTIFACTS/'sway.conf'
    conf.write_text('output HEADLESS-1 mode 1000x800\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway', '-c', str(conf)], env, 'sway')
    env['WAYLAND_DISPLAY'] = wait_for(lambda: next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()), None), 'No compositor')
    daemon = start([str(BIN/'ballpaperd')], env, 'daemon')
    wait_for(lambda: ctl('workspaces')['connected'], 'No workspace subscription')
    assert not ctl('workspaces')['enabled']
    ctl('apply', green); wait_for(lambda: current() == str(green), 'Initial wallpaper not applied')
    switch('B'); assert current() == str(green), 'Disabled workspace restored its assigned wallpaper'
    switch('A'); assert current() == str(green)
    assert row()['current']['context'] == '["display","HEADLESS-1"]'

    app = start([str(BIN/'ballpaper'), '--windowed', '--directory', str(LIBRARY)], env, 'app')
    time.sleep(.7)
    pointer = sp.Popen([str(BIN/'pointer-test-driver'), 'HEADLESS-1'], env=env, stdin=sp.PIPE, stdout=sp.PIPE, text=True, start_new_session=True)
    processes.append(pointer); assert pointer.stdout.readline().strip() == 'ready'
    def click(x, y):
        for command in (f'move {x} {y} 1000 800', 'click'):
            pointer.stdin.write(command+'\n'); pointer.stdin.flush()
            assert pointer.stdout.readline().strip() == 'ok'
            time.sleep(.15)
    click(75, 233); shot('default-off')
    click(920, 90)
    wait_for(lambda: config().get('workspace_wallpapers_enabled') is True, 'Switch did not save enable')
    wait_for(lambda: current() == str(red), 'Enabling did not restore A')
    switch('B'); wait_for(lambda: current() == str(blue), 'Enabled workspace did not restore B')
    shot('enabled')
    click(920, 90)
    wait_for(lambda: not ctl('workspaces')['enabled'] and row()['current']['context'] == '["display","HEADLESS-1"]', 'Disable did not migrate to display scope')
    assert current() == str(blue), 'Disabling changed the visible wallpaper'
    switch('A'); assert current() == str(blue), 'Disabled switch restored A'
    ctl('apply', green); wait_for(lambda: current() == str(green), 'Shared manual choice failed')
    switch('B'); assert current() == str(green)
    assert config()['workspaces'] == bindings, 'Disable erased saved assignments'
    stop(app); stop(daemon)
    daemon = start([str(BIN/'ballpaperd')], env, 'restarted')
    wait_for(lambda: current() == str(green), 'Restart lost shared wallpaper')
    assert not ctl('workspaces')['enabled']
    switch('A'); assert current() == str(green)
    ctl('workspaces', 'enable'); wait_for(lambda: current() == str(red), 'Re-enable lost saved A')
    switch('B'); wait_for(lambda: current() == str(blue), 'Re-enable lost saved B')
    ctl('workspaces', 'disable'); wait_for(lambda: not ctl('workspaces')['enabled'], 'CLI disable failed')
    ctl('buckets', 'rotation', 'all', 1, 'name')
    seen = set()
    deadline = time.monotonic()+5
    while time.monotonic() < deadline:
        switch('A' if active == 'B' else 'B')
        path = current()
        if path: seen.add(path)
    assert len(seen) >= 2, 'Workspace changes stopped or reset shared rotation'
    assert config()['workspaces'] == bindings
    print(json.dumps(dict(result='passed', artifacts=str(ARTIFACTS), checks=[
        'default off with legacy saved assignments', 'UI enable/disable', 'retain visible wallpaper',
        'shared manual choices and restart persistence', 're-enable saved assignments',
        'shared rotation continues across workspace changes']), indent=2), flush=True)
except Exception:
    shot('failure'); raise
finally:
    for proc in reversed(processes): stop(proc)
    for log in logs: log.close()
    for client in clients: client.close()
    server.close()
    print('Artifacts:', ARTIFACTS, flush=True)
