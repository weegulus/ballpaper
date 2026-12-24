#!/usr/bin/env python3
"""Explicit consumer setup and one-time permission UI in private Sway."""
import json
import os
from pathlib import Path
import shlex
import shutil
import subprocess as sp
import time
import sys
from integration import ARTIFACTS, RUNTIME, LIBRARY, BIN, ROOT, png, start, start_keyboard, stop, wait_for, processes, logs
from settings_io import read_data, write_data

env=dict(os.environ,XDG_RUNTIME_DIR=str(RUNTIME),XDG_CONFIG_HOME=str(ARTIFACTS/'config'),
         XDG_STATE_HOME=str(ARTIFACTS/"state ' $ test"),XDG_CACHE_HOME=str(ARTIFACTS/'cache'),
         WLR_BACKENDS='headless',WLR_HEADLESS_OUTPUTS='1',WLR_RENDERER='pixman',LIBGL_ALWAYS_SOFTWARE='1',
         BALLPAPER_SOCKET=str(RUNTIME/'ballpaper.sock'),DBUS_SYSTEM_BUS_ADDRESS='unix:path=/nonexistent')
for key in ('WAYLAND_DISPLAY','DISPLAY','SWAYSOCK','UMBRIEL_SOCKET','NIRI_SOCKET','HYPRLAND_INSTANCE_SIGNATURE','DBUS_SESSION_BUS_ADDRESS'):
    env.pop(key,None)
if (Path('/var/lib/ballpaper')/('user-'+str(os.getuid()))).exists():
    sys.exit('Refusing to exercise publication after live setup; use isolated unit tests.')
helpers=ARTIFACTS/'helpers';helpers.mkdir()
marker=ARTIFACTS/'authentication-started'
for name in ('sudo','pkexec','noctalia'):
    fake=helpers/name
    fake.write_text('#!'+shutil.which('sh')+'\necho unexpected > '+shlex.quote(str(marker))+'\nexit 1\n')
    fake.chmod(0o700)
env['PATH']=str(helpers)+':'+str(BIN)+':'+env['PATH']
def keys(*args):sp.run(['wtype','-s','150',*args,'-s','150'],env=env,check=True)
def ctl(*args):return json.loads(sp.check_output([str(BIN/'ballpaperctl'),*args],env=env))
def shot(name):sp.run(['grim',str(ARTIFACTS/(name+'.png'))],env=env,check=True)
portal=accounts=None
helper=(BIN/'ballpaper-greeter-publish').resolve()
trusted_helper=all(p.stat().st_uid==0 for p in (helper,*helper.parents))
try:
    config=ARTIFACTS/'sway.conf'
    config.write_text('output HEADLESS-1 mode 1280x900\nseat seat0 fallback true\nfocus_follows_mouse no\ndefault_border none\n')
    start(['sway','-c',str(config)],env,'sway')
    env['WAYLAND_DISPLAY']=wait_for(lambda:next((p.name for p in RUNTIME.glob('wayland-*') if p.is_socket()),None),'No compositor')
    env['SWAYSOCK']=str(next(RUNTIME.glob('sway-ipc.*.sock')));start_keyboard(env)
    image=LIBRARY/'login image.png';png(image,120,80,lambda x,y:(40,110,170))
    portal=sp.Popen([str(BIN/'file-chooser-test'),'--serve',str(image)],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    env['DBUS_SESSION_BUS_ADDRESS']=portal.stdout.readline().strip()
    assert env['DBUS_SESSION_BUS_ADDRESS'].startswith('unix:')
    app=start([str(BIN/'ballpaper'),'--windowed','--directory',str(LIBRARY)],env,'picker')
    wait_for(lambda:'"ballpaper"' in sp.check_output(['swaymsg','-t','get_tree','-r'],env=env,text=True),'Picker did not open')
    time.sleep(1)
    sp.run(['swaymsg','[app_id="ballpaper"] floating enable, resize set width 720 px height 540 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    pointer=sp.Popen([str(ROOT/'build/pointer-test-driver'),'HEADLESS-1'],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True,start_new_session=True)
    processes.append(pointer);assert pointer.stdout.readline().strip()=='ready'
    def point(command):
        pointer.stdin.write(command+'\n');pointer.stdin.flush();assert pointer.stdout.readline().strip()=='ok';time.sleep(.15)
    def click(x,y):point(f'move {x} {y} 1280 900');point('click')
    def clipboard():
        result=sp.run(['wl-paste','--no-newline'],env=env,text=True,capture_output=True,timeout=3)
        return result.stdout if result.returncode==0 else ''
    def choose(index):keys('-k','Home',*sum((['-k','Down'] for _ in range(index)),[]),'-k','Return')
    click(70,304);shot('lock-exports-disabled')
    click(70,160);click(552,99);shot('setup-choose-locker')
    assert ctl('backgrounds','status')['lockscreen']['consumer']==''
    click(450,212);choose(3) # Explicit Noctalia selection.
    assert ctl('backgrounds','status')['lockscreen']['consumer']=='noctalia'
    assert not ctl('backgrounds','status')['lockscreen']['enabled']
    click(450,428)
    guide=wait_for(lambda:clipboard() if 'noctalia msg config-set' in clipboard() else None,'No copied Noctalia instructions')
    assert 'lockscreen.wallpaper' in guide and 'blurred_desktop false' in guide and 'refresh-command' in guide
    assert not marker.exists(), 'Selecting or copying instructions changed the external consumer'
    failed=sp.run([str(BIN/'ballpaperctl'),'backgrounds','enable','lockscreen'],env=env,capture_output=True,text=True)
    assert failed.returncode and 'setup commands' in failed.stderr
    shot('setup-noctalia-locker')
    click(580,153);shot('setup-choose-greeter')
    assert ctl('backgrounds','status')['greeter']['consumer']==''
    click(450,212);choose(1) # ReGreet, not a distribution or Noctalia default.
    assert ctl('backgrounds','status')['greeter']['consumer']=='regreet'
    click(450,428)
    wait_for(lambda:'[background]' in clipboard(),'ReGreet configuration was not copied')
    assert '/user-'+str(os.getuid())+'/greeter.png' in clipboard()
    ctl('backgrounds','enable','greeter') # Simulate explicit user confirmation of their configuration.
    click(70,125)
    keys('-k','Menu','-k','End','-k','Return','-k','Home','-k','Down','-k','Return')
    state=Path(env['XDG_STATE_HOME'])/'ballpaper/backgrounds'
    shot('confirm-login-image')
    keys('-k','Return')
    assert not (state/'greeter.png').exists(), 'Menu/Enter published a login image without explicit confirmation'
    keys('-k','Escape')
    assert not (state/'greeter.png').exists(), 'Cancelling changed the login image'
    click(70,304);shot('login-compact')
    click(470,249);shot('login-library')
    assert not (state/'greeter.png').exists(), 'Opening the Library chose a file'
    keys('-k','Return','-k','Return');shot('confirm-library-login')
    assert not (state/'greeter.png').exists(), 'Enter accepted a public Library image'
    keys('-k','Escape')
    assert not (state/'greeter.png').exists(), 'Cancelling a Library login choice exported an image'
    click(600,490) # Set login image, still inside the Library.
    click(490,313)
    wait_for(lambda:(state/'greeter.png').exists(),'No prepared image')
    greeter_original=(state/'greeter.png').read_bytes()
    time.sleep(.5)
    if trusted_helper:
        shot('one-time-permission-command')
        click(450,298)
        command=wait_for(lambda:clipboard() if clipboard().startswith('sudo -- ') else None,'No copied setup command')
        args=shlex.split(command)
        assert args[:2]==['sudo','--'] and Path(args[2]).name=='ballpaper-greeter-publish' and args[3:]==['--setup']
    else:
        # Developer builds and user namespaces cannot supply a trusted system
        # helper. Image preparation still works, but setup must reject that helper.
        shot('uninstalled-helper-rejected')
        result=sp.run([str(BIN/'ballpaperctl'),'backgrounds','set','greeter',str(image)],env=env,text=True,capture_output=True)
        assert result.returncode and 'Install Ballpaper' in result.stderr, result.stderr
    assert not marker.exists(), 'UI launched authentication'
    click(70,160);click(552,99);click(580,153)
    assert ctl('backgrounds','status')['greeter']['consumer']=='regreet'
    click(450,212);choose(3)
    assert not ctl('backgrounds','status')['greeter']['enabled']
    click(450,428)
    wait_for(lambda:'/var/lib/noctalia-greeter/greeter.toml' in clipboard(),'Noctalia Greeter file instructions missing')
    assert 'services.displayManager' not in clipboard(), 'NixOS was assumed'
    shot('setup-noctalia-greeter-file')
    click(450,264);choose(1);click(450,428)
    wait_for(lambda:'services.displayManager' in clipboard(),'Explicit NixOS instructions missing')
    shot('setup-noctalia-greeter-nixos')
    # Finish lock setup without the hidden context-menu step. The file chooser
    # returns a real image through a private portal, never the desktop's portal.
    sp.run(['swaymsg','[app_id="ballpaper"] resize set width 1000 px height 900 px, move position 0 px 0 px'],env=env,check=True,stdout=sp.DEVNULL)
    time.sleep(.5) # Wait for the new tab positions before clicking Lock screen.
    click(340,153)
    click(450,212);choose(4) # Other locker: no external process to refresh.
    click(450,652)
    assert ctl('backgrounds','status')['lockscreen']['enabled']
    assert not (state/'lockscreen.png').exists(), 'Enabling unexpectedly selected an image'
    shot('setup-needs-image')
    keys('-k','Page_Down')
    click(450,694);shot('setup-library')
    assert not (state/'lockscreen.png').exists(), 'Setup opened the file picker by default'
    keys('-k','Escape')
    click(923,163);keys('-k','Page_Down')
    click(890,694) # Explicit file chooser fallback.
    wait_for(lambda:(state/'lockscreen.png').exists(),'Setup chooser did not export the selected image')
    original=(state/'lockscreen.png').read_bytes()
    assert original==image.read_bytes(), 'Unadjusted PNG was re-encoded'
    shot('setup-image-selected')
    click(450,472)
    assert not ctl('backgrounds','status')['lockscreen']['enabled'], 'Disable did not stop updates'
    failed=sp.run([str(BIN/'ballpaperctl'),'backgrounds','set','lockscreen',str(image)],env=env,capture_output=True)
    assert failed.returncode and (state/'lockscreen.png').read_bytes()==original, 'Disabled target accepted an update or lost its image'
    shot('setup-updates-disabled')
    # The sidebar reaches screen scheduling directly. Save an always-on rule,
    # then explicitly allow it to update only the preconfigured lock screen.
    ctl('backgrounds','enable','lockscreen')
    second=LIBRARY/'second.png';png(second,120,80,lambda x,y:(200,100,20))
    ctl('buckets','create','Night')
    ctl('buckets','add','Night',str(image),str(second))
    ctl('buckets','rotation','Night','1','manual')
    accounts=sp.Popen([str(ROOT/'build/greeter-accounts-fixture')],env=env,stdin=sp.PIPE,stdout=sp.PIPE,text=True)
    env['DBUS_SYSTEM_BUS_ADDRESS']=accounts.stdout.readline().strip()
    assert env['DBUS_SYSTEM_BUS_ADDRESS'].startswith('unix:')
    daemon=start([str(BIN/'ballpaperd')],env,'daemon')
    wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No service')
    click(70,304);shot('screen-schedules')
    lock=state/'lockscreen.png'
    click(310,483);choose(1)
    assert ctl('buckets','list')['buckets']['bucket-1']['reserved_for']=='lockscreen'
    click(905,436);shot('lock-rule')
    click(905,99)
    rule=ctl('schedule','list')['rules'][0]
    assert rule['target']=='lockscreen' and rule['cadence']=='unlock' and rule['bucket']=='bucket-1',rule
    assert not ctl('backgrounds','status')['lockscreen']['automatic']
    click(866,655)
    def live():return ctl('status')['backgrounds']['lockscreen']
    wait_for(lambda:live()['schedule_rule']==rule['id'] and not live()['pending'],'No active rule')
    assert not live()['error'],live()
    before=lock.stat().st_mtime_ns
    time.sleep(2.2)
    assert lock.stat().st_mtime_ns==before, 'Desktop timer leaked into the lock screen'
    assert not ctl('status')['outputs'][0]['schedule_rule'], 'Screen rule leaked to the desktop'
    shot('lock-active')
    click(900,729)
    wait_for(lambda:lock.read_bytes()!=original,'Next image failed')
    wait_for(lambda:not live()['pending'],'Screen job did not finish')
    wait_for(lambda:live()['lock_hint_available'],'No logind lock hint')
    accounts.stdin.write('lock\n');accounts.stdin.flush()
    time.sleep(2.4)
    assert lock.read_bytes()!=original, 'Image changed while locked'
    accounts.stdin.write('unlock\n');accounts.stdin.flush()
    wait_for(lambda:lock.read_bytes()==original,'Unlock did not prepare the next image')
    click(927,655)
    assert not ctl('backgrounds','status')['lockscreen']['automatic']
    # Choose one image from the reserved collection without touching the desktop.
    wait_for(lambda:not live()['schedule_rule'],'Automatic updates stayed on')
    desktop=ctl('status')['outputs'][0].get('current')
    click(620,250);click(405,139);choose(1)
    shot('lock-library-bucket')
    click(824,97);shot('lock-library-favourites')
    click(824,97)
    keys('-M','ctrl','f','-m','ctrl','second','-k','Return')
    shot('lock-library-search')
    click(600,310) # The gallery click must not apply the image to the desktop.
    wait_for(lambda:lock.read_bytes()!=original,'Selecting a Library image did not change the lock screen')
    assert ctl('buckets','list')['active_bucket']=='all'
    assert not (ARTIFACTS/'config/ballpaper/library-view.toml').exists()
    assert ctl('status')['outputs'][0].get('current')==desktop
    shot('lock-library-return')
    click(795,98);shot('login-rules')
    click(310,539);choose(0)
    keys('Public','-k','Return')
    assert ctl('buckets','list')['buckets']['bucket-2']['reserved_for']=='greeter'
    click(70,304);click(905,492);shot('login-rule')
    click(905,99);keys('-k','Return')
    assert len(ctl('schedule','list')['rules'])==1, 'Enter accepted public rule'
    keys('-k','Escape')
    click(905,99);click(635,483)
    login=ctl('schedule','list')['rules'][1]
    assert login['target']=='greeter' and login['cadence']=='session',login
    # Selecting a single file for a rule edits only the unsaved draft.
    click(910,625);click(370,404);click(809,405)
    keys('-M','ctrl','f','-m','ctrl','second','-k','Return','-k','Return')
    shot('login-library-rule')
    assert ctl('schedule','list')['rules'][1]==login
    click(905,99);click(635,483)
    assert ctl('schedule','list')['rules'][1]['path']==str(second)
    assert (state/'greeter.png').read_bytes()==greeter_original
    assert ctl('status')['outputs'][0].get('current')==desktop
    assert not ctl('backgrounds','status')['greeter']['automatic']
    # Apply desktop wallpapers only after the screen-only checks above.
    click(70,304);click(350,99)
    assert lock.read_bytes()!=original
    hooks=ARTIFACTS/'config/ballpaper/hooks.toml'
    click(866,323);shot('lock-follow-desktop')
    assert hooks.read_bytes()==b'''version = 1

[[hooks]]
event = "wallpaper"
argv = ["ballpaperctl", "backgrounds", "set", "lockscreen", "{path}"]'''
    assert not ctl('backgrounds','status')['lockscreen']['automatic']
    def preview_matches(colour):
        time.sleep(.1)
        pixels=sp.check_output(['grim','-g','330,200 1x1','-t','ppm','-'],env=env)
        return all(abs(a-b)<10 for a,b in zip(pixels[-3:],colour))
    ctl('apply',image)
    wait_for(lambda:lock.read_bytes()==original,'Wallpaper path with spaces did not reach the lock screen')
    wait_for(lambda:preview_matches((40,110,170)),'Current image did not show the first wallpaper')
    # With shared scheduling but no active timer, only a real choice after
    # startup should fire the hook. Restoring the old image must stay silent.
    stop(daemon)
    (RUNTIME/'ballpaper.sock').unlink(missing_ok=True)
    buckets=ARTIFACTS/'config/ballpaper/buckets.toml'
    write_data(buckets,dict(read_data(buckets),same_wallpaper_on_outputs=True))
    stamp=lock.stat().st_mtime_ns
    daemon=start([str(BIN/'ballpaperd')],env,'restored-daemon')
    wait_for(lambda:(RUNTIME/'ballpaper.sock').exists(),'No restarted service')
    wait_for(lambda:ctl('status')['outputs'][0].get('current'),'Desktop did not restore')
    wait_for(lambda:not ctl('status')['hooks']['running'],'Restore hook did not finish')
    assert lock.stat().st_mtime_ns==stamp, 'Restoring the desktop triggered a wallpaper hook'
    ctl('apply',second)
    wait_for(lambda:lock.read_bytes()!=original,'Desktop wallpaper did not update the lock screen')
    started=time.monotonic()
    wait_for(lambda:preview_matches((200,100,20)),'Current image did not refresh after restart')
    print('Lock preview refresh after export (ms):',round((time.monotonic()-started)*1000))
    # The first image now has saved edits, so the hook must render it instead of copying it.
    edits=ARTIFACTS/'edits.toml'
    write_data(edits,dict(effects=[dict(kind='invert',amount=100)]))
    ctl('image','effects',str(image),str(edits))
    ctl('apply',image)
    wait_for(lambda:preview_matches((215,145,85)),'Lock preview ignored saved effects')
    assert lock.read_bytes()!=original and image.read_bytes()==original
    click(927,323)
    assert not hooks.exists()
    assert not marker.exists() and app.poll() is None
    print(json.dumps({'result':'passed','checks':['explicit locker and greeter selection','Noctalia lock setup commands','configuration confirmation gate','one-time permission command' if trusted_helper else 'uninstalled helper rejected','native and explicit NixOS guides','login image confirmation and cancellation','Library and explicit file chooser','screen rule draft selection','lock screen wallpaper hook','desktop isolation','disable preserves image and rejects updates','reserved screen bucket','independent screen rule and next image','no automatic configuration or authentication'], 'artifacts':str(ARTIFACTS)}))

finally:
    for proc in reversed(processes):stop(proc)
    if accounts:accounts.communicate('\n',timeout=5)
    if portal:portal.communicate('\n',timeout=5)
    for log in logs:log.close()
    print('Artifacts:',ARTIFACTS,flush=True)
