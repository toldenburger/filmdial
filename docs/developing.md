# Working on Filmdial

C++ and Qt Quick, in one binary. C++ does the work, `src/Main.qml` is the window.

    bin/build    # into build/
    bin/test     # builds, then runs every test, without a window or a camera

The app's texts are in `src/i18n/en.json`. A translation is a file beside it with
the same English on the left; a test checks that nothing is missing or left over.

For a new version, change the number in `src/cli.h` and `packaging/arch/PKGBUILD`,
and the text in `packaging/notes.md`. A tag such as `v0.1.0` then makes the Arch
package and puts it on the Releases page.

How the camera's USB protocol works, and who found that out, is in
[research.md](research.md).

## Probe

`tools/probe.py` is the Python USB probe used to learn the protocol:

    python3 tools/probe.py list     # which mode, which model (no session)
    python3 tools/probe.py info     # read-only: device info, all properties, D185
    python3 tools/probe.py slots    # read the slots (moves only the selector, then restores it)
    python3 tools/probe.py backup   # download the settings backup file (read-only)
    python3 tools/probe.py rename "C3=BIRD SINGLE"   # backup, write name, read back (--dry-run)

Output goes to `probe_output/<time>/` (git-ignored; contains the serial
number). Tests: `python3 tests/test_ptp.py`.

Background and sources: [research.md](research.md).
