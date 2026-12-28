Film recipes for your Fujifilm camera, on Linux.

New in this version:

- Four recipes by [DANNYS.FRAMES](https://www.instagram.com/dannys.frames/) are in the starter collection, with permission: Veloura, Patina Negative, Soft Ember and Cinder Chrome. Thank you! Soft Ember has its original settings; three of them were wrong in 0.1.0.
- The recipes other people made are explicitly excluded from the MIT license. `LICENSE.recipes` says what goes for each of them.

If you've used Filmdial before, your own list stays as it is.

**On Arch Linux and Omarchy**, download `filmdial-0.1.3-1-x86_64.pkg.tar.zst` below, then install it from the folder it's in:

    sudo pacman -U filmdial-0.1.3-1-x86_64.pkg.tar.zst

It brings along what it needs. For reading recipes from pictures and for JPEG XL, add `sudo pacman -S tesseract tesseract-data-eng libjxl`.

Tested with the X-S10. **Do you have another Fujifilm camera? I'd love to hear how it goes**, in an issue or at filmdial@mailbox.org.

`PKGBUILD` and `SRCINFO` are for packagers, and `SHA256SUMS` is there to check the download.
