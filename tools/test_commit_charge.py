#!/usr/bin/env python3
"""Tests for tools/commit_charge.py.

These exercise the pure threshold/formatting logic against synthetic
CommitStatus values, so they are deterministic and run on every platform
regardless of the machine's actual commit charge. The Windows-only
GlobalMemoryStatusEx path is not called here; on Windows the printed check
command is run once, read-only.

Run directly (as CI does):  python -B tools/test_commit_charge.py
"""
from __future__ import annotations

import json
import os
import subprocess
import sys
import unittest
from unittest import mock

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import commit_charge  # noqa: E402

GIB = 1024 ** 3


class FractionTests(unittest.TestCase):
    def test_fraction_ratio(self) -> None:
        status = commit_charge.CommitStatus(committed_bytes=90, limit_bytes=100)
        self.assertAlmostEqual(status.fraction, 0.9)

    def test_zero_limit_is_safe(self) -> None:
        status = commit_charge.CommitStatus(committed_bytes=5, limit_bytes=0)
        self.assertEqual(status.fraction, 0.0)

    def test_worker_memory_uses_the_tighter_physical_or_commit_limit(self) -> None:
        for physical, commit in ((40, 30), (30, 40)):
            status = mock.Mock(ullAvailPhys=physical, ullAvailPageFile=commit)
            with mock.patch.object(commit_charge, "_memory_status", return_value=status):
                self.assertEqual(commit_charge.available_worker_memory(), 30)
        with mock.patch.object(commit_charge, "_memory_status", return_value=None):
            self.assertEqual(commit_charge.available_worker_memory(), 0)


class WarningTests(unittest.TestCase):
    # A 100 GiB limit stops overlapping compiles at 85 GiB committed.
    LIMIT = 100 * GIB

    def test_room_is_measured_from_the_overlap_line(self) -> None:
        self.assertEqual(commit_charge.CommitStatus(80 * GIB, self.LIMIT).room_bytes, 5 * GIB)
        self.assertEqual(commit_charge.CommitStatus(90 * GIB, self.LIMIT).room_bytes, -5 * GIB)

    def test_warns_before_the_overlap_line_and_past_it(self) -> None:
        edge = 85 * GIB - commit_charge.WARN_ROOM_BYTES
        for committed, warns in ((edge - 1, False), (edge, False), (edge + 1, True),
                                 (85 * GIB, True), (99 * GIB, True)):
            with self.subTest(committed=committed):
                message = commit_charge.format_warning(
                    commit_charge.CommitStatus(committed, self.LIMIT))
                self.assertEqual(message is not None, warns)

    def test_larger_page_file_clears_the_warning_for_the_same_load(self) -> None:
        # GH #9295: 112 GiB committed on 96 GiB of RAM, with a 27 GiB and a 96 GiB page file.
        self.assertIsNotNone(commit_charge.format_warning(
            commit_charge.CommitStatus(112 * GIB, (96 + 27) * GIB)))
        self.assertIsNone(commit_charge.format_warning(
            commit_charge.CommitStatus(112 * GIB, (96 + 96) * GIB)))

    def test_warning_carries_the_figures_and_the_check(self) -> None:
        message = commit_charge.format_warning(
            commit_charge.CommitStatus(90 * GIB, self.LIMIT)) or ""
        for figure in ("90.0", "100.0", "85.0", "5.0"):  # used, limit, line, distance past it
            self.assertIn(figure, message)
        # #3911: the warning hands over the check to run, not a guess at a service.
        self.assertIn(commit_charge.REMEDY, message)

    def test_unknown_limit_is_silent(self) -> None:
        self.assertIsNone(commit_charge.format_warning(commit_charge.CommitStatus(5, 0)))


@unittest.skipUnless(sys.platform.startswith("win"), "the check is a Windows PowerShell pipeline")
class RemedyTests(unittest.TestCase):
    def test_remedy_lists_top_committers_with_their_services(self) -> None:
        # #3911: run the printed check as written; each row names its process and the
        # services it hosts (empty for a process that hosts none).
        result = subprocess.run(
            ["powershell", "-NoProfile", "-NonInteractive", "-Command",
             f"{commit_charge.REMEDY} | ConvertTo-Json"],
            capture_output=True, text=True, timeout=60, check=False)
        self.assertEqual(result.returncode, 0, result.stderr)
        rows = json.loads(result.stdout)
        rows = rows if isinstance(rows, list) else [rows]
        self.assertTrue(1 <= len(rows) <= 5, rows)
        for row in rows:
            self.assertEqual({"Name", "Id", "CommitGB", "Services"}, set(row), row)


class WarnEntryPointTests(unittest.TestCase):
    def test_warn_never_raises(self) -> None:
        full = commit_charge.CommitStatus(99 * GIB, 100 * GIB)
        broken = mock.Mock(**{"write.side_effect": OSError("closed")})
        with mock.patch.object(commit_charge, "commit_status", return_value=None):
            self.assertIsNone(commit_charge.warn())  # as off Windows
        with mock.patch.object(commit_charge, "commit_status", side_effect=OSError("denied")):
            self.assertIsNone(commit_charge.warn())
        with mock.patch.object(commit_charge, "commit_status", return_value=full), \
                mock.patch.object(sys, "stderr", broken):
            commit_charge.warn()
            broken.write.assert_called()


if __name__ == "__main__":
    unittest.main()
