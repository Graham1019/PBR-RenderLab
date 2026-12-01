"""Exercise the macOS/POSIX launcher with isolated lock files and no GL context."""

from contextlib import contextmanager
import fcntl
import os
from pathlib import Path
import subprocess
import sys
import tempfile
import time
import unittest

sys.path.insert(0, str(Path(__file__).resolve().parents[1] / "tools"))
from with_gpu_lock import run


@contextmanager
def held(path, kind):
    with path.open("a") as lock:
        fcntl.flock(lock, kind | fcntl.LOCK_NB)
        yield


class LockProtocol(unittest.TestCase):
    def test_contention(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            host = directory / "host-load.lock"
            gpu = directory / "gpu-validation.lock"
            def probe(mode):
                return run([sys.executable, "-c", "pass"], mode, directory)

            with held(host, fcntl.LOCK_SH):
                self.assertEqual(probe("cpu"), 0)
                self.assertEqual(probe("gpu"), 0)
                self.assertEqual(probe("benchmark"), os.EX_TEMPFAIL)
            with held(host, fcntl.LOCK_EX):
                for mode in ("cpu", "gpu", "benchmark"):
                    self.assertEqual(probe(mode), os.EX_TEMPFAIL)
            with held(gpu, fcntl.LOCK_EX):
                self.assertEqual(probe("cpu"), 0)
                for mode in ("gpu", "benchmark"):
                    self.assertEqual(probe(mode), os.EX_TEMPFAIL)
                    with held(host, fcntl.LOCK_EX):
                        pass  # No leaked host lock when the legacy GPU lock is busy.

            inodes = host.stat().st_ino, gpu.stat().st_ino
            self.assertEqual(probe("benchmark"), 0)
            self.assertEqual(inodes, (host.stat().st_ino, gpu.stat().st_ino))

    def test_driver_exits_before_worker(self):
        with tempfile.TemporaryDirectory() as tmp:
            directory = Path(tmp)
            # Use an independent process group. Its leader spawns a worker that
            # waits on stdin inherited from the test, then immediately exits.
            command = [sys.executable, "-B", str(Path(__file__).resolve()), "--group", tmp]
            with subprocess.Popen(command, stdin=subprocess.PIPE) as launcher:
                try:
                    deadline = time.monotonic() + 5
                    while not (directory / "driver.pid").exists():
                        if launcher.poll() is not None or time.monotonic() >= deadline:
                            self.fail("group leader never started")
                        time.sleep(.02)
                    pid = int((directory / "driver.pid").read_text())
                    while True:
                        try:
                            os.kill(pid, 0)
                        except ProcessLookupError:
                            break
                        if time.monotonic() >= deadline:
                            self.fail("group leader never exited")
                        time.sleep(.02)
                    for name in ("host-load.lock", "gpu-validation.lock"):
                        with self.assertRaises(BlockingIOError), held(directory / name, fcntl.LOCK_EX):
                            pass
                finally:
                    launcher.stdin.close()
                self.assertEqual(launcher.wait(timeout=5), 0)
            for name in ("host-load.lock", "gpu-validation.lock"):
                with held(directory / name, fcntl.LOCK_EX):
                    pass


if __name__ == "__main__":
    if sys.argv[1:2] == ["--group"]:
        root = Path(sys.argv[2])
        sys.exit(run([sys.executable, "-B", __file__, "--driver", str(root)], "benchmark", root))
    if sys.argv[1:2] == ["--driver"]:
        root = Path(sys.argv[2])
        subprocess.Popen([sys.executable, "-c", "import sys; sys.stdin.read(1)"])
        pending = root / "driver.tmp"
        pending.write_text(str(os.getpid()))
        pending.rename(root / "driver.pid")
        sys.exit(0)
    unittest.main()
