"""Eight pictures of the reel, compared pixel by pixel with tests/stills.

Colors, sizes and what fits are checked as numbers (tests/look_tests.cpp). The pictures show that the numbers
still make a reel: every theme, scale, script and kind of page appears in one of them. They are for changes to
what the reel draws, and tools/test.ps1 takes them before a release.

    uv run --python 3.14 --with pillow python tools/capture-seam.py            compare; differing pictures stay in artifacts/qa
    uv run --python 3.14 --with pillow python tools/capture-seam.py --record   replace tests/stills after an intended change

Look at the pictures before recording them. If only the line icons changed, Windows has probably updated its
Segoe icon font, and recording is all there is to do. Each picture has a test instance of its own
(tests/reel_seam.py), without animations; the installed reel keeps running.
"""
import argparse
from concurrent.futures import ThreadPoolExecutor
import json
from pathlib import Path
import shutil
import subprocess
import sys
import time
import uuid

from PIL import Image, ImageChops

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / 'tests'))
import reel_seam as seam  # noqa: E402

BUILD, STILLS = ROOT / 'build/Release', ROOT / 'tests/stills'
# Artwork the reel brings along, and one program without an icon, so no picture depends on what is installed here.
APPS = [('ChatGPT', 'https://chatgpt.com', ''), ('Claude', 'https://claude.ai', ''), ('Gemini', 'https://gemini.google.com', ''),
        ('Perplexity', 'https://www.perplexity.ai', ''), ('Probe', BUILD / 'launch_probe.exe', '--radial-probe=4')]
# About shows its update tile as an installed reel does; the feed is never asked and the version never changes.
UPDATER = {'COPILOT_REEL_TEST_UPDATE_FEED': 'http://127.0.0.1:9/releases', 'COPILOT_REEL_TEST_VERSION': '0.0.0.0'}
LANGUAGE, APPEARANCE, TRAY, MANAGE, ABOUT, HUB = 0, 1, 3, 4, 6, 7


def app_selected(reel):
    reel.pointer(reel.sector(1, 6))


def hub(*tiles):
    """The hub with the last of `tiles` selected; the ones before it are clicked."""
    def show(reel):
        reel.click(reel.sector(5, 6))
        for tile in tiles[:-1]:
            reel.click(reel.sector(tile, HUB))
        reel.pointer(reel.sector(tiles[-1], HUB))
    return show


def app_page(reel):
    hub(MANAGE, MANAGE)(reel)
    reel.click(reel.sector(1, 6))
    reel.pointer(reel.sector(0, 4))


def app_over_trash(reel):
    hub(MANAGE, MANAGE)(reel)
    reel.press(reel.sector(1, 6))
    reel.pointer(reel.sector(1.5, 6))
    reel.pointer(reel.center_point())


def about(reel):
    hub(ABOUT, ABOUT)(reel)
    reel.pointer(reel.sector(2, 5))


PICTURES = {
    'dark-app-selected': ('theme=dark;dpi=192', {}, app_selected),
    'light-hub-language': ('theme=light;dpi=192', {}, hub(LANGUAGE)),
    'contrast-app-over-trash': ('contrast=on;dpi=192', {}, app_over_trash),
    'dark-smallest-name': ('theme=dark;dpi=96', {'ReelSize': '70'}, hub(APPEARANCE)),
    'dark-chinese': ('theme=dark;dpi=96', {'Language': 'zh-CN'}, hub(APPEARANCE)),
    'light-japanese-tray-icon': ('theme=light;dpi=144', {'Language': 'ja-JP', 'TrayIcon': 'monochrome'}, hub(TRAY)),
    'light-app-page': ('theme=light;dpi=144', {}, app_page),
    'dark-about-switch': ('theme=dark;dpi=144', {}, about),
}


def difference(picture, reference, tolerance):
    """What differs by more than `tolerance` levels in some channel, or None."""
    if not reference.exists():
        return 'has no reference in tests/stills'
    a, b = Image.open(picture).convert('RGBA'), Image.open(reference).convert('RGBA')
    if a.size != b.size:
        return f'is {a.size}, not {b.size}'
    largest = None
    for channel in ImageChops.difference(a, b).split():
        largest = channel if largest is None else ImageChops.lighter(largest, channel)
    mask = largest.point(lambda level: 255 if level > tolerance else 0)
    return f'differs in {mask.histogram()[255]} pixels within {mask.getbbox()}' if mask.getbbox() else None


def take(name):
    visual, preferences, show = PICTURES[name]
    data, picture = OUTPUT / name, OUTPUT / f'{name}.png'
    # High contrast draws with the system's highlight, which Windows moves between two blues three levels apart.
    tolerance = 3 if 'contrast' in visual else 2
    data.mkdir(parents=True)
    seam.write_apps(data / 'apps.ini', APPS)
    (data / 'preferences.ini').write_text('[General]\r\n' + ''.join(f'{key}={value}\r\n' for key, value in preferences.items()),
                                          encoding='utf-16', newline='')
    left, top, right, bottom = seam.primary_work_area()
    middle = ((left + right) // 2, (top + bottom) // 2)
    reel = seam.Reel(BUILD / 'CopilotReel.exe', data, f'still-{SESSION}-{list(PICTURES).index(name)}', pointer=middle,
                     visual=visual + ';material=solid;motion=off', extra=UPDATER)
    try:
        reel.start()
        assert reel.send_command(seam.PREVIEW, middle)
        seam.wait(reel.visible, 'the reel')
        show(reel)
        reel.sync()
        for pause in (.15, 1):  # on a busy computer the last frame can come late, so a difference is looked at twice
            time.sleep(pause)
            subprocess.run([str(BUILD / 'capture-window.exe'), str(reel.hwnd), str(picture)], creationflags=seam.CREATE_NO_WINDOW,
                           check=True, timeout=10)
            problem = difference(picture, STILLS / picture.name, tolerance)
            if not problem:
                break
        reel.stop()
        return problem
    finally:
        reel.shutdown()


def main():
    global OUTPUT, SESSION
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument('--record', action='store_true', help='replace tests/stills with these pictures')
    args = parser.parse_args()
    for file in ('CopilotReel.exe', 'launch_probe.exe', 'capture-window.exe'):
        assert (BUILD / file).exists(), f'{file} is missing; run tools/build.ps1 and tools/build-capture-tool.ps1.'
    seam.assert_no_input_injection(__file__, seam.__file__)
    seam.assert_seam_binary(BUILD / 'CopilotReel.exe')
    SESSION = uuid.uuid4().hex[:8]
    OUTPUT = ROOT / 'artifacts/qa' / f'stills-{time.strftime("%Y%m%d-%H%M%S")}-{SESSION}'
    OUTPUT.mkdir(parents=True)
    with ThreadPoolExecutor(4) as pool:
        problems = {name: problem for name, problem in zip(PICTURES, pool.map(take, PICTURES)) if problem}
    if args.record:
        STILLS.mkdir(exist_ok=True)
        for name in PICTURES:
            shutil.copyfile(OUTPUT / f'{name}.png', STILLS / f'{name}.png')
        print(f'{len(PICTURES)} pictures recorded in tests/stills.')
    else:
        for name, problem in problems.items():
            print(f'FAIL {name} {problem}: {OUTPUT / name}.png')
    passed = args.record or not problems
    print(json.dumps({'passed': passed, 'failed': [] if args.record else list(problems), 'evidence': str(OUTPUT)}))
    return 0 if passed else 1


if __name__ == '__main__':
    raise SystemExit(main())
