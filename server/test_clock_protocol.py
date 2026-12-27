"""Точные байты, границы, CRC и UTF-8 бинарного протокола."""
import unittest

import clock_protocol as p


class FrameTests(unittest.TestCase):
    def test_exact_header_vector(self):
        data = p.pack_value(p.FrameType.ERROR, 1, 2, seq=3,
                            revision=0x11223344, last=True)
        self.assertEqual(
            data.hex(),
            "44434c4b010101000300443322110400555528c201000200",
        )
        self.assertEqual(len(data), 24)
        frame = p.parse_frame(data)
        self.assertEqual(frame.frame_type, p.FrameType.ERROR)
        self.assertEqual((frame.seq, frame.revision), (3, 0x11223344))
        self.assertTrue(frame.last)
        self.assertEqual(p.unpack_value(frame.payload), (1, 2))

    def test_payload_boundaries(self):
        ok = p.pack_frame(p.FrameType.BLOB_CHUNK, bytes(p.MAX_PAYLOAD))
        self.assertEqual(len(ok), p.MAX_FRAME_SIZE)
        self.assertEqual(len(p.parse_frame(ok).payload), p.MAX_PAYLOAD)
        with self.assertRaises(p.FrameError):
            p.pack_frame(p.FrameType.BLOB_CHUNK, bytes(p.MAX_PAYLOAD + 1))
        with self.assertRaises(p.FrameError):
            p.pack_frame(0x7F, b"")
        with self.assertRaises(p.FrameError):
            p.pack_frame(p.FrameType.RESULT, b"", seq=0x10000)
        with self.assertRaises(p.FrameError):
            p.pack_frame(p.FrameType.RESULT, b"", revision=0x100000000)

    def test_corruption_every_section(self):
        data = p.pack_frame(p.FrameType.CLOCK, b"\x01\x02\x03", seq=0,
                            revision=7, last=True)
        for i in range(len(data)):
            broken = bytearray(data)
            broken[i] ^= 0x01
            with self.assertRaises(p.FrameError, msg=f"байт {i}"):
                p.parse_frame(bytes(broken))

    def test_length_magic_version_flags(self):
        data = p.pack_frame(p.FrameType.RESULT, b"\x00\x00\x00\x00", last=True)
        with self.assertRaises(p.FrameError):
            p.parse_frame(data[:-1])
        with self.assertRaises(p.FrameError):
            p.parse_frame(data + b"\x00")
        bad = bytearray(data)
        bad[0:4] = b"XXXX"
        with self.assertRaises(p.FrameError):
            p.parse_frame(bytes(bad))
        bad = bytearray(data)
        bad[4] = 2
        with self.assertRaises(p.FrameError):
            p.parse_frame(bytes(bad))
        bad = bytearray(data)
        bad[6:8] = b"\x02\x00"
        with self.assertRaises(p.FrameError):
            p.parse_frame(bytes(bad))

    def test_response_sequence_revision_last(self):
        a = p.pack_frame(p.FrameType.HISTORY_META, bytes(12), seq=0,
                         revision=99)
        no_last = p.pack_frame(p.FrameType.HISTORY_POINTS, bytes(8), seq=1,
                               revision=99)
        b = p.pack_frame(p.FrameType.HISTORY_POINTS, bytes(8), seq=1,
                         revision=99, last=True)
        frames = p.parse_response(a + b)
        self.assertEqual([f.seq for f in frames], [0, 1])
        self.assertEqual(p.parse_response(a + no_last, require_last=False)[1].seq, 1)
        with self.assertRaises(p.FrameError):
            p.parse_response(a + no_last, require_last=True)
        skipped = p.pack_frame(p.FrameType.HISTORY_POINTS, bytes(8), seq=2,
                               revision=99, last=True)
        with self.assertRaises(p.FrameError):
            p.parse_response(a + skipped)
        other = p.pack_frame(p.FrameType.HISTORY_POINTS, bytes(8), seq=1,
                             revision=100, last=True)
        with self.assertRaises(p.FrameError):
            p.parse_response(a + other)
        early_last = p.pack_frame(p.FrameType.HISTORY_META, bytes(12), seq=0,
                                  revision=99, last=True)
        with self.assertRaises(p.FrameError):
            p.parse_response(early_last + b)
        truncated = a + b[:-3]
        with self.assertRaises(p.FrameError):
            p.parse_response(truncated)
        with self.assertRaises(p.FrameError):
            p.parse_response(b"")

    def test_value_errors(self):
        with self.assertRaises(p.FrameError):
            p.unpack_value(b"\x00")
        with self.assertRaises(p.FrameError):
            p.pack_value(p.FrameType.ERROR, -1)
        with self.assertRaises(p.FrameError):
            p.pack_value(p.FrameType.ERROR, 1, 0x10000)

    def test_utf8_chunks_do_not_split_characters(self):
        text = "Привет, мир! 🌍 Ñandú — «ёлка»\nстрока"
        for limit in (4, 5, 7, 16, 100):
            chunks = p.split_utf8_bytes(text, limit)
            self.assertEqual(b"".join(chunks).decode("utf-8"), text)
            for chunk in chunks:
                self.assertLessEqual(len(chunk), limit)
                chunk.decode("utf-8")
            if len(chunks) > 1:
                self.assertTrue(len(chunks[-1]) >= 1)
        self.assertEqual(p.split_utf8_bytes("", 10), [])
        with self.assertRaises(ValueError):
            p.split_utf8_bytes("abc", 3)

    def test_fit_utf8_bytes(self):
        out = p.fit_utf8_bytes("Привет", 8)
        self.assertEqual(len(out), 8)
        self.assertTrue(out.endswith(b"\0"))
        out.decode("utf-8")
        self.assertEqual(p.fit_utf8_bytes("", 5), b"\0" * 5)
        self.assertEqual(p.fit_utf8_bytes("abcd", 5), b"abcd\0")
        with self.assertRaises(ValueError):
            p.fit_utf8_bytes("x", 0)

    def test_truncate_utf8_bytes(self):
        self.assertEqual(p.truncate_utf8_bytes("Привет", 100), "Привет".encode("utf-8"))
        self.assertEqual(p.truncate_utf8_bytes("Привет", 2), "П".encode("utf-8"))
        self.assertEqual(p.truncate_utf8_bytes("Привет", 1), b"")
        self.assertEqual(p.truncate_utf8_bytes("🌍a", 4), "🌍".encode("utf-8"))
        self.assertEqual(p.truncate_utf8_bytes("abc", 0), b"")
        with self.assertRaises(ValueError):
            p.truncate_utf8_bytes("abc", -1)

    def test_scaled_integers(self):
        self.assertEqual(p.sized_i16(None), p.NO_VAL_I16)
        self.assertEqual(p.sized_i16(12.34, 10), 123)
        self.assertEqual(p.sized_i16(-99999, 10), -32767)
        self.assertEqual(p.sized_i32(None), p.NO_VALUE_I32)
        self.assertEqual(p.sized_i32(123.4567, 10000), 1234567)
        self.assertEqual(p.sized_i32(10 ** 12), 2147483647)


if __name__ == "__main__":
    unittest.main()
