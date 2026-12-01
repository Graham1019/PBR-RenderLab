"""Run a foreground graphics validation command under the shared macOS device lock."""

import fcntl
import os
from pathlib import Path
import signal
import subprocess
import sys
import time


def run(command):
    lock_path = Path.home() / "Library/Caches/GrahamGraphicsLab/gpu-validation.lock"
    lock_path.parent.mkdir(parents=True, exist_ok=True)
    with lock_path.open("a") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except BlockingIOError:
            print(f"GPU busy: {lock_path}", file=sys.stderr)
            return os.EX_TEMPFAIL

        # The validation driver may launch several GL processes in sequence.
        # Keep its process group under the lock even if the driver is interrupted.
        child = subprocess.Popen(command, start_new_session=True, pass_fds=(lock.fileno(),))

        def forward(signum, _frame):
            try:
                os.killpg(child.pid, signum)
            except ProcessLookupError:
                pass

        for sig in (signal.SIGINT, signal.SIGTERM, signal.SIGHUP):
            signal.signal(sig, forward)
        print(f"GPU lock acquired: {lock_path} (group {child.pid})", flush=True)
        status = child.wait()
        while True:
            try:
                os.killpg(child.pid, 0)
            except ProcessLookupError:
                break
            time.sleep(0.1)
        print("GPU validation processes exited; releasing lock", flush=True)
        return status if status >= 0 else 128 - status


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit("usage: python3 tools/with_gpu_lock.py COMMAND [ARG ...]")
    sys.exit(run(sys.argv[1:]))
