"""Process pools whose workers exit when the process that started them dies.

A pool shuts its workers down when the parent fails or is interrupted, but a parent killed
outright (Task Manager, a power-loss stand-in, a supervisor's hard stop) left a world-set bake's
31 workers running with nothing to feed them. Each worker here starts a thread that waits on its
parent and ends the worker the moment the parent is gone.
"""

from __future__ import annotations

import concurrent.futures
import os
import sys
import threading
import time

_SYNCHRONIZE = 0x00100000
_INFINITE = 0xFFFFFFFF
_ERROR_INVALID_PARAMETER = 87  # OpenProcess on a process id that no longer exists


def _wait_for_exit(parent_pid: int) -> bool:
    """Block until the parent exits; False when its exit cannot be watched."""
    if sys.platform == "win32":
        import ctypes

        kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
        kernel32.OpenProcess.restype = ctypes.c_void_p
        handle = kernel32.OpenProcess(_SYNCHRONIZE, False, parent_pid)
        if not handle:
            error = ctypes.get_last_error()
            if error == _ERROR_INVALID_PARAMETER:
                return True
            print(f"pool lifeline: cannot watch parent {parent_pid} (Windows error {error}); "
                  "this worker will not exit on its own if the parent is killed", file=sys.stderr, flush=True)
            return False
        kernel32.WaitForSingleObject(ctypes.c_void_p(handle), _INFINITE)
        return True
    # POSIX re-parents an orphan, so a changed parent id means the parent died.
    while os.getppid() == parent_pid:
        time.sleep(1.0)
    return True


def _watch(parent_pid: int) -> None:
    if _wait_for_exit(parent_pid):
        os._exit(1)


def _initialize(parent_pid: int, initializer, initargs) -> None:
    threading.Thread(target=_watch, args=(parent_pid,), name="pool-lifeline", daemon=True).start()
    # A worker started by a throttled or below-normal parent would run on the efficiency cores.
    from tools.rendition import process_speed
    process_speed.run_at_full_speed()
    if initializer is not None:
        initializer(*initargs)


def pool(max_workers: int, initializer=None, initargs=()) -> concurrent.futures.ProcessPoolExecutor:
    """A ProcessPoolExecutor whose workers end with this process."""
    return concurrent.futures.ProcessPoolExecutor(
        max_workers=max_workers, initializer=_initialize,
        initargs=(os.getpid(), initializer, tuple(initargs)))
