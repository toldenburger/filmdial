#!/usr/bin/env python3
"""Download one conversion result by handle, then delete it from the camera,
but only if it is a JPEG that downloaded whole.

  fetch_result.py <handle> <output.jpg>
"""
import pathlib
import sys

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent))
import probe  # noqa: E402
import ptp  # noqa: E402

handle, target = int(sys.argv[1], 0), pathlib.Path(sys.argv[2])
cam = probe.open_camera(probe.pick_camera())
try:
    rc, _, info = cam.transaction(ptp.OP_GET_OBJECT_INFO, [handle], check=False)
    meta = ptp.parse_object_info(info) if rc == ptp.RC_OK and info else {}
    print(f"0x{handle:08X} {meta}")
    if meta.get("format") != ptp.FORMAT_JPEG:
        sys.exit("not a JPEG; leaving it alone")
    rc, _, jpeg = cam.transaction(ptp.OP_GET_OBJECT, [handle], check=False, timeout=60000)
    if rc != ptp.RC_OK or not jpeg or len(jpeg) != meta["size"] or not jpeg.startswith(b"\xff\xd8"):
        sys.exit(f"download incomplete ({ptp.rc_name(rc)}); leaving it on the camera")
    target.write_bytes(jpeg)
    print(f"saved {target}, {len(jpeg):,} bytes")
    rc = cam.transaction(ptp.OP_DELETE_OBJECT, [handle], check=False)[0]
    print(f"delete conversion output: {ptp.rc_name(rc)}")
finally:
    cam.__exit__(None, None, None)
