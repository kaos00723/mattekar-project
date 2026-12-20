"""Room grouping, inferred survey gaps and exact checks."""
import math
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

from tools.world_art import coverage_runs as runs
from tools.world_art import dungeon_rooms as rooms

STONE = 0x08000166
WALL = 0x01030000
RAMP = 0x01070000
IDENTITY = (1, 0, 0, 0)
QUARTER = (math.sqrt(0.5), 0, 0, math.sqrt(0.5))
NATIVE = dict(architecture="native", lighting="dark", surfaces="floor=0/60")


def tile(shape, finish=STONE):
    return shape, ((0, finish),)


class RoomTest(unittest.TestCase):
    def test_climbs_include_split_turns_and_stop_at_branches(self):
        grade, elbow, hall, hub = 0x012A0000, 0x01250000, 0x01290000, 0x01830000
        cells = {i: (shape, (STONE,)) for i, shape in enumerate(
            (grade, grade, elbow, elbow + 1, hall, hub, grade, hall, hall, hall), 1)}
        parts = [(1,), (2,), (3, 4), (5,), (6,), (7,), (8,), (9,), (10,)]
        links = {1: [(0, 2)], 2: [(0, 1), (1, 3)], 3: [(0, 2), (1, 4)], 4: [(0, 3), (1, 5)],
                 5: [(0, 4), (1, 6)], 6: [(0, 5), (1, 7), (2, 9)], 7: [(0, 6), (1, 8)],
                 8: [(0, 7), (1, 9)], 9: [(0, 6), (1, 10)], 10: [(0, 9)]}
        # 8 -> 9 has no return. The level run on the far side is not a climb.
        self.assertEqual(list(rooms.earthen_climbs(parts, cells, links)), [(1, 2, 3, 4, 5), (7, 8)])

    def test_resumed_survey_uses_only_current_probes(self):
        with tempfile.TemporaryDirectory() as temp:
            report = Path(temp)
            rooms.audit.write_csv(report / "cells.csv", [dict(NATIVE, probe_key="a", stamp="old"),
                                                         dict(NATIVE, probe_key="b", stamp="new")])
            rows, _ = rooms.read_measurements(report, [], {}, "new")
            self.assertEqual(set(rows), {"b"})
            with self.assertRaisesRegex(ValueError, "Refresh"):
                rooms.read_measurements(report, [], {}, "later")

    def test_direct_checks_require_same_inputs_even_when_shape_matches(self):
        cells = {1: (WALL, (STONE,))}
        raw = dict(built="1", shell_drawn="1", replaced="0", pieces="", restyled="", lit_slots="1",
                   retail_visible="0", shell_lights="0", settled="1", surfaces="floor=0/60")
        with tempfile.TemporaryDirectory() as temp, patch.object(rooms.audit, "request_native", return_value={1: raw}):
            report = Path(temp)
            rooms.audit.write_csv(report / "cells.csv", [])
            path = report / "checks.csv"
            checks = list(rooms.check([1], cells, {1: ((0, 0, 0), IDENTITY)}, {}, "current"))
            rooms.audit.write_csv(path, checks)
            _, direct = rooms.read_measurements(report, [path], cells, "current")
            self.assertEqual(direct[1]["architecture"], "native")
            with self.assertRaisesRegex(ValueError, "stale"):
                rooms.read_measurements(report, [path], cells, "changed")
            del checks[0]["stamp"]
            rooms.audit.write_csv(path, checks)
            with self.assertRaisesRegex(ValueError, "unstamped"):
                rooms.read_measurements(report, [path], cells, "current")

    def test_bays_siblings_and_stacks_stop_at_door_and_other_palette(self):
        cells = {c: (WALL, (STONE,)) for c in range(1, 8)}
        cells[2] = (RAMP, ())
        cells[4] = (WALL + 1, (STONE,))
        frames = {c: ((10 * c, 0, 0), IDENTITY) for c in cells}
        frames[4] = frames[3]
        boxes = {WALL: {1: ((0, 0, 0), (10, 0, 6)), 2: ((0, 0, 0), (3, 0, 6)),
                        3: ((0, 0, 6), (3, 4, 6))}}
        # Cell 2 has no patches. Cell 6 has drawn faces outside the selected set.
        portals = {1: [(1, 2)], 3: [(3, 2), (2, 4), (2, 5)], 5: [(1, 6)], 7: [(1, 6)]}
        targets = {1, 3, 4, 5, 7}
        groups = list(rooms.connected_rooms(targets, cells, frames, boxes, {WALL: [1], WALL + 1: [1]}, portals))
        self.assertEqual(groups, [(1, 2, 3, 4), (5,), (7,)])

    def test_rotated_copies_share_layout_but_keep_openings_rise_and_finish(self):
        families = {1: tile(WALL), 2: tile(RAMP), 3: tile(RAMP), 4: tile(WALL)}
        frames = {1: ((0, 0, 1), IDENTITY), 2: ((10, 0, 4), QUARTER),
                  4: ((40, 30, -6), QUARTER), 3: ((40, 40, -3), (0, 0, 0, -1))}
        portals = {1: [(1, 2), (2, 99)], 4: [(2, 98), (1, 3)]}

        def key(*members):
            return rooms.layout_key(members, families, frames, portals)

        self.assertEqual(key(1, 2), key(3, 4))
        portals[1].append((2, 100))
        self.assertEqual(key(1, 2), key(3, 4))
        portals[4][0] = (3, 98)
        self.assertNotEqual(key(1, 2), key(3, 4))
        portals[4][0] = (2, 98)
        frames[3] = ((40, 40, 0), (0, 0, 0, -1))
        self.assertNotEqual(key(1, 2), key(3, 4))
        frames[3] = ((40, 40, -3), (0, 0, 0, -1))
        families[3] = tile(RAMP, STONE + 1)
        self.assertNotEqual(key(1, 2), key(3, 4))

    def test_direct_check_changes_one_copy_and_respects_review(self):
        family = tile(WALL)
        groups = {family: {(): [1, 2]}}
        key = runs.probe_key(family, ())
        rows = {key: NATIVE}
        direct = {2: dict(NATIVE, architecture="dressed")}

        def evidence(statuses):
            return rooms.evidence(groups, {STONE}, {}, rows, statuses, {WALL}, direct)[1]

        findings = evidence({})
        self.assertEqual(findings[1].floor, 60)
        self.assertFalse(findings[1].direct)
        self.assertEqual(findings[2].floor, 0)
        self.assertTrue(findings[2].direct)
        findings = evidence({key: dict(review="intentional", outcome="native | dark | ")})
        self.assertEqual(findings[1].kind, "closed")
        self.assertEqual(findings[2].kind, "dressed")
        self.assertEqual(rooms.evidence(groups, {STONE}, {}, {}, {}, {WALL}, {})[1][1].kind, "unknown")

    def test_rank_repeated_area_without_counting_caps_or_sills(self):
        partial = dict(NATIVE, architecture="partial", uncovered="floor native", surfaces="floor=20/100")
        findings = {1: rooms.finding(partial, True), 2: rooms.finding(NATIVE, False),
                    3: rooms.finding(NATIVE, True), 4: rooms.finding(NATIVE, True),
                    5: rooms.finding(dict(partial, uncovered="ceiling missing"), True)}
        ordered = rooms.ranked([[(1, 2, 5)], [(3,), (4,)]], findings)
        queue, placements = rooms.report_rows(ordered, findings, {1: 3, 2: 4, 3: 1}, {c: tile(WALL) for c in findings})
        self.assertEqual([r["gap_m2"] for r in queue], [120, 80])
        self.assertEqual(placements[-1]["stops"], "3 4")
        self.assertEqual(queue[0]["affected"], 2)
        self.assertEqual(queue[0]["atlas"], 1)

    def test_sample_different_exits_and_expand_by_anchor_without_rechecking(self):
        findings = {i: rooms.finding(NATIVE, True, direct=i == 5, context=str(i // 3)) for i in range(1, 6)}
        families = {i: tile(WALL) for i in findings}
        layouts = [[(1,), (2,), (3,), (4,), (5,)]]
        self.assertEqual(list(rooms.targets(layouts, findings, families, {2: 6}, 1, set())), [2, 3, 1])
        self.assertEqual(list(rooms.targets(layouts, findings, families, {}, 0, {3})), [1, 2, 3, 4])
        with self.assertRaises(ValueError):
            list(rooms.targets(layouts, findings, families, {}, 0, {7}))
