# Filmdial

Film recipes for your Fujifilm camera, on Linux.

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

There's no package yet, so you build it. On Arch Linux and Omarchy:

    sudo pacman -S --needed base-devel git cmake qt6-base qt6-declarative qt6-svg qt6-wayland \
        libusb libgphoto2 perl-image-exiftool libjxl tesseract tesseract-data-eng
    git clone https://github.com/toldenburger/filmdial.git
    cd filmdial
    bin/build
    cmake --install build --prefix ~/.local

Then open Filmdial from your app launcher. `libjxl` is only for JPEG XL export,
and `tesseract` for reading recipes from pictures. Other distributions need the
same, with Qt 6.

To update: `git pull`, then the last two commands again. To remove it:
`xargs rm < build/install_manifest.txt`.

## Use

Connect the camera with PC CONNECTION MODE on USB RAW CONV./BACKUP RESTORE, add a
folder of RAFs on the Photos page, pick a photo and press **Try recipes**. Three
short pages show you around the first time. **?** shows every shortcut.

The rest is in the [manual](docs/manual.md).

## About the recipes

Filmdial starts with recipes by Danny Pestka, Michele Macaluso and me. Many more
are on [Fuji X Weekly](https://fujixweekly.com),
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

MIT licensed.

Made with [Claude](https://claude.com/claude-code).
