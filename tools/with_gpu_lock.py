"""Coordinate local builds, desktop checks and timed runs across graphics projects."""

import argparse
from contextlib import ExitStack
import fcntl
import os
from pathlib import Path
import signal
import subprocess
import sys
import time


def run_group(command, lock_fds):
    # Install forwarding before Popen. A signal in the launch window must reach
    # the new session once its PID is known. Only signal our own process group.
    child = None
    pending = []
    def forward(signum, _frame):
        if child is None:
            pending.append(signum)
        else:
            try:
                os.killpg(child.pid, signum)
            except ProcessLookupError:
                pass

    signals = (signal.SIGINT, signal.SIGTERM, signal.SIGHUP)
    handlers = {sig: signal.signal(sig, forward) for sig in signals}
    try:
        child = subprocess.Popen(command, start_new_session=True, pass_fds=lock_fds)
        for sig in pending:
            forward(sig, None)
        print(f"Running {command[0]} (pid/pgid {child.pid})", flush=True)
        status = child.wait()
        # A driver can return before its workers. Keep our lock descriptors
        # open until the last member of this managed process group exits.
        while True:
            try:
                os.killpg(child.pid, 0)
            except ProcessLookupError:
                break
            time.sleep(0.05)
        return status if status >= 0 else 128 - status
    finally:
        for sig, handler in handlers.items():
            signal.signal(sig, handler)


def run(command, mode="gpu", directory=None):
    if directory is None:
        directory = Path.home() / "Library/Caches/GrahamGraphicsLab"
    directory.mkdir(parents=True, exist_ok=True)
    locks = [("host-load.lock", fcntl.LOCK_EX if mode == "benchmark" else fcntl.LOCK_SH)]
    if mode in ("gpu", "benchmark"):
        locks.append(("gpu-validation.lock", fcntl.LOCK_EX))

    with ExitStack() as stack:
        descriptors = []
        for name, kind in locks:
            path = directory / name
            lock = stack.enter_context(path.open("a"))
            try:
                fcntl.flock(lock, kind | fcntl.LOCK_NB)
            except BlockingIOError:
                print(f"{mode} busy: {path}", file=sys.stderr)
                return os.EX_TEMPFAIL
            descriptors.append(lock.fileno())
        print(f"Acquired {mode} locks in {directory}", flush=True)
        return run_group(command, tuple(descriptors))


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--mode", choices=("cpu", "gpu", "benchmark"), default="gpu")
    parser.add_argument("command", nargs=argparse.REMAINDER)
    args = parser.parse_args()
    command = args.command
    if command[:1] == ["--"]:
        command = command[1:]
    if not command:
        parser.error("expected COMMAND [ARG ...]")
    sys.exit(run(command, args.mode))
