# Testing

Copilot Reel is a small tool with one maintainer, and its tests are sized for that. They protect what would hurt a user and is hard to take back: lost settings, an update that locks reels out, an app that opens when nobody asked. The rest is seen in use and fixed in the next version.

| Level | What it is for | Where | Time |
| --- | --- | --- | --- |
| Unit tests | Every rule that needs no window: what a press, a key or a lost focus means; where the reel opens and what each page offers; the user's files; what may be launched; which update is accepted; contrast, and whether every name fits | `tests/*_tests.cpp`, one program | 3 s |
| Six flows | That the rules reach the window, the files and the programs: hold, tap, menu, apps, update, tray | `tests/run-reel-seam.py` | 5 s |
| Eight pictures | That the numbers still make a reel: each theme, scale, script and kind of page once | `tools/capture-seam.py`, `tests/stills` | 2 s |
| By hand | What only real input and other computers show | the list below | |

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File tools\test.ps1 -Tier unit
```

builds and runs the unit tests, for every change, in about 20 seconds. Without `-Tier` it adds the flows and the pictures, in about half a minute: after a change to the window, the input or what the reel draws, and before a release. `-Tier installed` compares the installed package with the build. Each run writes its logs and a `summary.json` to `artifacts/qa/`. `tools/check-release.ps1` checks the signed packages before they are published.

The flows and pictures drive test instances: unpackaged copies with their own data and a harmless launch probe, reached only through messages (`src/test_input.h`, `tests/reel_seam.py`). They never move the pointer, send input or take the foreground, and the installed reel keeps running. The installed package cannot become a test instance.

## Adding a test

- **Test a rule where it lives.** A decision that needs no window belongs in a function or class without one, like `ReelInput` and `MenuDismissal` in `src/core.h` or `BuildMenu` in `src/radial_menu.h`, and gets a few lines in a unit test. If the only way to test it is to start the reel, move the rule first.
- **A flow is for a way to use the reel,** not for a bug. **A picture is for a look** that none of the eight shows. A color or a size is checked as a number.
- **Boundaries, not sweeps,** and nothing that depends on what is installed on a computer, its fonts or what lies behind the window.
- **A fixed bug gets a test** when it would lose data, stop updates or easily come back. Otherwise the fix is enough.
- **A test goes** when what it tests goes.

After an intended change to the look, view the new pictures and record them with `tools/capture-seam.py --record`.

## By hand

When the part concerned has changed, and once before a release:

- **Copilot key:** a tap; hold, point and release; a tap and a hold inside an open hub, which has to stay and keep the keyboard; the first tap and the first hold while the reel is not running; a hold while an app you have just started comes to the front, which must not end it.
- **Mouse:** a click beside an open menu and on another app; Alt+Tab; click, right click and double click on the tray icon, also in its overflow flyout; dragging an app on Manage apps.
- **Power:** connecting and disconnecting the charger with the hub open.
- **Editor:** + › Add app › Custom app, a search, Add; Browse… with a shortcut.
- **Packages:** a first install through App Installer, and the update from the release before.

Not tried on any computer so far: ARM64 since 0.3.8.7, two graphics adapters, Remote Desktop, a virtual machine, a real contrast theme, refresh rates above 60 Hz.

## Where 0.3.18 stands

Unit tests, flows and pictures pass. Against the released 0.3.17, in test instances with the same profile: private memory 64 to 29 MB, threads 30 to 15, start to ready 325 to 256 ms. The software drawing differs from 0.3.17 only at antialiased edges (90 stills compared).

The change of the signing certificate was rehearsed with real programs: the released 0.3.17 skips a release tagged `r0.3.19` and takes the one signed with the old certificate; 0.3.18 offers it, finds the certificate missing and downloads nothing; Windows' code-signing policy accepts the new certificate, once imported, until 2036-12-22. With the certificate imported, 0.3.18 downloaded and verified a package signed with it, and Windows updated the installed 0.3.18 to that package in 2.7 s: the same package family, the settings and the key binding unchanged (2026-12-22, a local test package; the released version was put back).

By hand so far, with the real key on 2026-12-22: a hold, and a hold that starts the reel. In the second one the Shell reported a release 74 ms after the reel opened, with the key still down; it was ignored, and the hold lasted until the key was let go four seconds later. The other checks by hand are open.

The records of earlier versions, `validation.md` and `testing-plan.md`, are in the git history up to `e8c3112`.
