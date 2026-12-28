# Working on Filmdial

C++ and Qt Quick, in one binary. C++ does the work, `src/Main.qml` is the window.

    bin/build    # into build/
    bin/test     # builds, then runs every test, without a window or a camera

The app's texts are in `src/i18n/en.json`. A translation is a file beside it with
the same English on the left; a test checks that nothing is missing or left over.

For a new version, change the number in `src/cli.h` and `packaging/arch/PKGBUILD`,
and the text in `packaging/notes.md`. The Mac app takes its number from `src/cli.h`. A tag such as `v0.1.0` then makes the Arch
package and puts it on the Releases page.

How the camera's USB protocol works, and who found that out, is in
[research.md](research.md).

## macOS

Tested on an M1 iMac with macOS 26 and an X-S10. On a Mac:

    xcode-select --install
    brew install cmake qtbase qtdeclarative qtsvg exiftool tesseract jpeg-xl
    bin/build && bin/test                      # build/Filmdial.app
    packaging/macos/build ~/Desktop            # the app in a disk image

An image made with Homebrew's Qt only runs on that version of macOS or newer.
`.github/workflows/macos.yml` uses Qt's own build of Qt, for macOS 14.4 and later
and for Intel too. That's the image in a release.

What differs is in files of its own, chosen in `CMakeLists.txt`:

| | Linux | macOS |
|---|---|---|
| Commands to the camera | `ptplink_usb.cpp`: libusb | `ptplink_mac.mm`: ImageCaptureCore |
| Cameras and disks coming and going | `devicewatcher_linux.cpp`: udev, the mount table | `devicewatcher_mac.cpp`: IOKit, Disk Arbitration |
| Choosing a folder | `portalfilepicker.cpp`: the desktop portal | `macfilepicker.mm`: the open panel |
| Mounting a card | `cardmounter.cpp`: UDisks2 | macOS does it, in `/Volumes` |
| Language and colors | Omarchy's | the system's language, the app's own colors |

- **The camera belongs to macOS.** Its daemon `ptpcamerad` takes every PTP camera
  as it's plugged in, so libusb is refused, and launchd starts the daemon again
  if it's stopped. ImageCaptureCore instead has the daemon pass our commands on.
  Its answers come through the main thread's run loop, so nothing on the main
  thread may simply wait for a camera job: use `PtpLink::waitForDone()`.
- **It takes permission**, asked the first time and again for every new build,
  since an ad hoc signature is a different one each time. Over SSH macOS can't ask,
  and `filmdial convert` finds no camera: `open -n Filmdial.app --args convert …`
  runs it in the desktop session. The daemon stops with the last program that uses
  it and starts again after some 10 seconds, so commands right after each other
  wait that long. The app keeps it running.
- **Helpers.** exiftool is in the app, since nothing works without it and it's
  plain Perl, which macOS has. tesseract and cjxl are for extras and bring many
  libraries, so they come from Homebrew. An app opened from Finder doesn't have
  Homebrew on its PATH; `src/programs.cpp` looks there.
- **Signing.** The app is only signed ad hoc, which names nobody. macOS therefore
  stops a downloaded copy at the first start until the user clicks Open Anyway in
  System Settings. Without that message it takes a paid Apple developer account,
  a Developer ID signature and Apple's notarization.
- **Its files** are in `~/Library/Application Support/filmdial` and
  `~/Library/Caches/filmdial`, and imported photos in `~/Pictures/filmdial`.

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
