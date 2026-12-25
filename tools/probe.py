#!/usr/bin/env python3
"""Probe a Fujifilm camera over USB and save what it reports.

Camera setting first: SET UP > CONNECTION SETTING > PC CONNECTION MODE >
USB RAW CONV./BACKUP RESTORE.

  probe.py list     list Fujifilm USB devices and their mode (no session)
  probe.py info     read DeviceInfo, every property and the 0xD185 profile
  probe.py slots    read custom slots C1..C7 (writes only the slot selector
                    0xD18C, then puts the original value back)
  probe.py backup   download the camera's settings backup file

Everything is saved under probe_output/<time>/ (git-ignored: it holds the
camera's serial number).
"""
import argparse
import datetime
import json
import pathlib
import struct
import sys
import time

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import ptp  # noqa: E402

ROOT = pathlib.Path(__file__).resolve().parent.parent

SLOT_SELECT = 0xD18C
SLOT_FIRST, SLOT_LAST = 0xD18D, 0xD1A4  # name .. colour space
RAW_PROFILE = 0xD185

PROP_NAMES = {
    0xD183: "RawConv start",
    0xD185: "RawConv profile",
    0xD18C: "Slot select",
    0xD18D: "Slot name",
    0xD18E: "Image size",
    0xD18F: "Image quality",
    0xD190: "Dynamic range",
    0xD191: "D-Range priority",
    0xD192: "Film simulation",
    0xD193: "Mono warm/cool",
    0xD194: "Mono magenta/green",
    0xD195: "Grain",
    0xD196: "Color chrome",
    0xD197: "Color chrome FX blue",
    0xD198: "Smooth skin",
    0xD199: "White balance",
    0xD19A: "WB shift R",
    0xD19B: "WB shift B",
    0xD19C: "Kelvin",
    0xD19D: "Highlight",
    0xD19E: "Shadow",
    0xD19F: "Color",
    0xD1A0: "Sharpness",
    0xD1A1: "High ISO NR",
    0xD1A2: "Clarity",
    0xD1A3: "Lens mod. optimizer",
    0xD1A4: "Colour space",
    0xD1A5: "Live image size",
}


def hexs(v):
    if isinstance(v, int):
        return f"0x{v:04X}" if v >= 0 else str(v)
    if isinstance(v, list):
        return f"[{len(v)} items]" if len(v) > 12 else "[" + ", ".join(hexs(x) for x in v) + "]"
    return repr(v)


def out_dir():
    d = ROOT / "probe_output" / datetime.datetime.now().strftime("%Y%m%d_%H%M%S")
    d.mkdir(parents=True, exist_ok=True)
    return d


def pick_camera():
    devs = ptp.find_cameras()
    if not devs:
        sys.exit("No Fujifilm USB device found. Plug the camera in and switch it on.")
    if len(devs) > 1:
        print(f"{len(devs)} Fujifilm devices found; using the first.")
    return devs[0]


def open_camera(dev):
    try:
        return ptp.Camera(dev).__enter__()
    except ptp._usb().core.USBError as e:
        if e.errno == 16:
            sys.exit("The camera is busy: another program holds it (a FilmKit browser tab, "
                     "gvfs's gphoto2 monitor, darktable). Close that and try again.")
        if e.errno == 13:
            sys.exit("Permission denied opening the camera: the libgphoto2 udev rules "
                     "should allow this. Replug the camera and check `ls -l /dev/bus/usb/*/*`.")
        raise


# --- subcommands ---------------------------------------------------------------

def cmd_list(_args):
    devs = ptp.find_cameras()
    if not devs:
        print("No Fujifilm USB device found.")
        return
    for d in devs:
        classes = ptp.interface_classes(d)
        mode = ("PTP (RAW CONV./BACKUP RESTORE or tethering)" if 6 in classes
                else "mass storage (USB CARD READER)" if 8 in classes
                else f"unknown, interface classes {sorted(classes)}")
        name = ptp.KNOWN_PIDS.get(d.idProduct, "unknown model")
        print(f"bus {d.bus} dev {d.address}  0x{d.idVendor:04x}:0x{d.idProduct:04x}  {name}  mode: {mode}")


def cmd_info(_args):
    dev = pick_camera()
    out = out_dir()
    cam = open_camera(dev)
    try:
        raw = cam.device_info()
        (out / "device_info.bin").write_bytes(raw)
        info = ptp.parse_device_info(raw)
        (out / "device_info.json").write_text(json.dumps(info, indent=2))
        print(f"{info['manufacturer']} {info['model']}  firmware {info['device_version']}  "
              f"USB 0x{dev.idProduct:04x}")
        print(f"vendor extension 0x{info['vendor_extension_id']:X} "
              f"v{info['vendor_extension_version']}: {info['vendor_extension_desc']!r}")
        print(f"{len(info['operations'])} operations, {len(info['properties'])} properties advertised")
        print("operations:", " ".join(f"{o:04X}" for o in info["operations"]))

        props = {}
        for code in info["properties"]:
            rc, _, data = cam.prop_desc(code)
            entry = {"code": f"0x{code:04X}", "name": PROP_NAMES.get(code, ""), "rc": ptp.rc_name(rc)}
            if rc == ptp.RC_OK and data:
                entry["raw"] = data.hex()
                try:
                    entry.update({k: v for k, v in ptp.parse_prop_desc(data).items() if k != "code"})
                except ValueError as e:
                    entry["parse_error"] = str(e)
            else:
                # No description: read the bare value instead
                vrc, _, vdata = cam.prop_value(code)
                entry["value_rc"] = ptp.rc_name(vrc)
                if vdata is not None:
                    entry["value_raw"] = vdata.hex()
                    entry["value_guess"] = ptp.guess_value(vdata)
            props[f"0x{code:04X}"] = entry
        (out / "props.json").write_text(json.dumps(props, indent=2))

        print("\nFuji recipe and RAW-conversion properties:")
        for code in [0xD183, RAW_PROFILE] + list(range(SLOT_SELECT, 0xD1A6)):
            key = f"0x{code:04X}"
            e = props.get(key)
            if e is None:
                print(f"  {key}  {PROP_NAMES.get(code, ''):22} not advertised")
                continue
            if "datatype" not in e:
                print(f"  {key}  {e['name']:22} no desc; value {e.get('value_rc')}: {e.get('value_guess')}")
                continue
            cur = e.get("current")
            shown = f"{len(cur)} bytes" if code == RAW_PROFILE and isinstance(cur, list) else hexs(cur)
            rw = "rw" if e.get("writable") else "ro"
            extra = (f" range {hexs(e['range']['min'])}..{hexs(e['range']['max'])}" if "range" in e
                     else f" enum {hexs(e['enum'])}" if "enum" in e else "")
            print(f"  {key}  {e['name']:22} {rw} type 0x{e.get('datatype', 0):04X} = {shown}{extra}")

        rc, _, data = cam.prop_value(RAW_PROFILE)
        if data:
            (out / "d185_profile.bin").write_bytes(data)
            print(f"\n0xD185 profile value: {len(data)} bytes saved")
        else:
            print(f"\n0xD185 profile: {ptp.rc_name(rc)}")
    finally:
        cam.__exit__(None, None, None)
    print(f"\nSaved to {out}")


def cmd_slots(args):
    dev = pick_camera()
    out = out_dir()
    cam = open_camera(dev)
    slots = {}
    try:
        # The camera won't describe these properties, so the selector is
        # taken as u16 (as every protocol source documents it).
        dt = 4
        rc, _, data = cam.prop_value(SLOT_SELECT)
        if rc != ptp.RC_OK or not data or len(data) != 2:
            sys.exit(f"Cannot read slot select 0x{SLOT_SELECT:04X}: {ptp.rc_name(rc)} {data!r}")
        original = ptp.unpack_value(dt, data)
        print(f"slot selector currently {original}; reading C1..C{args.max}")

        try:
            for slot in range(1, args.max + 1):
                rc, _, _ = cam.set_prop(SLOT_SELECT, ptp.pack_typed(dt, slot))
                _, _, back = cam.prop_value(SLOT_SELECT)
                now = ptp.unpack_value(dt, back) if back else None
                if rc != ptp.RC_OK or now != slot:
                    print(f"C{slot}: select refused ({ptp.rc_name(rc)}, selector reads {now}); stopping")
                    break
                vals = {}
                for code in range(SLOT_FIRST, SLOT_LAST + 1):
                    rc, _, d = cam.prop_value(code)
                    vals[f"0x{code:04X}"] = {
                        "name": PROP_NAMES.get(code, ""),
                        "rc": ptp.rc_name(rc),
                        "raw": d.hex() if d is not None else None,
                        "value": ptp.guess_value(d) if rc == ptp.RC_OK and d is not None else None,
                    }
                slots[f"C{slot}"] = vals
                name = (vals[f"0x{SLOT_FIRST:04X}"]["value"] or {}).get("string")
                film = (vals["0xD192"]["value"] or {}).get("u16")
                print(f"C{slot}: name {name!r}  film {film}")
        finally:
            rc, _, _ = cam.set_prop(SLOT_SELECT, ptp.pack_typed(dt, original))
            _, _, back = cam.prop_value(SLOT_SELECT)
            restored = ptp.unpack_value(dt, back) if back else None
            print(f"slot selector restored to {restored} ({ptp.rc_name(rc)})"
                  + ("" if restored == original else "  WARNING: differs from original"))
    finally:
        cam.__exit__(None, None, None)
    (out / "slots.json").write_text(json.dumps(slots, indent=2))
    print(f"\nSaved to {out / 'slots.json'}")


def cmd_backup(_args):
    dev = pick_camera()
    out = out_dir()
    cam = open_camera(dev)
    try:
        rc, _, info = cam.transaction(ptp.OP_GET_OBJECT_INFO, [0], check=False)
        print(f"GetObjectInfo(0): {ptp.rc_name(rc)}" + (f", {len(info)} bytes" if info else ""))
        if info:
            (out / "backup_objectinfo.bin").write_bytes(info)
        rc, _, data = cam.transaction(ptp.OP_GET_OBJECT, [0], check=False, timeout=30000)
        print(f"GetObject(0): {ptp.rc_name(rc)}" + (f", {len(data)} bytes" if data else ""))
        if data:
            (out / "settings_backup.dat").write_bytes(data)
            print(f"magic {data[:16]!r}")
    finally:
        cam.__exit__(None, None, None)
    print(f"\nSaved to {out}")


def download_backup(cam, out):
    """Save the camera's settings backup; returns its size or exits."""
    cam.transaction(ptp.OP_GET_OBJECT_INFO, [0], check=False)
    rc, _, data = cam.transaction(ptp.OP_GET_OBJECT, [0], check=False, timeout=30000)
    if rc != ptp.RC_OK or not data or not data.startswith(b"FUJIFILMX-BACKUP"):
        sys.exit(f"Backup failed ({ptp.rc_name(rc)}); not writing anything.")
    (out / "settings_backup.dat").write_bytes(data)
    return len(data)


def read_slot_name(cam, slot):
    rc = cam.set_prop(SLOT_SELECT, ptp.pack_typed(4, slot))[0]
    _, _, back = cam.prop_value(SLOT_SELECT)
    if rc != ptp.RC_OK or not back or ptp.unpack_value(4, back) != slot:
        raise RuntimeError(f"could not select C{slot} ({ptp.rc_name(rc)})")
    rc, _, data = cam.prop_value(SLOT_FIRST)
    return Reader_string(data) if rc == ptp.RC_OK and data else None


def Reader_string(data):
    return ptp.Reader(data).string()


def cmd_rename(args):
    """Rename custom slots: backup first, write the name, read it back."""
    pairs = []
    for item in args.names:
        slot, _, name = item.partition("=")
        if not slot.upper().startswith("C") or not slot[1:].isdigit() or not name:
            sys.exit(f"Use C<n>=NAME, got {item!r}")
        pairs.append((int(slot[1:]), name))

    dev = pick_camera()
    out = out_dir()
    cam = open_camera(dev)
    log = {}
    try:
        size = download_backup(cam, out)
        print(f"backup saved first: {size} bytes in {out}")
        _, _, back = cam.prop_value(SLOT_SELECT)
        original = ptp.unpack_value(4, back)
        try:
            for slot, name in pairs:
                before = read_slot_name(cam, slot)
                if args.dry_run:
                    print(f"C{slot}: {before!r} -> {name!r} (dry run, nothing written)")
                    continue
                rc, _, _ = cam.set_prop(SLOT_FIRST, ptp.pack_string(name))
                time.sleep(0.05)
                _, _, data = cam.prop_value(SLOT_FIRST)
                after = Reader_string(data) if data else None
                ok = rc == ptp.RC_OK and after == name
                log[f"C{slot}"] = {"before": before, "wanted": name, "rc": ptp.rc_name(rc), "after": after}
                print(f"C{slot}: {before!r} -> {after!r}  write {ptp.rc_name(rc)}"
                      + ("  verified" if ok else "  MISMATCH"))
        finally:
            rc = cam.set_prop(SLOT_SELECT, ptp.pack_typed(4, original))[0]
            _, _, back = cam.prop_value(SLOT_SELECT)
            restored = ptp.unpack_value(4, back) if back else None
            print(f"slot selector restored to {restored} ({ptp.rc_name(rc)})"
                  + ("" if restored == original else "  WARNING: differs from original"))
    finally:
        cam.__exit__(None, None, None)
    (out / "rename.json").write_text(json.dumps(log, indent=2))


# D185 cell meanings on the bodies zgrimz documents (06-conversion-profile.md);
# the X-S10's are to be confirmed.
PROFILE_CELLS = {
    1: "shooting condition", 2: "file type", 3: "image size", 4: "image quality",
    5: "exposure bias x1000", 6: "dynamic range %", 7: "D-range priority", 8: "film simulation",
    9: "grain", 10: "color chrome", 11: "WB source (1 as shot)", 12: "WB mode", 13: "WB shift R",
    14: "WB shift B", 15: "kelvin", 16: "highlight x10", 17: "shadow x10", 18: "color x10",
    19: "sharpness x10", 20: "high ISO NR code", 21: "lens modulation opt.", 22: "color space",
    23: "mono warm/cool x10", 24: "smooth skin", 25: "chrome FX blue", 26: "mono magenta/green x10",
    27: "clarity x10", 28: "reserved", 29: "host-write only",
}


def object_handles(cam):
    rc, _, data = cam.transaction(ptp.OP_GET_OBJECT_HANDLES, [0xFFFFFFFF, 0, 0], check=False)
    return ptp.Reader(data).u32_array() if rc == ptp.RC_OK and data else []


def cmd_convert(args):
    raf = pathlib.Path(args.raf)
    data = raf.read_bytes()
    if not data.startswith(b"FUJIFILMCCD-RAW"):
        sys.exit(f"{raf} is not a Fujifilm RAF")
    dev = pick_camera()
    out = out_dir()
    cam = open_camera(dev)
    try:
        before = set(object_handles(cam))
        print(f"objects listed before: {len(before)}")

        # 1. Upload: object info, then the file.
        cam.transaction(ptp.OP_FUJI_SEND_OBJECT_INFO, [0, 0, 0], data_out=ptp.raf_object_info(len(data)))
        t = time.time()
        cam.transaction(ptp.OP_FUJI_SEND_OBJECT, [], data_out=data, timeout=180000)
        print(f"uploaded {len(data):,} bytes in {time.time() - t:.1f} s")

        # 2. The camera's conversion profile for this RAF.
        rc, _, profile = cam.prop_value(RAW_PROFILE)
        if rc != ptp.RC_OK or not profile:
            sys.exit(f"D185 read: {ptp.rc_name(rc)} (is the RAF from this camera?)")
        (out / "profile_read.bin").write_bytes(profile)
        count = struct.unpack_from("<H", profile, 0)[0]
        iop = ptp.Reader(profile[2:]).string()
        cells = ptp.profile_cells(profile)
        print(f"D185: {len(profile)} bytes, numParams {count}, IOPCode {iop!r}, {len(cells)} cells")
        for i, v in enumerate(cells):
            print(f"  cell {i:2}  {v:>8}  {PROFILE_CELLS.get(i, '')}")
        (out / "profile_read.json").write_text(json.dumps(
            {"length": len(profile), "numParams": count, "iopcode": iop, "cells": cells}, indent=2))
        if not args.convert:
            print("\nNo conversion asked for (--convert).")
            return

        # 3. The profile back, with any cells asked for changed, then start:
        # 1 = full size, 0 = reduced.
        patched = bytearray(profile)
        for item in args.set:
            cell, value = (int(x, 0) for x in item.split("="))
            if not 0 <= cell < len(cells):
                sys.exit(f"cell {cell} isn't in this {len(cells)}-cell profile")
            struct.pack_into("<i", patched, 0x1FD + 4 * cell, value)
            print(f"cell {cell} ({PROFILE_CELLS.get(cell, '?')}): {cells[cell]} -> {value}")
        rc = cam.set_prop(RAW_PROFILE, bytes(patched))[0]
        print(f"D185 write: {ptp.rc_name(rc)}")
        rc2, _, back = cam.prop_value(RAW_PROFILE)
        print("D185 read back " + ("matches" if back == bytes(patched) else f"differs ({ptp.rc_name(rc2)})"))
        if rc != ptp.RC_OK:
            sys.exit("not starting a conversion")
        rc = cam.set_prop(0xD183, ptp.pack_typed(4, 0 if args.half else 1))[0]
        print(f"D183 start: {ptp.rc_name(rc)}")
        if rc != ptp.RC_OK:
            sys.exit("conversion refused")

        # 4. Wait for a new JPEG. The X-S10 also lists the uploaded RAF
        # (FUP_FILE.dat, 0xF802) as an object; that one is left alone.
        t = time.time()
        handle, meta = None, {}
        while time.time() - t < 60 and handle is None:
            time.sleep(1)
            for h in object_handles(cam):
                if h in before:
                    continue
                rc, _, info = cam.transaction(ptp.OP_GET_OBJECT_INFO, [h], check=False)
                m = ptp.parse_object_info(info) if rc == ptp.RC_OK and info else {}
                if m.get("format") == ptp.FORMAT_JPEG:
                    handle, meta = h, m
                    break
                before.add(h)
        if handle is None:
            sys.exit("no result after 60 s; not re-triggering (see docs/research.md)")
        print(f"result after {time.time() - t:.1f} s: handle 0x{handle:08X} {meta}")
        rc, _, jpeg = cam.transaction(ptp.OP_GET_OBJECT, [handle], check=False, timeout=60000)
        if rc != ptp.RC_OK or not jpeg or len(jpeg) != meta["size"] or not jpeg.startswith(b"\xff\xd8"):
            sys.exit(f"download failed or incomplete ({ptp.rc_name(rc)}); leaving it on the camera")
        tag = "".join("_c" + s.replace("=", "-") for s in args.set)
        name = raf.stem + tag + ("_half" if args.half else "") + "_camera.jpg"
        (out / name).write_bytes(jpeg)
        print(f"saved {name}, {len(jpeg):,} bytes")
        # Only the conversion output: new since we started, a JPEG, downloaded whole.
        rc = cam.transaction(ptp.OP_DELETE_OBJECT, [handle], check=False)[0]
        print(f"delete conversion output: {ptp.rc_name(rc)}")
    finally:
        cam.__exit__(None, None, None)
        print(f"\nSaved to {out}")


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    sub = p.add_subparsers(dest="cmd", required=True)
    sub.add_parser("list")
    sub.add_parser("info")
    s = sub.add_parser("slots")
    s.add_argument("--max", type=int, default=7, help="highest slot to try (default 7)")
    sub.add_parser("backup")
    r = sub.add_parser("rename", help="rename slots, e.g. C3='BIRD SINGLE'")
    r.add_argument("names", nargs="+", metavar="C<n>=NAME")
    r.add_argument("--dry-run", action="store_true", help="back up and show, write nothing")
    c = sub.add_parser("convert", help="upload a RAF, read its conversion profile (D185)")
    c.add_argument("raf")
    c.add_argument("--convert", action="store_true", help="also convert with the profile as read")
    c.add_argument("--half", action="store_true", help="reduced size (D183 = 0)")
    c.add_argument("--set", action="append", default=[], metavar="CELL=VALUE",
                   help="change a profile cell before converting, e.g. 8=12 (Acros)")
    args = p.parse_args()
    {"list": cmd_list, "info": cmd_info, "slots": cmd_slots, "backup": cmd_backup,
     "rename": cmd_rename, "convert": cmd_convert}[args.cmd](args)


if __name__ == "__main__":
    main()
