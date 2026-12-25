The first release of Filmdial: film recipes for your Fujifilm camera, on Linux.

**On Arch Linux and Omarchy**, download `filmdial-0.1.0-1-x86_64.pkg.tar.zst` below, then install it from the folder it's in:

    sudo pacman -U filmdial-0.1.0-1-x86_64.pkg.tar.zst

It brings along what it needs. For reading recipes from pictures and for JPEG XL, add `sudo pacman -S tesseract tesseract-data-eng libjxl`.

Tested with the X-S10. **Do you have another Fujifilm camera? I'd love to hear how it goes**, in an issue or at filmdial@mailbox.org.

`PKGBUILD` and `SRCINFO` are for packagers, and `SHA256SUMS` is there to check the download.
