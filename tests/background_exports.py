"""Exercise private background exports and overlapping CLI requests in isolated XDG directories."""
from pathlib import Path
import fcntl
import json
import os
import random
import struct
import subprocess
import sys
import tempfile
import time
import unittest
import zlib

CTL = Path(sys.argv.pop(1)).resolve()


def chunk(tag, data):
    return struct.pack(">I", len(data)) + tag + data + struct.pack(">I", zlib.crc32(tag + data))


def png(width, height, compressed):
    header = struct.pack(">IIBBBBB", width, height, 8, 2, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", header)
            + chunk(b"IDAT", compressed) + chunk(b"IEND", b""))


class BackgroundExports(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.root = Path(temp.name)
        self.env = dict(os.environ, HOME=temp.name)
        for name in ("CONFIG_HOME", "CACHE_HOME", "STATE_HOME", "RUNTIME_DIR"):
            path = self.root / name
            path.mkdir(mode=0o700)
            self.env["XDG_" + name] = str(path)
        self.backgrounds = self.root / "STATE_HOME/ballpaper/backgrounds"

    def export(self, target, path):
        return subprocess.run([CTL, "backgrounds", "export", target, path],
                              env=self.env, capture_output=True, text=True, timeout=120)

    def test_invalid_pixels_preserve_lock_image(self):
        good = self.root / "good.png"
        row = b"\0" + b"abc" * 2
        valid = zlib.compress(row)
        good.write_bytes(png(2, 1, valid))
        self.export("lockscreen", good).check_returncode()
        lock = self.backgrounds / "lockscreen.png"
        previous = lock.read_bytes()
        damaged = self.root / "damaged.png"
        for case, payload in {
            "bad stream": b"not a zlib stream",
            "invalid filter": zlib.compress(b"\x05" + row[1:]),
            "missing checksum": valid[:-4],
            "short row": zlib.compress(row[:-1]),
            "extra row": zlib.compress(row * 2),
            "trailing data": valid + b"garbage",
        }.items():
            with self.subTest(case=case):
                damaged.write_bytes(png(2, 1, payload))
                result = self.export("lockscreen", damaged)
                self.assertNotEqual(result.returncode, 0)
                self.assertEqual(lock.read_bytes(), previous)

    def test_latest_pending_selection_wins(self):
        def ctl(*args):
            subprocess.run([CTL, "backgrounds", *args], env=self.env, check=True,
                           stdout=subprocess.DEVNULL, timeout=5)

        ctl("select", "lockscreen", "custom")
        ctl("enable", "lockscreen")
        ctl("refresh-command", sys.executable, "-c", "pass")
        self.backgrounds.mkdir(parents=True, exist_ok=True)
        ticket = self.backgrounds / "lockscreen.png.latest"
        processes = []
        try:
            # Hold publication until all three processes have registered in order.
            with (self.backgrounds / "lockscreen.png.lock").open("w") as busy:
                fcntl.flock(busy, fcntl.LOCK_EX)
                for index in range(3):
                    source = self.root / f"{index}.png"
                    source.write_bytes(png(1, 1, zlib.compress(bytes([0, index, 0, 0]))))
                    previous = ticket.stat().st_ino if ticket.exists() else None
                    processes.append(subprocess.Popen(
                        [CTL, "backgrounds", "set", "lockscreen", source],
                        env=self.env, stdout=subprocess.PIPE, text=True))
                    deadline = time.monotonic() + 5
                    while not ticket.exists() or ticket.stat().st_ino == previous:
                        self.assertIsNone(processes[-1].poll(), "Request failed while busy")
                        self.assertLess(time.monotonic(), deadline, "Request never queued")
                        time.sleep(.01)
            for index, process in enumerate(processes):
                output, _ = process.communicate(timeout=5)
                self.assertEqual(process.returncode, 0)
                self.assertEqual(json.loads(output).get("superseded", False), index < 2)
            self.assertEqual((self.backgrounds / "lockscreen.png").read_bytes(), source.read_bytes())
            self.assertFalse(list(self.backgrounds.glob("lockscreen-*.png")))
            self.assertFalse(list(self.backgrounds.glob(".export-*")))
        finally:
            for process in processes:
                if process.poll() is None:
                    process.kill()
                    process.wait()

    def test_greeter_export_fits_publisher_limit(self):
        width, height = 8000, 6000
        row = b"\0" + random.Random(1234).randbytes(width * 3)
        source = self.root / "stripes.png"
        compressor = zlib.compressobj(1)
        blocks = (compressor.compress(row) for _ in range(height))
        source.write_bytes(png(width, height, b"".join(blocks) + compressor.flush()))
        self.export("greeter", source).check_returncode()
        image = self.backgrounds / "greeter.png"
        self.assertLessEqual(image.stat().st_size, 128 * 1024 * 1024)
        self.export("lockscreen", image).check_returncode()


if __name__ == "__main__":
    unittest.main(verbosity=2)
