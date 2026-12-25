#!/usr/bin/env python3
"""List every object the camera offers, with its ObjectInfo. Read-only."""
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import probe  # noqa: E402
import ptp  # noqa: E402

cam = probe.open_camera(probe.pick_camera())
try:
    for handle in probe.object_handles(cam):
        rc, _, info = cam.transaction(ptp.OP_GET_OBJECT_INFO, [handle], check=False)
        meta = ptp.parse_object_info(info) if rc == ptp.RC_OK and info else ptp.rc_name(rc)
        print(f"0x{handle:08X} {meta}")
finally:
    cam.__exit__(None, None, None)
