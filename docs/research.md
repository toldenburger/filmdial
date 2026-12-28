# Research: existing work (2026-12-21)

Goal: a Linux desktop app like Fuji Studio (fujistudio.app: macOS, X100V only)
for the Fujifilm X-S10: photo import with recipe labels, custom slot editing,
in-camera RAW conversion, settings backup.

## The X-S10
- USB `0x04cb:0x02ea` (from libgphoto2 2.5.34's camera list, read on this machine).
- X-Processor 4 / X-Trans IV. Custom slots are **C1–C4** (mode dial), not C1–C7.
- zgrimz reports (from one secondary source, "Filmcase"): 59 properties
  advertised, no `0xD198` (Smooth Skin), C1–C4 readable. Not in any tested list
  of rawji, FilmKit, fujikit or ILFforever. Our probe is the first-hand check.
- Camera mode: SET UP > CONNECTION SETTING > PC CONNECTION MODE >
  USB RAW CONV./BACKUP RESTORE (PTP). USB CARD READER = mass storage for photos.

## Measured on our X-S10 (firmware 3.11, 2026-12-21)
- PTP mode, USB `0x04cb:0x02ea`, vendor extension `fujifilm.co.jp: 1.0;`.
  27 operations incl. vendor `900C 900D 901D 9801 9802 9803 9805`; 59 properties.
- **GetDevicePropDesc returns `0x200A` (not supported) for all slot properties
  and `D185`**, and sends an empty data phase with it. **GetDevicePropValue
  works** for `D18C`–`D1A5`. So types must come from the docs, not the camera.
  `D183` (start conversion) is the only Fuji one with a desc: u16, enum {0, 1}.
- `D198` Smooth Skin not advertised (matches zgrimz).
- Slots: selecting 1–4 works; 5 is refused with `0x200A` and the selector stays
  put. Selector restore to the original value verified.
- Encodings seen match the docs: film sim 17 Classic Neg, 13 Acros+Ye; DR
  100/200 and `0xFFFF` (Auto); grain 2/5 and 6/7 for Off; WB `0x8007` Kelvin,
  2 Auto, 4 Daylight; ×10 tone values (-40..20); mono toning ±10; NR `0x8000`
  (−4) and `0x2000` (0); LMO 1/2; image quality 4 (RAW+FINE) and 1 (FINE?).
- C3/C4 read as all defaults (Provia, zeros, NR 0) despite recipe names: open
  question, check on the camera before trusting reads.
- **First write (2026-12-21):** `D18D` slot name, set C3 "BIRD SINGLE" and C4
  "BIRD CONTINUOUS" (15 chars). SetDevicePropValue OK, read back equal, and a
  full re-read of C1–C4 showed only those two names changed. Max name length
  still unknown.
- `D185` GetDevicePropValue gives GeneralError before any RAF is uploaded
  (rawji/FilmKit read it after upload).
- Backup: GetObjectInfo(0) 56 bytes, GetObject(0) **35,708 bytes**, header
  `FUJIFILMX-BACKUP` `0100` `X-S10`, serial at 0x34, payload start u32 at 0x98
  (`0xA8`), payload length at 0xA0 (35,540; start + length = file size).
  Slot names are stored in it as plain ASCII.

### RAW conversion on the X-S10 (measured 2026-12-21, fw 3.11)
- Upload `0x900C` [0,0,0] (format `0xF802`, name `FUP_FILE.dat`) then
  `0x900D`: 57.8 MB in ~0.5 s. The data phase must go out in pieces: Linux
  refuses one bulk transfer over the usbfs limit (16 MB) with ENOMEM.
- `D185` after upload: **621 bytes, numParams 28, IOPCode `FF159506`, 28
  cells** from offset `0x1FD` — the zgrimz layout (X-Pro3 size). As-shot
  cells for a default Provia shot: 0, 2, 7, 7, 2, 0, 100, 0, 1, 1, 1, 1, 0,
  0, 0, 0, 0, 0, 0, 0, 8192, 1, 1, 0, 1, 1, 0, 0.
- Writing the 621-byte profile back (with or without changes) is accepted
  and reads back identical; `D183` = 1 converts at full size (6240×4160).
- **Unlike GFX100S/X-T50, the X-S10 lists the uploaded RAF** as an object
  (`FUP_FILE.dat`, `0xF802`, kept until the next upload). The result is a
  new `0x3801` object `DSCF000n.jpg` after 1–2 s; pick the new JPEG, not
  the first new handle. DeleteObject on it: OK.
- Cell 8 = 12 converted as Acros (EXIF Saturation "Acros"): cell numbering
  confirmed for film simulation.
- **Dynamic range can't exceed the shot's** (measured 2026-12-23). Cell 6 as
  read is what the RAF was shot with (also with DR Auto). A higher value is
  accepted, reads back, and lands in EXIF, but the colours are wrong: a DR100
  RAF turns green at 200 and more so at 400, a DR200 RAF at 400. Lower or
  equal is fine. White balance, tone, colour and clarity play no part.
- In this mode the SD card isn't listed, so photos on it are out of reach.

### First setting write from the app (2026-12-21)
- filmdial saved C4 with Sharpness 0 → +1: settings backup (35,708 bytes)
  taken first, `D1A0` written as `0x000A`, read back equal. An independent
  probe read afterwards: of C4's 22 values only `D1A0` changed, C1–C3 the
  same, selector back on C3.

### USB CARD READER mode is PTP on the X-S10 (measured 2026-12-21)
- Same USB id `0x04cb:0x02ea`, interface class 06, product "USB PTP Camera":
  **no mass-storage drive appears**. The camera serves the card over PTP.
- DeviceInfo here has only 4 properties (`5001 D303 D406 D407`) and adds
  SendObjectInfo/SendObject (`100C 100D`); no `D18C`, so "has D18C" tells
  RAW CONV. mode from card mode.
- One storage `0x10000001` "External Memory" (128 GB card). In RAW CONV.
  mode GetObjectHandles returns nothing.
- GetObjectHandles(all storages, any format, parent **0**) lists every
  object; parent `0xFFFFFFFF` gives only the top level (DCIM). ObjectInfo has
  the name, size and capture date (`20261220T134530`).
- GetObject of a 57.8 MB RAF works; the app's copy matched an independent
  download byte for byte (sha256).
- Fujifilm maker notes must be read as `-FujiFilm:<tag>`: standard EXIF has
  its own Sharpness/Saturation with other codes (Sharpness 0 vs Fuji's 3).

## Protocol references (most useful first)
| Source | What it gives | Licence |
|---|---|---|
| [zgrimz/fujifilm-ptp-reference](https://github.com/zgrimz/fujifilm-ptp-reference) | Slot props, encodings, D185 layouts per body, camera table (has X-S10) | docs CC BY 4.0, tools MIT |
| [ILFforever/fujifilm-ptp-recipes](https://github.com/ILFforever/fujifilm-ptp-recipes) | Property docs, X RAW Studio capability table, tested bodies | docs CC BY 4.0, code MIT |
| [maam00/fujikit](https://github.com/maam00/fujikit) `docs/FUJIFILM-PROTOCOL.md` | Wire spec incl. settings backup/restore (format `0x5000`) and BLE | MIT |
| [pinpox/rawji](https://github.com/pinpox/rawji) | Working Python RAW conversion (0x900C/0x900D upload, D185, D183) | not checked |
| [eggricesoy/filmkit](https://github.com/eggricesoy/filmkit) | WebUSB app, slots + RAW conv., tested X100VI only (local clone in ~/Projects/claude/filmkit) | MIT |
| libgphoto2 camlibs/ptp2 | Generic PTP, Fuji IDs | LGPL-2.1 |

## Key protocol facts
- Slots: standard Get/SetDevicePropValue (0x1015/0x1016), no vendor ops.
  `0xD18C` selects slot (u16 1–N), `0xD18D` name (PTP string), `0xD18E`–`0xD1A4`
  settings. `0xD1A5` is the *live* image size, not a slot field.
- Read: remember `0xD18C`, select, read, restore. Writing `0xD18C` does not
  change the bank the camera shoots with (zgrimz).
- Write order and gating: film sim `D192` and D-Range priority `D191` before
  `D190`; Kelvin `D19C` only when WB `D199` = `0x8007`; mono toning only on
  toned mono sims; highlight/shadow refused (`0x201C`) while D-R priority on.
  `0x2001` does not prove the value landed: always read back.
- Encodings: ×10 for highlight/shadow/color/sharpness/clarity/mono toning;
  WB shift 1:1; NR is a lookup (`0x2000` = 0); grain 1–5 (Off may read 6/7).
- RAW conversion: upload RAF with 0x900C/0x900D (format `0xF802`), write
  profile `0xD185` (X-T30 = 605 bytes/24 cells, X-Pro3 621/28; X-S10 unknown),
  set `0xD183` = 1 for full size (0 gives half size, FilmKit issue #18), then
  GetObject the JPEG. Only RAFs from the same body convert (else `0x2002`).
- Backup: GetObjectInfo(0) + GetObject(0), format `0x5000`, file starts
  `FUJIFILMX-BACKUP`. Restore replaces everything, needs a valid checksum,
  first op after power-on; power-cycle after. Treat restore as last resort.
- On X-T3/X-T30/X-H1 WB shift is per WB mode, not per slot. Unknown on X-S10.

## Other apps (none target X-S10)
rawji + grawji (GTK4, RAW conv. only), FilmKit (web), kata (Flutter, Linux +
Android, verified X-S20), FujiSync (Android), fuji-recipes / ukiyo / fujikit
(macOS Swift), ozure (Python CLI), fujivision (X-T50). "X Recipe Bench"
(native Rust, Linux) is mentioned on osside.net but its repo was not found.

## macOS and who holds the camera (looked up 2026-12-25, not measured here)
- `ptpcamerad` claims a PTP camera's interface. libusb programs then fail:
  gphoto2 says "Could not claim the USB device" (libgphoto2 issue #1064, still
  open). Ending it doesn't last, since launchd starts it again. Detaching it with
  libusb needs root or Apple's `com.apple.vm.device-access` entitlement.
- ImageCaptureCore's `requestSendPTPCommand:outData:completion:` (macOS 10.15+)
  goes through that daemon, vendor commands included. Used on an X100VI, with the
  daemon left running, by AntApper/FujiRecipesMac (reads and writes of C slots,
  macOS 27.0.1) and volodymyrsmirnov/x100vi-skill, and by vekaev/fuji-recipes.
- zgrimz' platform notes, chapter 9, on the same API: macOS renumbers
  transactions; one device browser per process; error -9954 while the card is
  still being listed; on iOS two 87 MB uploads and four conversions went through.
- FilmKit (WebUSB) users had to close Photos or QuickTime first (its issue #2).

## Local notes
- gvfs-gphoto2 volume monitor runs here; if a file manager mounts the camera
  it holds the USB interface and the probe reports "busy". Unmount it first.
- Fuji Studio's own claims (fujistudio.app) are marketing, not verified.
