"""A hard-killed world-set bake must not leave its pool workers running."""

import contextlib
import os
import signal
import subprocess
import sys
import time
import unittest
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
PARENT = """
import os, sys, time
from tools.biome import pool_lifeline
if __name__ == "__main__":
    with pool_lifeline.pool(2) as executor:
        pids = set()
        while len(pids) < 2:
            pids |= set(executor.map(worker_pid, range(8)))
        ready = sys.argv[1] + ".tmp"
        with open(ready, "w") as stream:
            stream.write(" ".join(map(str, sorted(pids))))
        os.replace(ready, sys.argv[1])
        time.sleep(120)
"""
HELPER = "def worker_pid(_):\n    import os, time\n    time.sleep(0.05)\n    return os.getpid()\n"


def _alive(pid: int) -> bool:
    if sys.platform == "win32":
        import ctypes

        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.OpenProcess.restype = ctypes.c_void_p
        handle = kernel32.OpenProcess(0x00100000, False, pid)  # SYNCHRONIZE
        if not handle:
            return False
        try:
            return kernel32.WaitForSingleObject(ctypes.c_void_p(handle), 0) != 0
        finally:
            kernel32.CloseHandle(ctypes.c_void_p(handle))
    try:
        os.kill(pid, 0)
    except ProcessLookupError:
        return False
    return True


class PoolLifelineTests(unittest.TestCase):
    def test_workers_exit_when_their_parent_is_killed(self):
        import tempfile

        directory = Path(self.enterContext(tempfile.TemporaryDirectory()))
        # The task must live in an importable module for spawned workers to unpickle it.
        (directory / "lifeline_task.py").write_text(HELPER, encoding="ascii")
        script = directory / "parent.py"
        script.write_text("from lifeline_task import worker_pid\n" + PARENT, encoding="ascii")
        environment = {**os.environ, "PYTHONPATH": os.pathsep.join((str(ROOT), str(directory)))}
        ready = directory / "workers.txt"
        # Orphaned workers would hold an inherited pipe open, so nothing is piped.
        parent = subprocess.Popen([sys.executable, "-B", str(script), str(ready)], cwd=directory,
                                  env=environment, stdin=subprocess.DEVNULL, stdout=subprocess.DEVNULL,
                                  stderr=subprocess.DEVNULL)
        try:
            deadline = time.monotonic() + 60
            while not ready.exists() and parent.poll() is None and time.monotonic() < deadline:
                time.sleep(0.1)
            self.assertTrue(ready.exists(), "the parent never reported its workers")
            workers = [int(pid) for pid in ready.read_text(encoding="ascii").split()]
            self.assertEqual(len(workers), 2)
            self.assertTrue(all(_alive(pid) for pid in workers))
        finally:
            parent.kill()
            parent.wait()
        deadline = time.monotonic() + 20
        while any(_alive(pid) for pid in workers) and time.monotonic() < deadline:
            time.sleep(0.2)
        survivors = [pid for pid in workers if _alive(pid)]
        for pid in survivors:  # stop the orphans this test made before reporting them
            with contextlib.suppress(OSError):
                os.kill(pid, signal.SIGTERM)
        self.assertFalse(survivors)


if __name__ == "__main__":
    unittest.main()
