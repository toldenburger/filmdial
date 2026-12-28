# Filmdial

Film recipes for your Fujifilm camera, on Linux and Mac.

Take a photo you already have, see it with any film recipe, and keep the ones you
like. The camera makes every picture itself, over USB, so the colors are
Fujifilm's own.

![Trying a recipe on a photo](docs/screenshots/recipes.jpg)

## What it does

- **Try recipes on a photo**, with a live preview that follows every setting you
  change, or see four recipes side by side.
- **Keep a recipe collection.** It starts with a few to try. Paste a recipe from a web page, or a screenshot of
  one. Star the best and send them to C1 to C4 on the camera.
- **Convert RAFs on the camera**, one or a whole selection, at full size.
- **Crop and straighten** a copy, with the date and the recipe kept.
- **Bring photos in** and see which recipe each was shot with.
- **Find, star and tidy up** your photos by recipe.
- **Share a recipe** as a picture that others can paste back into Filmdial.
- **Export** as the original RAF or as JPEG XL.

| | |
|---|---|
| ![The Photos page](docs/screenshots/photos.jpg) | ![One photo in four recipes](docs/screenshots/four.jpg) |
| ![Comparing with the photo as shot](docs/screenshots/compare.jpg) | ![A recipe as a picture](docs/screenshots/card.jpg) |

Your photos stay on your computer, and your originals are never changed.

## Which cameras: testers wanted

So far Filmdial has only been tested on the **X-S10**, the one camera I have. Other
Fujifilm cameras with USB RAW CONV./BACKUP RESTORE speak much the same language,
so it may well work on yours.

**I'd love testers with other Fujifilm cameras.** Start with trying recipes on a
photo, which changes nothing on the camera, and wait with saving to C1, C2 and so
on until we know more. Then tell me what worked and what didn't, in an
[issue](https://github.com/toldenburger/filmdial/issues) or at
<filmdial@mailbox.org>, with your camera's name and firmware version.

## Install

### Arch Linux and Omarchy

Download `filmdial-…-x86_64.pkg.tar.zst` from the
[latest release](https://github.com/toldenburger/filmdial/releases/latest), then
install it from the folder it's in:

    sudo pacman -U filmdial-*-x86_64.pkg.tar.zst

Then open Filmdial from your app launcher. Two extras are optional: `tesseract`
with `tesseract-data-eng`, for reading recipes from pictures, and `libjxl`, for
exporting as JPEG XL.

To update, do the same with the new file. To remove it: `sudo pacman -R filmdial`.

### Mac

New, and tested on an M1 iMac with macOS 26 and an X-S10. It's made for macOS 14.4
and later, on Intel Macs too, but nobody has tried those yet. Let me know how it
works on yours!

Download `Filmdial-…-universal.dmg` from the
[latest release](https://github.com/toldenburger/filmdial/releases/latest), open it
and drag Filmdial onto Applications.

- **The first time you open it**, macOS says it can't check the app, because it
  isn't signed with a paid Apple developer account. Close that message, open
  System Settings > Privacy & Security, scroll down to Security and click **Open
  Anyway**. The button is there for about an hour after you tried to open the app.
- **When macOS asks** whether Filmdial may use files on a removable volume, click
  **Allow**. That's your camera.
- **Close Photos, Image Capture and X RAW STUDIO** if Filmdial can't reach the camera.
- Two extras come from [Homebrew](https://brew.sh): `brew install tesseract`, for
  reading recipes from pictures, and `brew install jpeg-xl`, for exporting as JPEG XL.
- Shortcuts use Command where this page and the manual say Ctrl.

### Building it yourself

On Linux; for a Mac, see [docs/developing.md](docs/developing.md#macos).

    sudo pacman -S --needed base-devel git cmake qt6-base qt6-declarative qt6-svg qt6-wayland \
        libusb libgphoto2 perl-image-exiftool libjxl tesseract tesseract-data-eng
    git clone https://github.com/toldenburger/filmdial.git
    cd filmdial
    bin/build
    cmake --install build --prefix ~/.local

Other distributions need the same, with Qt 6. To update: `git pull`, then the
last two commands again. To remove it: `xargs rm < build/install_manifest.txt`.
Remove a copy you built before installing the package, or that one keeps opening.

## Use

Connect the camera with PC CONNECTION MODE on USB RAW CONV./BACKUP RESTORE, add a
folder of RAFs on the Photos page, pick a photo and press **Try recipes**. Three
short pages show you around the first time. **?** shows every shortcut.

The rest is in the [manual](docs/manual.md).

## About the recipes

Filmdial starts with recipes by
[Michele Macaluso](https://www.instagram.com/michelemacaluso__/),
[DANNYS.FRAMES](https://www.instagram.com/dannys.frames/),
[HiboOrOo](https://www.instagram.com/hibooroo/) and me. Many more are on
[Fuji X Weekly](https://fujixweekly.com),
[film.recipes](https://film.recipes), Instagram and other places online. They
belong to the people who made them, so each recipe says who that is. Is one of
them yours, and you'd rather not have it in Filmdial? Write to
<filmdial@mailbox.org> and I'll remove it.

Made a recipe you're proud of? Send it to the same address, and I will include
it in the collection.

Filmdial is an independent app, not made or endorsed by Fujifilm. The icon's
letters are from Krona One (Sorkin Type, SIL Open Font License 1.1).

## Thanks

To the people who worked out how Fujifilm's cameras talk; they're named in
[docs/research.md](docs/research.md). Want to change something yourself? See
[docs/developing.md](docs/developing.md).

The app is [MIT licensed](LICENSE). Recipes by others are excluded from that: they
stay their makers', and are in Filmdial with their permission, which is for
Filmdial only. Ask the maker before you put one in something else, or sell it. The
details are in [LICENSE.recipes](LICENSE.recipes).

Made with [Claude](https://claude.com/claude-code).
