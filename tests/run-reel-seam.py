"""Six flows through a running reel, for what the unit tests cannot see: that its rules reach the window, the
user's files and the programs it starts.

Each flow drives a test instance of its own (src/test_input.h, tests/reel_seam.py) with its own data and a
harmless launch probe, so all six run at the same time, beside the installed reel. Nothing moves the pointer,
sends input or takes the foreground. docs/testing.md lists what only real input can show.

    uv run --python 3.14 python tests\\run-reel-seam.py [hold tap menu apps update tray] [--exe build\\Release\\CopilotReel.exe]
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import http.server
import json
import math
from pathlib import Path
import re
import stat
import sys
import threading
import time
import traceback
import uuid

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))
import reel_seam as seam  # noqa: E402

APPS = ['Probe 0', 'Probe 1', 'Probe 2']
PLUS = 'Apps and settings'
HUB = ['Language', 'Appearance', 'Reel size', 'Tray icon', 'Manage apps', 'Add app', 'About']
HUB_ZH = ['语言', '外观', '轮盘大小', '托盘图标', '管理应用', '添加应用', '关于']
HUB_JA = ['言語', '外観', 'リールの大きさ', 'トレイ アイコン', 'アプリの管理', 'アプリを追加', 'バージョン情報']
LANGUAGES = (('zh-CN', HUB_ZH), ('ja-JP', HUB_JA), ('en-US', HUB))
# The moment after opening in which nothing closes a menu (MenuDismissal in src/core.h), and a little more.
SETTLED = max(.7, seam.user32.GetDoubleClickTime() / 1000) + .3


class Flow(seam.Reel):
    """A test instance with three probe apps, and the questions every flow asks it."""

    def __init__(self, name):
        super().__init__(EXE, DATA / name, f'flow-{name}-{SESSION}', pointer=ANCHOR)
        self.preferences = self.data / 'preferences.ini'
        # The arguments keep every probe on the launch path: only targets without them can match a running window.
        seam.write_apps(self.data / 'apps.ini', [(app, PROBE, f'--radial-probe={i}') for i, app in enumerate(APPS)])

    def open(self, command=seam.PREVIEW, at=None):
        at = at or ANCHOR
        self.pointer(at)
        assert self.send_command(command, at), 'The reel refused to open.'
        seam.wait(self.visible, 'the reel')
        return self.diagnostics()

    def on(self, page, names=None):
        """The open page, with exactly these tiles."""
        state = self.diagnostics()
        assert state.flag('gestureActive') and state.page == page and names in (None, state.names), (page, names, state.names)
        return state

    def launched(self, *names):
        """Exactly these launches so far, in this order."""
        self.sync()
        seam.wait(lambda: self.launches() >= len(names), f'the launch of {names[-1:]}')
        time.sleep(.15)
        assert self.launched_targets() == list(names) and self.launches() == len(names), (names, self.launched_targets(), self.launches())

    def closes(self, reason, do):
        offset = len(self.read_log())
        do()
        self.hidden()
        self.sync()
        assert f'Dismissed: {reason}' in self.read_log()[offset:], self.read_log()[offset:]


def hold(reel):
    """Hold, point, release: the chosen app opens once, wherever the reel had to open."""
    reel.visual = 'dpi=144'
    reel.start()
    painted = reel.diagnostics().surface_draws
    state = reel.open(seam.HOLD_START)
    x, y = reel.center()
    assert state.flag('held') and state.selected == -1 and abs(x - ANCHOR[0]) <= .5 and abs(y - ANCHOR[1]) <= .5, state.text
    assert painted and state.surface_draws == painted, 'Everything is painted while the reel is still hidden.'
    reel.pointer(reel.sector_of('Probe 1'))
    for _ in range(2):  # the second release is a duplicate
        assert reel.send_command(seam.HOLD_STOP)
    reel.hidden()
    reel.launched('Probe 1')
    # App activation starts the reel without the session's variables; what it starts must still see them.
    if seam.session_name():
        assert reel.launch_environment()[-1] == 'SESSIONNAME=' + seam.session_name(), reel.launch_environment()

    reel.pointer(ANCHOR)
    reel.copilot(seam.FAST_HOLD_START)
    seam.wait(reel.visible, 'the reel by the fast path')
    reel.copilot(seam.FAST_HOLD_STOP)
    reel.hidden()
    reel.launched('Probe 1')  # released without pointing anywhere

    # At the bottom edge the reel moves up as far as it must and leaves the pointer outside; once that moves, it selects.
    bottom = seam.primary_work_area()[3]
    edge = (ANCHOR[0], bottom - 3)
    state = reel.open(seam.HOLD_START, edge)
    assert reel.rect()[3] == bottom and state.selected == -1, (reel.rect(), state.selected)
    reel.pointer((edge[0], edge[1] - round(10 * reel.scale())))
    assert reel.diagnostics().selected == APPS.index('Probe 2')
    reel.key(seam.VK_ESCAPE)
    reel.hidden()
    assert reel.send_command(seam.HOLD_STOP)
    reel.launched('Probe 1')  # Esc canceled it


def tap(reel):
    """A tap opens the preferred app and never the reel, also when that press starts the reel; a first start shows it."""
    reel.start()
    reel.copilot(seam.FAST_TAP)
    reel.launched('Probe 0')
    assert not reel.visible()
    reel.stop()

    pressed = seam.filetime_now()
    reel.start('--tap')
    reel.launched('Probe 0', 'Probe 0')
    for command in (seam.TAP, seam.PREVIEW):  # the Shell passes the same press on once more
        assert reel.send_command(command, stamp=pressed)
    reel.launched('Probe 0', 'Probe 0')
    assert not reel.visible()
    time.sleep(.3)
    assert reel.client('--copilot-uri', 'copilot-reel://?state=Tap') == 0
    reel.launched('Probe 0', 'Probe 0', 'Probe 0')
    reel.stop()

    reel.start('--hold-start', pointer=ANCHOR)
    seam.wait(reel.visible, 'the reel of a hold that started it')
    assert reel.diagnostics().flag('held') and reel.send_command(seam.HOLD_STOP)
    reel.hidden()
    reel.launched('Probe 0', 'Probe 0', 'Probe 0')
    reel.stop()

    (reel.data / 'apps.ini').unlink()
    reel.start(None)
    seam.wait(reel.visible, 'the reel of a first start')
    assert reel.diagnostics().flag('preview') and 2 <= len(reel.apps()) <= 7, reel.apps()


def menu(reel):
    """The hub changes and saves settings in place; a tap confirms, Esc goes back, and turning elsewhere closes it."""
    reel.start()
    reel.open()
    reel.choose(PLUS)
    names = HUB
    for code, translated in LANGUAGES:
        reel.choose(names[0])
        names = reel.on(seam.PAGE_SETTINGS, translated).names
        assert f'Language={code}' in reel.preferences.read_text(encoding='utf-16')
    reel.choose('Reel size')
    assert reel.diagnostics()['reelSize'] == '115' and 'ReelSize=115' in reel.preferences.read_text(encoding='utf-16')
    reel.preferences.chmod(stat.S_IREAD)
    try:
        reel.choose('Reel size')
        assert 'Reel size save failed' in reel.read_log() and reel.diagnostics()['reelSize'] == '115', 'What cannot be saved does not change.'
    finally:
        reel.preferences.chmod(stat.S_IREAD | stat.S_IWRITE)
    reel.select('Manage apps')
    reel.copilot(seam.FAST_TAP)
    reel.sync()
    reel.on(seam.PAGE_MANAGE, [*APPS, 'Add app'])
    for page in (seam.PAGE_SETTINGS, seam.PAGE_MAIN):
        reel.key(seam.VK_ESCAPE)
        reel.on(page)

    time.sleep(SETTLED)
    reel.post(seam.WM_POWERBROADCAST, seam.PBT_APMPOWERSTATUSCHANGE)  # the charger
    reel.pointer(reel.center_point())
    reel.copilot(seam.FAST_TAP)
    reel.post(seam.WM_ACTIVATEAPP, 0)  # the Copilot key takes the focus while it is used
    time.sleep(1.5)
    reel.on(seam.PAGE_MAIN)
    left, top, _, _ = reel.rect()
    reel.closes('a click beside the menu', lambda: reel.click((left + 2, top + 2)))  # a corner of the canvas, off the round plate
    reel.open()
    time.sleep(SETTLED)
    reel.closes('another app is in front', lambda: reel.post(seam.WM_ACTIVATEAPP, 0))
    reel.launched()


def apps(reel):
    """Manage apps: drag to another place, drag to the trash, back from Add, and another preferred app."""
    def drag(index, *points):
        reel.press(reel.sector(index, len(reel.apps()) + 1))
        for point in points:
            reel.pointer(point)

    def slot(index):
        return reel.sector(index, len(reel.apps()) + 1)

    reel.start()
    reel.open()
    reel.choose(PLUS)
    reel.choose('Manage apps')
    before = (reel.data / 'apps.ini').read_bytes()
    drag(0, slot(.5), slot(1.5), slot(2))
    assert reel.diagnostics()['dragTarget'] == 'slot:2'
    reel.key(seam.VK_ESCAPE)
    reel.release_button(slot(2))
    assert (reel.data / 'apps.ini').read_bytes() == before, 'Esc leaves the order as it was.'
    drag(0, slot(.5), slot(1.5), slot(2))
    reel.release_button(slot(2))
    assert reel.apps() == ['Probe 1', 'Probe 2', 'Probe 0']
    drag(0, slot(.5), reel.center_point())
    assert reel.diagnostics()['dragTarget'] == 'trash'
    reel.release_button(reel.center_point())
    state = reel.on(seam.PAGE_MANAGE, ['Probe 2', 'Probe 0', 'Add app'])
    assert reel.parked() == ['Probe 1'] and reel.apps()[int(state['preferredIndex'])] == 'Probe 0', 'The preferred app stays preferred.'
    reel.choose('Add app')
    reel.choose('Probe 1')
    reel.on(seam.PAGE_MANAGE, ['Probe 2', 'Probe 0', 'Probe 1', 'Add app'])
    assert not reel.parked() and 'Arguments=--radial-probe=1' in (reel.data / 'apps.ini').read_text(encoding='utf-16')
    reel.choose('Probe 2')
    reel.choose('Set as preferred')
    for _ in range(4):
        if reel.visible():
            reel.key(seam.VK_ESCAPE)
    reel.hidden()
    reel.launched()
    reel.copilot(seam.FAST_TAP)
    reel.launched('Probe 2')


class Feed:
    """GitHub's list of releases on 127.0.0.1, offering a signed package from artifacts/, whole or with one byte changed."""

    def __init__(self, package):
        self.version = re.search(r'_(\d+\.\d+\.\d+)', package.name)[1]
        self.tag, self.tampered, self.downloads = 'v', False, 0
        whole = package.read_bytes()
        changed = bytearray(whole)
        changed[len(changed) // 2] ^= 0x5A
        feed = self

        class Handler(http.server.BaseHTTPRequestHandler):
            def log_message(self, *_):
                pass

            def do_GET(self):
                body = bytes(changed) if feed.tampered else whole
                if self.path == '/releases':
                    body = json.dumps([{'tag_name': feed.tag + feed.version, 'draft': False, 'assets': [
                        {'name': package.name, 'size': len(body), 'digest': 'sha256:' + hashlib.sha256(body).hexdigest(),
                         'browser_download_url': f'http://127.0.0.1:{self.server.server_port}/package'}]}]).encode()
                else:
                    feed.downloads += 1
                self.send_response(200)
                self.send_header('Content-Length', str(len(body)))
                self.end_headers()
                self.wfile.write(body)

        self.server = http.server.ThreadingHTTPServer(('127.0.0.1', 0), Handler)
        threading.Thread(target=self.server.serve_forever, daemon=True).start()


def update(reel):
    """About: a release is found, downloaded and verified; a changed package is refused; a missing certificate is asked for."""
    packages = sorted(ROOT.glob('artifacts/CopilotReel_*_x64.msix'), key=lambda p: [int(n) for n in re.findall(r'\d+', p.name)[:4]])
    if not packages:
        return 'skipped: no signed package in artifacts/'
    feed = Feed(packages[-1])
    reel.extra = {'COPILOT_REEL_TEST_UPDATE_FEED': f'http://127.0.0.1:{feed.server.server_port}/releases',
                  'COPILOT_REEL_TEST_VERSION': '0.3.6.0', 'COPILOT_REEL_TEST_LAUNCH': 'log'}

    def about():
        reel.open()
        reel.choose(PLUS)
        reel.choose('About')

    reel.start()
    about()
    reel.choose('Auto-install')
    assert 'AutoInstall=1' in reel.preferences.read_text(encoding='utf-16')
    reel.choose('Auto-install')
    reel.choose('Check for updates')
    seam.wait(lambda: reel.diagnostics()['updateStage'] == 'available', 'the release', timeout=30)
    if reel.diagnostics()['updateCertificate'] != 'installed':
        return "skipped: this computer does not trust the package's certificate"
    reel.choose(f'Install {feed.version}')
    seam.wait(lambda: reel.diagnostics()['updateVerified'] == '1', 'the verified package', timeout=60)  # a test instance stops here
    feed.tampered = True
    assert reel.client('--update-install') == 0
    seam.wait(lambda: reel.diagnostics()['updateStage'] == 'failed', 'the refusal', timeout=60)
    assert 'signature is not trusted' in reel.diagnostics()['updateError']
    reel.stop()

    feed.tag, downloads = 'r', feed.downloads
    reel.extra['COPILOT_REEL_TEST_SIGNER'] = '0123456789ABCDEF0123456789ABCDEF01234567'
    reel.start()
    assert reel.client('--update-check') == 0
    seam.wait(lambda: reel.diagnostics()['updateCertificate'] == 'missing', 'the release with another certificate', timeout=30)
    assert reel.client('--update-install') == 0
    about()
    reel.choose('Get certificate')
    reel.hidden()
    assert 'Test launch logged: Latest release' in reel.read_log() and feed.downloads == downloads, 'Nothing Windows would refuse is downloaded.'
    feed.server.shutdown()


def tray(reel):
    """The tray menu in every language, a click that opens the reel, the single-color icon, and a damaged list that is kept."""
    menus = {'en-US': ['Preview reel (click to open)', 'Quick menu…', 'Write diagnostics', '-', 'Monochrome icon', '-', 'Exit'],
             'zh-CN': ['预览轮盘（点击打开）', '快捷菜单…', '写出诊断信息', '-', '单色图标', '-', '退出'],
             'ja-JP': ['リールを表示 (クリックで開く)', '簡易メニュー…', '診断情報を書き出す', '-', 'モノクロ アイコン', '-', '終了']}
    (reel.data / 'apps.ini').write_text('broken', encoding='ascii')
    reel.extra, reel.visual = {'COPILOT_REEL_TEST_TRAY': 'hidden'}, 'theme=light;taskbar=dark'
    reel.start()
    assert 'Configuration notice sent' in reel.read_log() and (reel.data / 'apps.ini').read_text(encoding='ascii') == 'broken'
    reel.post(seam.TRAY_MESSAGE, 0, seam.NIN_SELECT)
    seam.wait(reel.visible, 'the reel from its tray icon')
    reel.choose(PLUS)
    reel.choose('Tray icon')
    names = HUB
    for code, translated in LANGUAGES:
        reel.choose(names[0])
        names = translated
        state = seam.wait(lambda: (s := reel.diagnostics())['trayMenu'] == '|'.join(menus[code]) and s, f'the tray menu in {code}')
        # Dark Windows and light apps: the menu and the mark follow the taskbar.
        assert (state['trayMenuChecked'], state['trayMenuTheme'], state['trayIcon'], state['trayIconColor']) == \
            (menus[code][4], 'dark', 'monochrome', 'ffffff'), state.text


FLOWS = {function.__name__: function for function in (hold, tap, menu, apps, update, tray)}


def run(name):
    reel, began, error, note = Flow(name), time.perf_counter(), None, None
    try:
        note = FLOWS[name](reel)
        if reel.process:
            assert seam.foreground()[1] != reel.process.pid, 'A test instance never takes the foreground.'
            reel.stop()
        assert 'indow error' not in reel.read_log(), 'run.log records a window error'
    except Exception:
        error = traceback.format_exc() + '\nlast lines of run.log:\n' + '\n'.join(reel.read_log().splitlines()[-12:])
    finally:
        reel.shutdown()
    seconds = round(time.perf_counter() - began, 1)
    print(f'[{name}] {"FAILED" if error else note or "passed"} ({seconds} s)' + (f'\n{error}' if error else ''), flush=True)
    return {'passed': not error, 'seconds': seconds, 'note': note, 'error': error}


def main():
    global EXE, PROBE, DATA, SESSION, ANCHOR
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('flows', nargs='*', metavar='flow', help='hold, tap, menu, apps, update or tray; all without one')
    parser.add_argument('--exe', type=Path, default=ROOT / 'build/Release/CopilotReel.exe')
    args = parser.parse_args()
    if unknown := set(args.flows) - set(FLOWS):
        parser.error('unknown flows: ' + ', '.join(sorted(unknown)))
    EXE, PROBE = args.exe.resolve(), ROOT / 'build/Release/launch_probe.exe'
    seam.assert_no_input_injection(__file__, seam.__file__)
    seam.assert_seam_binary(EXE)
    SESSION = uuid.uuid4().hex[:8]
    DATA = ROOT / 'artifacts/qa' / f'seam-{time.strftime("%Y%m%d-%H%M%S")}-{SESSION}'
    DATA.mkdir(parents=True)  # before the flows start: Path.resolve() is unreliable while a parent folder is being made
    left, top, right, bottom = seam.primary_work_area()
    ANCHOR = ((left + right) // 2, (top + bottom) // 2)
    chosen, installed = args.flows or list(FLOWS), seam.installed_window()
    with ThreadPoolExecutor(len(chosen)) as pool:
        results = dict(zip(chosen, pool.map(run, chosen)))
    failed = [name for name, result in results.items() if not result['passed']]
    if installed != seam.installed_window():
        failed.append('the installed reel did not keep running')
    (DATA / 'results.json').write_text(json.dumps({'passed': not failed, 'binarySha256': seam.sha256(EXE), 'flows': results},
                                                  indent=2, ensure_ascii=False), encoding='utf-8')
    print(json.dumps({'passed': not failed, 'failed': failed, 'evidence': str(DATA / 'results.json')}))
    return 1 if failed else 0


if __name__ == '__main__':
    raise SystemExit(main())
