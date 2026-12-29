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

    def ctl(self, *args):
        subprocess.run([CTL, "backgrounds", *args], env=self.env, check=True,
                       stdout=subprocess.DEVNULL, timeout=5)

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

    def test_noctalia_cleans_up_only_after_successful_refresh(self):
        capture = self.root / "wallpaper"
        refresh = ("refresh-command", sys.executable, "-c",
                   "import sys; open(sys.argv[1], 'w').write(sys.argv[2])", capture, "{image:toml}")
        self.ctl("select", "lockscreen", "noctalia")
        self.ctl(*refresh)
        self.ctl("enable", "lockscreen")
        source = self.root / "source.png"
        source.write_bytes(png(1, 1, zlib.compress(b"\0abc")))
        self.ctl("set", "lockscreen", source)
        first = Path(json.loads(capture.read_text()))
        original = first.read_bytes()
        stable = self.backgrounds / "lockscreen.png"

        # A failed command may already have passed the new path to the locker.
        self.ctl("refresh-command", sys.executable, "-c", "print('error: failed')", "{image}")
        source.write_bytes(png(1, 1, zlib.compress(b"\0def")))
        with self.assertRaises(subprocess.CalledProcessError):
            self.ctl("set", "lockscreen", source)
        self.assertEqual(stable.read_bytes(), original)
        self.assertEqual(first.read_bytes(), original)
        backlog = set(self.backgrounds.glob("lockscreen-*.png"))
        self.assertEqual(len(backlog), 2)

        self.export("lockscreen", source).check_returncode()
        self.ctl("refresh-command", sys.executable, "-c", "pass")
        self.ctl("set", "lockscreen", source)
        self.assertEqual(set(self.backgrounds.glob("lockscreen-*.png")), backlog)

        unrelated = self.backgrounds / "lockscreen-personal.png"
        unrelated.write_bytes(b"keep")
        link = self.backgrounds / ("lockscreen-" + "a" * 64 + ".png")
        link.symlink_to(unrelated)
        directory = self.backgrounds / ("lockscreen-" + "b" * 64 + ".png")
        directory.mkdir()
        self.ctl(*refresh)
        source.write_bytes(png(1, 1, zlib.compress(b"\0ghi")))
        self.ctl("set", "lockscreen", source)
        current = Path(json.loads(capture.read_text()))
        self.assertNotIn(current, backlog)
        self.assertEqual(set(self.backgrounds.glob("lockscreen-*.png")), {current, unrelated, link, directory})
        self.assertTrue(link.is_symlink())
        self.assertEqual(unrelated.read_bytes(), b"keep")
        self.assertEqual(stable.read_bytes(), source.read_bytes())
        self.assertEqual(current.read_bytes(), stable.read_bytes())
        self.ctl("set", "lockscreen", source)
        self.assertEqual(Path(json.loads(capture.read_text())), current)
        self.assertEqual(current.read_bytes(), stable.read_bytes())

    def test_latest_pending_selection_wins(self):
        self.ctl("select", "lockscreen", "custom")
        self.ctl("enable", "lockscreen")
        self.ctl("refresh-command", sys.executable, "-c", "pass")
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
