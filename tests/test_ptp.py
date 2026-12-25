"""Tests for the PTP parsers and container reader, with synthetic bytes."""
import pathlib
import struct
import sys
import unittest

sys.path.insert(0, str(pathlib.Path(__file__).resolve().parent.parent / "tools"))
import ptp  # noqa: E402


def pstr(s):
    if not s:
        return b"\x00"
    enc = (s + "\x00").encode("utf-16-le")
    return bytes([len(s) + 1]) + enc


def u16arr(vals):
    return struct.pack("<I", len(vals)) + b"".join(struct.pack("<H", v) for v in vals)


class ParseTests(unittest.TestCase):
    def test_device_info(self):
        data = (struct.pack("<HIH", 100, 0x0E, 100) + pstr("fujifilm.co.jp: 1.0;")
                + struct.pack("<H", 0) + u16arr([0x1001, 0x900C]) + u16arr([])
                + u16arr([0xD18C, 0xD185]) + u16arr([]) + u16arr([0x3801])
                + pstr("FUJIFILM") + pstr("X-S10") + pstr("3.01") + pstr("ABC123"))
        info = ptp.parse_device_info(data)
        self.assertEqual(info["model"], "X-S10")
        self.assertEqual(info["operations"], [0x1001, 0x900C])
        self.assertEqual(info["properties"], [0xD18C, 0xD185])
        self.assertEqual(info["serial_number"], "ABC123")

    def test_prop_desc_u16_range(self):
        data = struct.pack("<HHB", 0xD18C, 4, 1) + struct.pack("<HH", 1, 3) + b"\x01" + struct.pack("<HHH", 1, 7, 1)
        d = ptp.parse_prop_desc(data)
        self.assertEqual((d["code"], d["datatype"], d["writable"], d["current"]), (0xD18C, 4, True, 3))
        self.assertEqual(d["range"], {"min": 1, "max": 7, "step": 1})

    def test_prop_desc_i16_enum(self):
        data = (struct.pack("<HHB", 0xD19D, 3, 1) + struct.pack("<hh", 0, -20) + b"\x02"
                + struct.pack("<H", 3) + struct.pack("<hhh", -20, 0, 40))
        d = ptp.parse_prop_desc(data)
        self.assertEqual(d["current"], -20)
        self.assertEqual(d["enum"], [-20, 0, 40])

    def test_prop_desc_string(self):
        data = struct.pack("<HHB", 0xD18D, 0xFFFF, 1) + b"\x00" + pstr("CHROME") + b"\x00"
        d = ptp.parse_prop_desc(data)
        self.assertEqual((d["default"], d["current"]), ("", "CHROME"))

    def test_prop_desc_u8_array(self):
        blob = bytes(range(10))
        arr = struct.pack("<I", len(blob)) + blob
        data = struct.pack("<HHB", 0xD185, 0x4002, 1) + arr + arr + b"\x00"
        self.assertEqual(ptp.parse_prop_desc(data)["current"], list(blob))

    def test_truncated_raises(self):
        with self.assertRaises(ValueError):
            ptp.parse_prop_desc(struct.pack("<HHB", 0xD18C, 4, 1) + b"\x01")

    def test_guess_value(self):
        self.assertEqual(ptp.guess_value(struct.pack("<h", -40))["i16"], -40)
        self.assertEqual(ptp.guess_value(pstr("DAYDREAM")), {"string": "DAYDREAM"})
        self.assertEqual(ptp.guess_value(b"\x00"), {"string": ""})
        self.assertEqual(ptp.guess_value(b"\x01\x02\x03"), {"hex": "010203"})

    def test_pack_string_roundtrip(self):
        self.assertEqual(ptp.pack_string("BIRD SINGLE"), pstr("BIRD SINGLE"))
        self.assertEqual(ptp.Reader(ptp.pack_string("BIRD SINGLE")).string(), "BIRD SINGLE")
        self.assertEqual(ptp.pack_string(""), b"\x00")

    def test_pack_roundtrip(self):
        self.assertEqual(ptp.unpack_value(4, ptp.pack_typed(4, 5)), 5)
        self.assertEqual(ptp.unpack_value(3, ptp.pack_typed(3, -40)), -40)


class FakeEndpoint:
    def __init__(self, chunks=(), mps=512):
        self.chunks = list(chunks)
        self.written = []
        self.wMaxPacketSize = mps

    def read(self, size, timeout):
        return self.chunks.pop(0)

    def write(self, data, timeout):
        self.written.append(bytes(data))


def container(ctype, code, tid, payload=b""):
    return struct.pack("<IHHI", 12 + len(payload), ctype, code, tid) + payload


class TransportTests(unittest.TestCase):
    def make_cam(self, chunks):
        cam = ptp.Camera.__new__(ptp.Camera)
        cam.tid, cam.log = 0, print
        cam.ep_in, cam.ep_out = FakeEndpoint(chunks), FakeEndpoint()
        return cam

    def test_data_in_split_over_reads_with_zlp(self):
        payload = bytes(range(256)) * 300  # 76,800 bytes, larger than one read
        whole = container(ptp.CT_DATA, 0x1009, 1, payload)
        chunks = [whole[:0x10000], whole[0x10000:], b"", container(ptp.CT_RESPONSE, 0x2001, 1)]
        cam = self.make_cam(chunks)
        code, params, data = cam.transaction(ptp.OP_GET_OBJECT, [0])
        self.assertEqual(code, ptp.RC_OK)
        self.assertEqual(data, payload)
        self.assertEqual(cam.ep_out.written[0], struct.pack("<IHHII", 16, 1, 0x1009, 1, 0))

    def test_data_out_adds_zlp_on_packet_boundary(self):
        cam = self.make_cam([container(ptp.CT_RESPONSE, 0x2001, 1)])
        cam.transaction(ptp.OP_SET_DEVICE_PROP_VALUE, [0xD18C], data_out=b"\x00" * 500)
        self.assertEqual(len(cam.ep_out.written[1]), 512)
        self.assertEqual(cam.ep_out.written[2], b"")

    def test_error_response_raises(self):
        cam = self.make_cam([container(ptp.CT_RESPONSE, 0x200A, 1)])
        with self.assertRaises(ptp.PTPError):
            cam.transaction(ptp.OP_GET_DEVICE_PROP_DESC, [0xD1A5])


class ConversionHelpers(unittest.TestCase):
    def test_raf_object_info_round_trips(self):
        info = ptp.parse_object_info(ptp.raf_object_info(57840960))
        self.assertEqual(info["format"], ptp.FORMAT_RAF)
        self.assertEqual(info["size"], 57840960)
        self.assertEqual(info["name"], "FUP_FILE.dat")

    def test_profile_cells_start_at_0x1fd(self):
        # A 605-byte X-T30-sized profile: 24 cells from the odd offset 0x1FD.
        profile = bytearray(605)
        struct.pack_into("<H", profile, 0, 24)
        struct.pack_into("<i", profile, 0x1FD + 8 * 4, 17)   # film simulation
        struct.pack_into("<i", profile, 0x1FD + 16 * 4, -10)  # highlight
        cells = ptp.profile_cells(bytes(profile))
        self.assertEqual(len(cells), 24)
        self.assertEqual(cells[8], 17)
        self.assertEqual(cells[16], -10)


if __name__ == "__main__":
    unittest.main()
