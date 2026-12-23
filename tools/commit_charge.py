"""Warn when committed memory is high enough to make a UE build run few compiles at once.

UE 5.8 builds run under Unreal Build Accelerator (UBA). Its scheduler starts no further
compile while committed memory, plus what it predicts for the running and next compiles, is
above 85% of the commit limit, and kills the newest compile above 95%; it always lets one
run. The limit is RAM plus the page file's CURRENT size, so a page file that Windows manages
(small until commit nears the limit) lets a few open editors serialize a build while tens of
GB of RAM are free. See docs/building-ue.md.

This preflight prints a warning (it never blocks the build) when little room is left below
that line. It names the usual fixes, a larger fixed page file or closing an editor, then a
read-only process check for the less common cause: a leaking service (the DNS Client and the
AppX Deployment Service have both been seen). It never restarts anything itself.

Windows-only in effect; on other platforms every entry point is a no-op.
"""

from __future__ import annotations

import ctypes
import sys
from typing import NamedTuple

_GIB = 1024 ** 3
# MemStartWaitPercent in the engine's UbaHost.toml, which is not in this repository.
OVERLAP_FRACTION = 0.85
# Warn before the line, not at it: UBA counts the compiles it is about to start. A module
# compile commits up to about 3 GiB, so less room than this runs two or three at a time.
WARN_ROOM_BYTES = 8 * _GIB
# #3911: one svchost hosts several services, so the check names them rather than
# the warning guessing which one leaks. A PowerShell pipeline, printed to paste.
REMEDY = ("Get-Process | Sort-Object PrivateMemorySize64 -Descending "
          "| Select-Object -First 5 Name, Id, "
          "@{n='CommitGB';e={[math]::Round($_.PrivateMemorySize64/1GB,1)}}, "
          "@{n='Services';e={(Get-CimInstance Win32_Service "
          "-Filter ('ProcessId=' + $_.Id)).Name -join ', '}}")


class CommitStatus(NamedTuple):
    """Committed vs. commit-limit bytes, and their ratio."""

    committed_bytes: int
    limit_bytes: int

    @property
    def fraction(self) -> float:
        if self.limit_bytes <= 0:
            return 0.0
        return self.committed_bytes / self.limit_bytes

    @property
    def overlap_limit_bytes(self) -> int:
        """Committed bytes at which UBA stops running compiles side by side."""
        return int(self.limit_bytes * OVERLAP_FRACTION)

    @property
    def room_bytes(self) -> int:
        """Bytes left below that line; negative once past it."""
        return self.overlap_limit_bytes - self.committed_bytes


class AvailableMemory(NamedTuple):
    """Available physical RAM and remaining system commit, in bytes."""

    physical_bytes: int
    commit_bytes: int


class _MemoryStatusEx(ctypes.Structure):
    # MEMORYSTATUSEX, <sysinfoapi.h>. TotalPageFile/AvailPageFile are the
    # system commit limit and the amount still committable, i.e. Task Manager's
    # "Committed" pair.
    _fields_ = [
        ("dwLength", ctypes.c_uint32),
        ("dwMemoryLoad", ctypes.c_uint32),
        ("ullTotalPhys", ctypes.c_uint64),
        ("ullAvailPhys", ctypes.c_uint64),
        ("ullTotalPageFile", ctypes.c_uint64),
        ("ullAvailPageFile", ctypes.c_uint64),
        ("ullTotalVirtual", ctypes.c_uint64),
        ("ullAvailVirtual", ctypes.c_uint64),
        ("ullAvailExtendedVirtual", ctypes.c_uint64),
    ]


def _memory_status() -> _MemoryStatusEx | None:
    if not sys.platform.startswith("win"):
        return None
    status = _MemoryStatusEx()
    status.dwLength = ctypes.sizeof(_MemoryStatusEx)
    try:
        ok = ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status))
    except (OSError, AttributeError):
        return None
    return status if ok and status.ullTotalPageFile else None


def available_memory() -> AvailableMemory | None:
    """Return Windows memory headroom, or None off Windows / on failure."""
    status = _memory_status()
    return AvailableMemory(status.ullAvailPhys, status.ullAvailPageFile) if status is not None else None


def available_worker_memory() -> int:
    """Memory available both physically and within Windows' commit limit, or zero if unknown."""
    memory = available_memory()
    return min(memory) if memory is not None else 0


def commit_status() -> CommitStatus | None:
    """Return the current commit charge, or None off Windows / on failure."""
    status = _memory_status()
    if status is None:
        return None
    committed = status.ullTotalPageFile - status.ullAvailPageFile
    return CommitStatus(int(committed), int(status.ullTotalPageFile))


def _describe(status: CommitStatus) -> str:
    room = status.room_bytes / _GIB
    left = f"{room:.1f} GiB left" if room >= 0 else f"{-room:.1f} GiB past it"
    return (f"{status.committed_bytes / _GIB:.1f} of {status.limit_bytes / _GIB:.1f} GiB "
            f"committed ({status.fraction * 100:.0f}%); compiles stop overlapping at "
            f"{status.overlap_limit_bytes / _GIB:.1f} GiB ({left})")


def format_warning(status: CommitStatus) -> str | None:
    """The warning to print when little room is left for parallel compiles, else None."""
    if status.limit_bytes <= 0 or status.room_bytes >= WARN_ROOM_BYTES:
        return None
    return (f"[commit] WARNING: this build may run few compiles at once: {_describe(status)}.\n"
            f"[commit]   Usual fix: set a larger fixed page file (docs/setup.md, \"Page file\"), "
            f"or close or restart an editor that has grown.\n"
            f"[commit]   Less often a service leaks. List the top processes in PowerShell:\n"
            f"[commit]   {REMEDY}")


def warn() -> CommitStatus | None:
    """Print a warning to stderr when room is short. Never raises; never blocks.

    Returns the status it read (or None when unavailable) so callers can log.
    """
    try:
        status = commit_status()
        message = format_warning(status) if status is not None else None
        if message:
            print(message, file=sys.stderr, flush=True)
        return status
    except Exception:  # a preflight must never break a build
        return None


def main() -> int:
    status = commit_status()
    if status is None:
        print("[commit] commit charge unavailable on this platform")
        return 0
    print(f"[commit] {_describe(status)}", flush=True)
    warn()
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
