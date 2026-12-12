#!/usr/bin/env python3
"""Run the keyring round-trip against a disposable Secret Service and private bus."""
import os, subprocess as sp, sys, tempfile, time
from pathlib import Path
if '--inside' not in sys.argv:
    root=Path(tempfile.mkdtemp(prefix='ballpaper-keyring-',dir='/tmp'))
    runtime=root/'runtime';runtime.mkdir(mode=0o700)
    env=dict(os.environ,HOME=str(root),XDG_RUNTIME_DIR=str(runtime),XDG_DATA_HOME=str(root/'data'),
             XDG_CONFIG_HOME=str(root/'config'),XDG_STATE_HOME=str(root/'state'),BALLPAPER_TEST_KEYRING='1')
    env.pop('DBUS_SESSION_BUS_ADDRESS',None);env.pop('GNOME_KEYRING_CONTROL',None)
    result=sp.run(['dbus-run-session','--',sys.executable,__file__,'--inside',sys.argv[1]],env=env)
    print('Disposable keyring:',root)
    sys.exit(result.returncode)
daemon=sp.Popen(['gnome-keyring-daemon','--foreground','--unlock','--components=secrets'],stdin=sp.PIPE,stdout=sp.DEVNULL,stderr=sp.DEVNULL)
try:
    daemon.stdin.write(b'isolated-test-password\n');daemon.stdin.close()
    for _ in range(100):
        result=sp.run(['gdbus','call','--session','--dest','org.freedesktop.DBus','--object-path','/org/freedesktop/DBus',
                       '--method','org.freedesktop.DBus.NameHasOwner','org.freedesktop.secrets'],capture_output=True,text=True)
        if 'true' in result.stdout:break
        if daemon.poll() is not None:raise RuntimeError('Disposable keyring failed to start')
        time.sleep(.1)
    else:raise RuntimeError('Disposable Secret Service did not appear')
    sp.run([sys.argv[-1],'--keyring'],check=True,timeout=60)
finally:
    daemon.terminate();daemon.wait(timeout=10)
