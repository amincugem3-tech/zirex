"""Verify the indexed startup movie. Optionally compare every frame with FFprobe."""
import argparse
import json
from pathlib import Path
import struct
import subprocess
import unittest


FRAMES = 150
FPS = 30
SIZE = (1280, 720)


def jpeg_size(frame):
    """Read the actual JPEG frame header, skipping variable-length metadata."""
    if not frame.startswith(b"\xff\xd8") or not frame.endswith(b"\xff\xd9"):
        raise ValueError("Frame boundaries do not match JPEG markers")
    pos = 2
    size = None
    while pos < len(frame) - 2:
        if frame[pos] != 0xff:
            break
        while pos < len(frame) and frame[pos] == 0xff:
            pos += 1
        if pos + 3 > len(frame):
            break
        marker, length = struct.unpack_from(">BH", frame, pos)
        end = pos + 1 + length
        if length < 2 or end > len(frame) - 2:
            break
        # SOF0, SOF1 and SOF2 encode precision, height, width and channel count.
        if marker in (0xc0, 0xc1, 0xc2):
            if size or length < 8:
                break
            bits, height, width, channels = struct.unpack_from(">BHHB", frame, pos + 3)
            if bits != 8 or channels != 3 or length != 8 + 3 * channels:
                raise ValueError("Expected 8-bit color JPEG")
            size = width, height
        if marker == 0xda:  # Start of scan
            if size and end < len(frame) - 2 and b"\xff\xd9" not in frame[end:-2]:
                return size
            break
        pos = end
    raise ValueError("Incomplete JPEG header or scan")


class Intro(unittest.TestCase):
    def test_startup_movie(self):
        index = ASSETS / "zerix-intro.json"
        stream = ASSETS / "zerix-intro.mjpg"
        self.assertLessEqual(index.stat().st_size, 16 * 1024)
        info = json.loads(index.read_bytes())
        self.assertEqual(info["fps"], FPS)
        self.assertEqual(FRAMES, 5*FPS)
        self.assertEqual((info["width"], info["height"]), SIZE)
        offsets = info["offsets"]
        self.assertIsInstance(offsets, list)
        self.assertEqual(len(offsets), FRAMES + 1)
        self.assertTrue(all(type(v) is int for v in offsets))
        self.assertEqual(offsets[0], 0)
        self.assertEqual(offsets[-1], stream.stat().st_size)
        self.assertLessEqual(offsets[-1], 64 * 1024 * 1024)
        distinct = set()
        seconds = [set() for _ in range(5)]
        with stream.open("rb") as src:
            for i, (start, end) in enumerate(zip(offsets, offsets[1:])):
                self.assertTrue(0 < end - start <= 2 * 1024 * 1024, f"Bad span at frame {i}")
                with self.subTest(frame=i):
                    frame = src.read(end - start)
                    self.assertEqual(jpeg_size(frame), SIZE)
                    distinct.add(hash(frame))
                    seconds[i//FPS].add(hash(frame))
        # Allow a held logo at the end but reject an accidentally frozen render.
        self.assertGreaterEqual(len(distinct), 4*FPS)
        for number, unique in enumerate(seconds):
            self.assertGreaterEqual(len(unique), 8, f"Still image in second {number+1}")

        if FFPROBE:
            cmd = [FFPROBE, "-v", "error", "-f", "mjpeg", "-show_frames", "-show_entries",
                   "frame=pkt_pos,pkt_size,width,height", "-of", "json", "-i", stream]
            result = subprocess.run(cmd, check=True, capture_output=True, timeout=60)
            self.assertFalse(result.stderr, result.stderr)
            decoded = json.loads(result.stdout)["frames"]
            self.assertEqual(len(decoded), FRAMES)
            for i, frame in enumerate(decoded):
                with self.subTest(decoded=i):
                    self.assertEqual((frame["width"], frame["height"]), SIZE)
                    self.assertEqual(int(frame["pkt_pos"]), offsets[i])
                    self.assertEqual(int(frame["pkt_size"]), offsets[i+1] - offsets[i])


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("assets", type=Path)
    parser.add_argument("--ffprobe", type=Path)
    args = parser.parse_args()
    ASSETS, FFPROBE = args.assets, args.ffprobe
    unittest.main(argv=[__file__], verbosity=2)
