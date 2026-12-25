"""Minimal PTP-over-USB transport and parsers for Fujifilm X cameras.

Only what the probe needs: open a session, run a transaction, and decode
DeviceInfo and DevicePropDesc. Protocol notes are in docs/research.md.
"""
import struct

FUJI_VID = 0x04CB
KNOWN_PIDS = {0x02EA: "X-S10"}  # from libgphoto2 2.5.34's camera list

# Standard PTP operation codes
OP_GET_DEVICE_INFO = 0x1001
OP_OPEN_SESSION = 0x1002
OP_CLOSE_SESSION = 0x1003
OP_GET_OBJECT_HANDLES = 0x1007
OP_GET_OBJECT_INFO = 0x1008
OP_GET_OBJECT = 0x1009
OP_DELETE_OBJECT = 0x100B
OP_GET_DEVICE_PROP_DESC = 0x1014
OP_GET_DEVICE_PROP_VALUE = 0x1015
OP_SET_DEVICE_PROP_VALUE = 0x1016
# Fujifilm's own upload pair for RAW conversion (docs/research.md)
OP_FUJI_SEND_OBJECT_INFO = 0x900C
OP_FUJI_SEND_OBJECT = 0x900D
FORMAT_RAF = 0xF802
FORMAT_JPEG = 0x3801


def parse_object_info(data):
    """The fields of a PTP ObjectInfo the probe needs."""
    r = Reader(data)
    storage, fmt, _prot, size = r.u32(), r.u16(), r.u16(), r.u32()
    r.u16(), r.u32(), r.u32(), r.u32(), r.u32(), r.u32(), r.u32()  # thumbnail and image size
    parent, _assoc, _desc, _seq = r.u32(), r.u16(), r.u32(), r.u32()
    return {"storage": storage, "format": fmt, "size": size, "parent": parent, "name": r.string()}


def raf_object_info(size):
    """The ObjectInfo X RAW Studio sends before a RAF (format 0xF802 or the
    camera ignores the upload)."""
    head = struct.pack("<IHHIHIIIIIIIHII", 0, FORMAT_RAF, 0, size, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0, 0)
    return head + pack_string("FUP_FILE.dat") + b"\0\0\0"


def profile_cells(profile):
    """D185 conversion profile: int32 cells from offset 0x1FD (zgrimz 06)."""
    count = (len(profile) - 0x1FD) // 4
    return list(struct.unpack_from(f"<{count}i", profile, 0x1FD)) if count > 0 else []

# Container types
CT_COMMAND, CT_DATA, CT_RESPONSE, CT_EVENT = 1, 2, 3, 4

RC_OK = 0x2001
RC_SESSION_ALREADY_OPEN = 0x201E
RC_NAMES = {
    0x2001: "OK",
    0x2002: "GeneralError",
    0x2003: "SessionNotOpen",
    0x2005: "OperationNotSupported",
    0x2009: "InvalidObjectHandle",
    0x200A: "DevicePropNotSupported",
    0x200F: "AccessDenied",
    0x2019: "DeviceBusy",
    0x201C: "InvalidDevicePropValue",
    0x201E: "SessionAlreadyOpen",
}

READ_CHUNK = 0x10000  # a multiple of every USB max packet size
WRITE_CHUNK = 0x100000  # 1 MiB, also a multiple of every max packet size


def rc_name(code):
    return RC_NAMES.get(code, f"0x{code:04X}")


class PTPError(Exception):
    def __init__(self, op, code):
        super().__init__(f"operation 0x{op:04X} failed: {rc_name(code)}")
        self.op = op
        self.code = code


# --- parsing -----------------------------------------------------------------

SCALAR = {1: "b", 2: "B", 3: "h", 4: "H", 5: "i", 6: "I", 7: "q", 8: "Q"}
TYPE_STRING = 0xFFFF


class Reader:
    """Reads little-endian PTP values from a bytes buffer."""

    def __init__(self, data):
        self.data = bytes(data)
        self.pos = 0

    def unpack(self, fmt):
        size = struct.calcsize("<" + fmt)
        if self.pos + size > len(self.data):
            raise ValueError(f"buffer ends at {len(self.data)}, need {self.pos + size}")
        (value,) = struct.unpack_from("<" + fmt, self.data, self.pos)
        self.pos += size
        return value

    def u8(self):
        return self.unpack("B")

    def u16(self):
        return self.unpack("H")

    def u32(self):
        return self.unpack("I")

    def string(self):
        """PTP string: u8 char count (including NUL), then UTF-16LE."""
        count = self.u8()
        if count == 0:
            return ""
        raw = self.data[self.pos:self.pos + 2 * count]
        if len(raw) < 2 * count:
            raise ValueError("string runs past end of buffer")
        self.pos += 2 * count
        return raw.decode("utf-16-le").rstrip("\x00")

    def u16_array(self):
        return [self.u16() for _ in range(self.u32())]

    def u32_array(self):
        return [self.u32() for _ in range(self.u32())]

    def typed(self, datatype):
        if datatype in SCALAR:
            return self.unpack(SCALAR[datatype])
        if 0x4001 <= datatype <= 0x4008:
            fmt = SCALAR[datatype - 0x4000]
            return [self.unpack(fmt) for _ in range(self.u32())]
        if datatype == TYPE_STRING:
            return self.string()
        raise ValueError(f"unsupported datatype 0x{datatype:04X}")


def parse_device_info(data):
    r = Reader(data)
    return {
        "standard_version": r.u16(),
        "vendor_extension_id": r.u32(),
        "vendor_extension_version": r.u16(),
        "vendor_extension_desc": r.string(),
        "functional_mode": r.u16(),
        "operations": r.u16_array(),
        "events": r.u16_array(),
        "properties": r.u16_array(),
        "capture_formats": r.u16_array(),
        "image_formats": r.u16_array(),
        "manufacturer": r.string(),
        "model": r.string(),
        "device_version": r.string(),
        "serial_number": r.string(),
    }


def parse_prop_desc(data):
    r = Reader(data)
    desc = {"code": r.u16(), "datatype": r.u16(), "writable": r.u8() == 1}
    dt = desc["datatype"]
    desc["default"] = r.typed(dt)
    desc["current"] = r.typed(dt)
    form = r.u8() if r.pos < len(r.data) else 0
    if form == 1:
        desc["range"] = {"min": r.typed(dt), "max": r.typed(dt), "step": r.typed(dt)}
    elif form == 2:
        desc["enum"] = [r.typed(dt) for _ in range(r.u16())]
    return desc


def pack_typed(datatype, value):
    if datatype in SCALAR:
        return struct.pack("<" + SCALAR[datatype], value)
    raise ValueError(f"cannot pack datatype 0x{datatype:04X}")


def pack_string(text):
    """PTP string: u8 char count (including NUL), then UTF-16LE with NUL."""
    if not text:
        return b"\x00"
    if len(text) > 254:
        raise ValueError("PTP strings hold at most 254 characters")
    return bytes([len(text) + 1]) + (text + "\x00").encode("utf-16-le")


def unpack_value(datatype, data):
    """Decode a GetDevicePropValue payload."""
    return Reader(data).typed(datatype)


def guess_value(data):
    """Decode a property value whose datatype the camera won't describe.

    Fuji answers GetDevicePropDesc with DevicePropNotSupported for its slot
    properties but still returns their values, so guess from the length:
    2 bytes = 16-bit, 4 bytes = 32-bit, u8 count + UTF-16LE = string.
    """
    if len(data) == 2:
        u = struct.unpack("<H", data)[0]
        return {"u16": u, "i16": struct.unpack("<h", data)[0]}
    if len(data) == 4:
        return {"u32": struct.unpack("<I", data)[0], "i32": struct.unpack("<i", data)[0]}
    if data and len(data) == 1 + 2 * data[0] and data[-2:] == b"\x00\x00":
        return {"string": Reader(data).string()}
    if data == b"\x00":
        return {"string": ""}
    return {"hex": data.hex()}


# --- transport ---------------------------------------------------------------

def _usb():
    import usb.core
    import usb.util
    return usb


def find_cameras():
    """All Fujifilm USB devices, whatever mode they are in."""
    usb = _usb()
    return list(usb.core.find(find_all=True, idVendor=FUJI_VID) or [])


def interface_classes(dev):
    return {intf.bInterfaceClass for cfg in dev for intf in cfg}


class Camera:
    """A PTP session with one camera. Use as a context manager."""

    def __init__(self, dev, log=print):
        self.usb = _usb()
        self.dev = dev
        self.log = log
        self.tid = 0
        self.intf = None

    def __enter__(self):
        usb, dev = self.usb, self.dev
        try:
            cfg = dev.get_active_configuration()
        except usb.core.USBError:
            dev.set_configuration()
            cfg = dev.get_active_configuration()
        intf = next((i for i in cfg if i.bInterfaceClass == 6), None)
        if intf is None:
            raise RuntimeError("no PTP (still image) interface: is the camera in "
                               "USB RAW CONV./BACKUP RESTORE mode?")
        if dev.is_kernel_driver_active(intf.bInterfaceNumber):
            dev.detach_kernel_driver(intf.bInterfaceNumber)
        usb.util.claim_interface(dev, intf.bInterfaceNumber)
        self.intf = intf

        def ep(direction, kind):
            return usb.util.find_descriptor(intf, custom_match=lambda e:
                usb.util.endpoint_direction(e.bEndpointAddress) == direction
                and usb.util.endpoint_type(e.bmAttributes) == kind)

        self.ep_out = ep(usb.util.ENDPOINT_OUT, usb.util.ENDPOINT_TYPE_BULK)
        self.ep_in = ep(usb.util.ENDPOINT_IN, usb.util.ENDPOINT_TYPE_BULK)
        self.open_session()
        return self

    def __exit__(self, *exc):
        try:
            self.transaction(OP_CLOSE_SESSION, check=False)
        except Exception as e:  # closing is best effort
            self.log(f"close session: {e}")
        self.usb.util.release_interface(self.dev, self.intf.bInterfaceNumber)
        self.usb.util.dispose_resources(self.dev)

    def open_session(self):
        code, _, _ = self.transaction(OP_OPEN_SESSION, [1], check=False, new_session=True)
        if code == RC_SESSION_ALREADY_OPEN:
            self.log("session was already open; closing and reopening")
            self.transaction(OP_CLOSE_SESSION, check=False)
            code, _, _ = self.transaction(OP_OPEN_SESSION, [1], check=False, new_session=True)
        if code != RC_OK:
            raise PTPError(OP_OPEN_SESSION, code)

    def transaction(self, op, params=(), data_out=None, check=True,
                    timeout=10000, new_session=False):
        """One PTP transaction: command, optional data phase, response."""
        self.tid = 0 if new_session else self.tid + 1
        tid = self.tid
        cmd = struct.pack("<IHHI", 12 + 4 * len(params), CT_COMMAND, op, tid)
        cmd += b"".join(struct.pack("<I", p) for p in params)
        self.ep_out.write(cmd, timeout)
        if data_out is not None:
            pkt = struct.pack("<IHHI", 12 + len(data_out), CT_DATA, op, tid) + bytes(data_out)
            # In pieces: the kernel refuses one transfer over its usbfs
            # buffer limit (16 MB by default), and a RAF is ~58 MB. The
            # camera reads one stream, ended by the container's length.
            for start in range(0, len(pkt), WRITE_CHUNK):
                self.ep_out.write(pkt[start:start + WRITE_CHUNK], timeout)
            if len(pkt) % self.ep_out.wMaxPacketSize == 0:
                self.ep_out.write(b"", timeout)  # zero-length packet ends the transfer
        data_in = None
        while True:
            ctype, code, body = self._read_container(timeout)
            if ctype == CT_DATA:
                data_in = body
            elif ctype == CT_RESPONSE:
                n = len(body) // 4
                rparams = struct.unpack(f"<{n}I", body[:4 * n])
                if check and code != RC_OK:
                    raise PTPError(op, code)
                return code, rparams, data_in

    def _read_container(self, timeout):
        buf = bytes(self.ep_in.read(READ_CHUNK, timeout))
        while len(buf) == 0:  # stray zero-length packet from the previous transfer
            buf = bytes(self.ep_in.read(READ_CHUNK, timeout))
        length, ctype, code, _tid = struct.unpack_from("<IHHI", buf)
        while len(buf) < length:
            buf += bytes(self.ep_in.read(READ_CHUNK, timeout))
        return ctype, code, buf[12:length]

    # Convenience wrappers (return the response code instead of raising)
    def device_info(self):
        _, _, data = self.transaction(OP_GET_DEVICE_INFO)
        return data

    def prop_desc(self, prop):
        return self.transaction(OP_GET_DEVICE_PROP_DESC, [prop], check=False)

    def prop_value(self, prop):
        return self.transaction(OP_GET_DEVICE_PROP_VALUE, [prop], check=False)

    def set_prop(self, prop, payload):
        return self.transaction(OP_SET_DEVICE_PROP_VALUE, [prop], data_out=payload, check=False)
