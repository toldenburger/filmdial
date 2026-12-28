Film recipes for your Fujifilm camera, on Linux and now on Mac.

New in this version:

- **Crop and straighten.** Open a photo and press Crop. Pick a shape or type your own, and straighten with a slider. It saves a copy with the date, the camera's details and the recipe, and leaves the photo itself as it is. No camera needed.
- **Opening Filmdial again brings its window back.** An import goes on after you close the window. Opening Filmdial then started a second one, which said another program was using the camera. On Linux, a notification now tells you when it's still busy, and when it's done.
- **Filmdial for Mac**, new in 0.2.0. It does everything the Linux version does. Tested on an M1 iMac with macOS 26 and an X-S10; it's made for macOS 14.4 and later, on Intel Macs too, but nobody has tried those yet.

If you've used Filmdial before, your own list of recipes stays as it is.

**On a Mac**, download `Filmdial-0.3.0-universal.dmg` below, open it and drag Filmdial onto Applications. The first time, macOS says it can't check the app, because it isn't signed with a paid Apple developer account. Click Done, then open System Settings > Privacy & Security and click **Open Anyway**. When macOS asks whether Filmdial may use files on a removable volume, click **Allow**: that's your camera.

**On Arch Linux and Omarchy**, download `filmdial-0.3.0-1-x86_64.pkg.tar.zst` below, then install it from the folder it's in:

    sudo pacman -U filmdial-0.3.0-1-x86_64.pkg.tar.zst

It brings along what it needs. For reading recipes from pictures and for JPEG XL, add `sudo pacman -S tesseract tesseract-data-eng libjxl`.

Tested with the X-S10. **Do you have another Fujifilm camera? I'd love to hear how it goes**, in an issue or at filmdial@mailbox.org.

`PKGBUILD` and `SRCINFO` are for packagers, and `SHA256SUMS` is there to check the download.
