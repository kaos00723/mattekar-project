"""Cookless content pack export cache: step fingerprints, cache hits and invalidation, and reexports
that keep a linked Local set's bytes (split out of test_rendition_cookless_install_v1)."""

import hashlib
import os
import struct
import tempfile
import unittest
from pathlib import Path
from unittest import mock

from tools.rendition import production_pack_v1 as production


class CooklessExportCacheTests(unittest.TestCase):
    def test_published_datpipe_is_used_and_fingerprinted_without_dotnet_build(self):
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as tmp:
            published = Path(tmp) / "datpipe.exe"
            published.write_bytes(b"published-datpipe")
            with mock.patch.object(pack, "DATPIPE_PUBLISHED", published):
                command = pack._datpipe(Path(tmp) / "dat", ["export-runtime-cursors"])
                self.assertEqual(command[0], str(published))
                self.assertEqual(command[1:3], ["--dat", str(Path(tmp) / "dat")])
                first = pack._datpipe_binary_fingerprint()
                payload = published.with_suffix(".dll")
                payload.write_bytes(b"payload-v1")
                second = pack._datpipe_binary_fingerprint()
                payload.write_bytes(b"payload-v2")
                third = pack._datpipe_binary_fingerprint()
                self.assertNotEqual(first, second)
                self.assertNotEqual(second, third)

    @unittest.skipUnless(os.name == "nt", "Windows ACLs")
    def test_an_export_cache_this_account_cannot_write_runs_uncached(self):
        # #9055: an export-cache-v1.json left unwritable (an elevated run) failed every export.
        import contextlib
        import io
        import subprocess
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory(ignore_cleanup_errors=True) as tmp:
            work = Path(tmp)
            output = work / "corpus.bin"
            # The cache's folder, as an elevated run can leave it: no new files for this account.
            (work / "cache").mkdir()
            cache = work / "cache" / "export-cache-v1.json"
            account = f"{os.environ['USERDOMAIN']}\\{os.environ['USERNAME']}"
            subprocess.run(["icacls", str(cache.parent), "/deny", f"{account}:(WD,AD)"],
                           check=True, capture_output=True)
            try:
                def write_output(label, command, timings):
                    output.write_bytes(b"fixture corpus")
                    return True

                step = pack.ExportStep("test corpus", ("export",), (output,))
                with mock.patch.object(pack, "_run", side_effect=write_output) as exporter, \
                        mock.patch.object(__import__("tools.rendition.strict_json", fromlist=["x"]).manifest_io(), "_REPLACE_RETRY_DELAYS", ()), \
                        contextlib.redirect_stdout(io.StringIO()) as log:
                    self.assertTrue(pack._run_cached_export_steps([step], cache, "dat", "datpipe-v1", []))
                    self.assertTrue(pack._run_cached_export_steps([step], cache, "dat", "datpipe-v1", []))
                self.assertEqual(exporter.call_count, 2, "nothing was cached, so the step ran again")
                self.assertIn("continuing without it", log.getvalue())
                self.assertEqual(output.read_bytes(), b"fixture corpus")
            finally:
                subprocess.run(["icacls", str(cache.parent), "/reset"], capture_output=True)

    def test_export_cache_only_misses_when_the_last_server_contributes_patch_data(self):
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as tmp:
            work = Path(tmp)
            dat = work / "dat"
            dat.mkdir()
            for name in pack.REQUIRED_DATS:
                (dat / name).write_bytes(name.encode())
            root = work / "dat-overlay"
            server = root / "play.example.com_9000"
            server.mkdir(parents=True)
            marker = root / "last-server"
            output = work / "corpus.accontent"
            cache = work / "export-cache.json"
            datpipe = work / "datpipe.exe"
            datpipe.write_bytes(b"published")
            header = struct.pack("<4sI", b"MKDO", 1)

            def write_output(label, command, timings):
                output.write_bytes(b"fixture corpus")
                return True

            def run_export():
                command = pack._datpipe(dat, ["export-runtime-cursors"])
                step = pack.ExportStep("test corpus", tuple(command), (output,))
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, pack._dat_content_fingerprint(dat), "datpipe-v1", []))

            with mock.patch.object(pack, "DAT_OVERLAY", None), \
                    mock.patch.object(pack, "DATPIPE_PUBLISHED", datpipe), \
                    mock.patch.object(pack, "_run", side_effect=write_output) as exporter:
                run_export()
                self.assertEqual(exporter.call_count, 1)

                marker.write_text("../elsewhere\n", encoding="ascii")
                pack.configure_dat_overlay(root)
                run_export()
                self.assertIsNone(pack.DAT_OVERLAY)
                marker.write_text(server.name + "\n", encoding="ascii")
                for name in ("client_cell_1", "client_local_English", "client_portal"):
                    (server / (name + ".ovl")).write_bytes(header)
                pack.configure_dat_overlay(root)
                run_export()
                self.assertEqual(exporter.call_count, 1)

                # Native login can append a real patch after the export bound its overlay.
                patch = server / "client_portal.ovl"
                record = struct.pack("<BIIBI", 1, 0x06000001, 2073, 0, 1)
                patch.write_bytes(header + record + b"a")
                run_export()
                self.assertEqual(exporter.call_count, 2)
                self.assertEqual(exporter.call_args.args[1][1:5], ["--dat", str(dat), "--dat-overlay", str(server)])

                (server / "client_highres.ovl").write_bytes(header)
                run_export()
                self.assertEqual(exporter.call_count, 2)
                patch.write_bytes(header + record + b"b")
                run_export()
                self.assertEqual(exporter.call_count, 3)

    def test_header_keyed_export_cache_migrates_once(self):
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as temporary:
            work = Path(temporary)
            dat = work / "dat"
            dat.mkdir()
            for name in pack.REQUIRED_DATS:
                (dat / name).write_bytes(name.encode())
            overlay = work / "retail"
            overlay.mkdir()
            header = struct.pack("<4sI", b"MKDO", 1)
            (overlay / "client_portal.ovl").write_bytes(header)
            output = work / "corpus.accontent"
            cache = work / "export-cache.json"
            command = ("fixture", "--dat", str(dat), "--dat-overlay", str(overlay))
            step = pack.ExportStep("test corpus", command, (output,))
            installed = pack._hash_paths((dat / name for name in pack.REQUIRED_DATS), root=dat)
            headers = pack._hash_paths(overlay.glob("*.ovl"), root=overlay)
            legacy = hashlib.sha256(f"{installed}:{headers}".encode()).hexdigest()

            def write_output(label, argv, timings):
                output.write_bytes(b"fixture corpus")
                return True

            with mock.patch.object(pack, "DAT_OVERLAY", overlay), \
                    mock.patch.object(pack, "_run", side_effect=write_output) as exporter:
                with mock.patch.object(pack, "_portable_command",
                                       return_value=["fixture", "--dat", "{dat}", "--dat-overlay", "{dat-overlay}"]):
                    self.assertTrue(pack._run_cached_export_steps([step], cache, legacy, "datpipe-v1", []))
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, pack._dat_content_fingerprint(dat), "datpipe-v1", []))
                self.assertEqual(exporter.call_count, 2)
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, pack._dat_content_fingerprint(dat), "datpipe-v1", []))
                self.assertEqual(exporter.call_count, 2)

    def test_export_steps_declare_every_runtime_output(self):
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            loose = root / "AcAssets"
            source = root / "source"
            steps = pack.cookless_export_steps(root / "dat", loose, source)
            self.assertEqual(len({step.label for step in steps}), len(steps))
            declared = {
                output.relative_to(loose).as_posix()
                for step in steps
                for output in step.outputs
                if output.is_relative_to(loose)
            }
            # Pre-world semantics are rebuilt after export; the particle pair is validated and
            # staged together from the raw-source directory before Local assembly.
            declared.update(("preworld_art.json", "setup_particles.json", "script_particles.json"))
            self.assertTrue(set(production.RUNTIME_LOOSE_FILES).issubset(declared))
            water = next(step for step in steps
                         if step.label == "build water reconstruction artifacts")
            setup_particles = next(step for step in steps
                                   if step.label == "setup particle source manifest")
            script_particles = next(step for step in steps
                                    if step.label == "script particle source manifest")
            preworld_source = next(step for step in steps
                                   if step.label == "pre-world art source manifest")
            objects_world = next(step for step in steps if step.label == "objects world")
            self.assertEqual([path.name for path in setup_particles.outputs],
                             ["setup_particles.json"])
            self.assertEqual([path.name for path in script_particles.outputs],
                             ["script_particles.json"])
            self.assertTrue(all(path.is_relative_to(source)
                                for path in setup_particles.outputs + script_particles.outputs))
            self.assertIn("export-particles", setup_particles.command)
            self.assertIn("export-scripts-all", script_particles.command)
            particle_programs = next(step for step in steps
                                     if step.label == "particle program catalog")
            self.assertEqual(particle_programs.outputs, (loose / "particle_programs_v1.json",))
            self.assertIn("export-particle-programs", particle_programs.command)
            self.assertTrue(particle_programs.uses_datpipe)
            self.assertIn("runtime envcell shapes + envcell bins", objects_world.after)
            self.assertIn("setup particle source manifest", script_particles.after)
            self.assertIn("script particle source manifest", preworld_source.after)
            biome = next(step for step in steps
                         if step.label == "build biome production artifacts")
            # One whole-world footprint artifact feeds the sparse bake. Compact coverage is
            # no longer baked at install: the whole-world tier ships in the Base (#1295).
            footprints = next(step for step in steps if step.label == "biome scenery footprints")
            self.assertIn("--all", footprints.command)
            self.assertEqual([path.name for path in footprints.outputs],
                             ["biome_scenery_footprints_v1.acbf"])
            self.assertIn(loose / "biome_scenery_footprints_v1.acbf", biome.inputs)
            for retired in ("compact biome regional footprints", "compact biome regional source",
                            "build compact biome coverage"):
                self.assertFalse(any(step.label == retired for step in steps), retired)
            self.assertNotIn("payload/environment/biome/biome_compact_coverage.acbc",
                             production.RUNTIME_LOOSE_FILES)
            self.assertIn(pack.REPO / "tests" / "water" / "p0", water.producer_inputs)
            self.assertIn(pack.REPO / "tests" / "biome" / "p0" / "contracts_v1",
                          biome.producer_inputs)
            # The Python producers' code is their import closure, which reaches the shared modules.
            from tools.rendition.cookless_export_cache_v1 import _python_import_closure
            for producer, module in ((water, "tools/rendition/catalog_v1.py"),
                                     (biome, "tools/water/contracts_v1.py")):
                self.assertIn((pack.REPO / module).resolve(),
                              _python_import_closure(producer.producer_script, root=pack.REPO))

    def test_python_producer_fingerprint_follows_what_changes_its_output(self):
        """#7427: a Python producer's step reruns for a code or data change it runs on, not for a
        comment or docstring edit, or an edit to a module beside it that it never imports."""
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            package = root / "tools" / "fake"
            package.mkdir(parents=True)
            (root / "tools" / "__init__.py").write_text("", encoding="ascii")
            (package / "__init__.py").write_text("", encoding="ascii")
            script = package / "produce.py"
            script.write_text("from tools.fake import shared\n\ndef main():\n"
                              "    from . import lazy\n    return shared.SCALE\n", encoding="ascii")
            shared = package / "shared.py"
            shared.write_text('"""Shared."""\nSCALE = 2  # the factor\n', encoding="ascii")
            (package / "lazy.py").write_text("OFFSET = 1\n", encoding="ascii")
            unrelated = package / "preview.py"
            unrelated.write_text("WIDTH = 640\n", encoding="ascii")
            table = package / "table.json"
            table.write_text("{}", encoding="ascii")
            output = root / "out.bin"
            cache = root / "cache.json"
            step = pack.ExportStep("python producer", ("python", str(script)), (output,),
                                   producer_script=script, producer_inputs=(package,),
                                   uses_datpipe=False)
            calls = []

            def run(label, command, timings):
                calls.append(label)
                output.write_bytes(b"out")
                return True

            def export():
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", []))
                return len(calls)

            with mock.patch.object(pack, "REPO", root), \
                    mock.patch.object(pack, "_run", side_effect=run):
                self.assertEqual(export(), 1)
                shared.write_text('"""Shared, reworded."""\n\n# moved\nSCALE = 2\n', encoding="ascii")
                unrelated.write_text("WIDTH = 1280\n", encoding="ascii")
                self.assertEqual(export(), 1, "comment, docstring or unimported-module edit")
                shared_stat = shared.stat()
                shared.write_bytes(shared.read_bytes().replace(b"SCALE = 2", b"SCALE = 3"))
                os.utime(shared, ns=(shared_stat.st_atime_ns, shared_stat.st_mtime_ns))
                self.assertEqual(export(), 2, "same-size imported code edit, even with preserved mtime")
                (package / "lazy.py").write_text("OFFSET = 2\n", encoding="ascii")
                self.assertEqual(export(), 3, "a module it imports lazily")
                table.write_text('{"a": 1}', encoding="ascii")
                self.assertEqual(export(), 4, "data beside it")

    def test_export_cache_hits_and_invalidates_inputs_or_missing_outputs(self):
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            source = root / "source.bin"
            producer = root / "producer.py"
            output = root / "corpus.accontent"
            cache = root / "cache.json"
            source.write_bytes(b"source-v1")
            producer.write_bytes(b"producer-v1")
            step = pack.ExportStep(
                label="test corpus",
                command=("fake-export",),
                outputs=(output,),
                inputs=(source,),
                producer_inputs=(producer,),
                uses_datpipe=False,
            )
            calls = []

            def run(label, command, timings):
                calls.append((label, command))
                output.write_bytes(b"corpus:" + source.read_bytes())
                timings.append((label, 0.01, 0))
                return True

            with mock.patch.object(pack, "_run", side_effect=run):
                timings = []
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", timings))
                self.assertEqual(len(calls), 1)

                # Identical inputs and intact output are a cache hit.
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", timings))
                self.assertEqual(len(calls), 1)
                self.assertEqual(timings[-1][0], "test corpus (cached)")

                # An explicit upstream input change invalidates the step.
                source.write_bytes(b"source-v2")
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", timings))
                self.assertEqual(len(calls), 2)

                # A transitive producer change also invalidates the step.
                producer.write_bytes(b"producer-v2")
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", timings))
                self.assertEqual(len(calls), 3)

                # A missing declared output is repaired even when the fingerprint still matches.
                output.unlink()
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", timings))
                self.assertEqual(len(calls), 4)

                # The force path runs and refreshes the cache despite a valid entry.
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", timings, use_cache=False))
                self.assertEqual(len(calls), 5)

    def test_export_cache_rejects_success_that_leaves_a_stale_output(self):
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            output = root / "corpus.accontent"
            cache = root / "cache.json"
            step = pack.ExportStep("test corpus", ("fake-export",), (output,))

            def write_output(label, command, timings):
                output.write_bytes(b"fresh corpus")
                return True

            with mock.patch.object(pack, "_run", side_effect=write_output):
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", []))

            # Clean-output execution removes the old artifact. A producer that reports success without
            # recreating it is rejected and cannot bless stale bytes under the current fingerprint.
            with mock.patch.object(pack, "_run", return_value=True):
                self.assertFalse(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", [], use_cache=False))
            self.assertFalse(output.exists())

            with mock.patch.object(pack, "_run", side_effect=write_output) as retry:
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", []))
                retry.assert_called_once()

    def export_linked_into_a_set(self, root: Path):
        """Export one corpus, then hard-link and seal it into a stand-in Local set, as a player
        install's activation does. The producer writes its output name in place ("wb"), as most
        datpipe writers do, so it only succeeds when the step has cleared that name."""
        from tools.rendition import activation_v1 as activation
        from tools.rendition import cookless_content_pack_v1 as pack
        output = root / "corpus.accontent"
        step = pack.ExportStep("test corpus", ("fake-export",), (output,))
        payload = [b"corpus v1"]

        def write_in_place(label, command, timings):
            with open(output, "wb") as stream:
                stream.write(payload[0])
            return True

        def export(producer=write_in_place, datpipe="datpipe-v1"):
            with mock.patch.object(pack, "_run", side_effect=producer) as run:
                succeeded = pack._run_cached_export_steps(
                    [step], root / "cache.json", "dat-v1", datpipe, [])
            return succeeded, run.call_count

        self.assertEqual(export(), (True, 1))
        held = root / "set-corpus.accontent"
        os.link(output, held)
        activation._seal(held)
        return output, held, payload, write_in_place, export

    def assert_sealed(self, path: Path):
        if os.name == "nt" or os.geteuid() != 0:
            for mode in ("r+b", "ab", "wb"):
                with self.assertRaises(PermissionError, msg=mode), open(path, mode):
                    pass

    def test_identical_reexport_keeps_the_file_a_linked_set_shares(self):
        # A datpipe change reruns every datpipe step; output identical to the file a Local set
        # links must leave the cache's name on that file, still sealed, so the sets keep sharing it.
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            output, held, _, _, export = self.export_linked_into_a_set(root)
            # A running game holds its own set's link open (Python's open does not share delete).
            with open(held, "rb"):
                self.assertEqual(export(datpipe="datpipe-v2"), (True, 1))
            self.assertTrue(os.path.samefile(output, held))
            self.assertEqual(os.stat(held).st_nlink, 2)
            self.assertEqual(held.read_bytes(), b"corpus v1")
            self.assert_sealed(output)
            self.assertEqual(sorted(path.name for path in root.iterdir()),
                             ["cache.json", "corpus.accontent", "set-corpus.accontent"])
            # The committed entry describes the kept file: the next run is a cache hit.
            self.assertEqual(export(datpipe="datpipe-v2"), (True, 0))

    def test_changed_reexport_gives_the_cache_a_new_file_and_the_set_keeps_its_bytes(self):
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            output, held, payload, _, export = self.export_linked_into_a_set(root)
            payload[0] = b"corpus v2"
            self.assertEqual(export(datpipe="datpipe-v2"), (True, 1))
            self.assertEqual(output.read_bytes(), b"corpus v2")
            self.assertEqual(held.read_bytes(), b"corpus v1")
            self.assertFalse(os.path.samefile(output, held))
            self.assertEqual(os.stat(held).st_nlink, 1)
            self.assert_sealed(held)
            self.assertEqual(sorted(path.name for path in root.iterdir()),
                             ["cache.json", "corpus.accontent", "set-corpus.accontent"])

    def test_a_failed_or_interrupted_reexport_blesses_nothing_and_the_retry_still_shares(self):
        class Interrupted(BaseException):
            """The processor dying mid-step: no handler in the step runs."""

        for ending in ("failed", "interrupted"):
            with self.subTest(ending), tempfile.TemporaryDirectory() as tmp:
                root = Path(tmp)
                output, held, _, write_in_place, export = self.export_linked_into_a_set(root)

                def partial(label, command, timings):
                    with open(output, "wb") as stream:
                        stream.write(b"corpus")
                    if ending == "interrupted":
                        raise Interrupted()
                    timings.append((label, 0.01, 7))
                    return False

                if ending == "interrupted":
                    with self.assertRaises(Interrupted):
                        export(partial, datpipe="datpipe-v2")
                else:
                    self.assertEqual(export(partial, datpipe="datpipe-v2"), (False, 1))
                self.assertEqual(output.read_bytes(), b"corpus")
                self.assertEqual(held.read_bytes(), b"corpus v1")
                # Nothing was committed, so the next run reruns the step; reproducing the set's
                # bytes, it puts the set's file back under the cache's name.
                self.assertEqual(export(datpipe="datpipe-v2"), (True, 1))
                self.assertTrue(os.path.samefile(output, held))
                self.assert_sealed(output)
                self.assertEqual(sorted(path.name for path in root.iterdir()),
                                 ["cache.json", "corpus.accontent", "set-corpus.accontent"])

    def test_a_refused_restore_leaves_the_step_uncached_so_the_next_run_restores(self):
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            output, held, _, _, export = self.export_linked_into_a_set(root)
            replace = os.replace

            def refuse_restore(source, destination):
                if Path(destination) == output:
                    raise PermissionError("held by a scanner")
                replace(source, destination)

            # The step still succeeds: its output name holds this run's (identical) bytes.
            with mock.patch.object(pack.os, "replace", side_effect=refuse_restore):
                self.assertEqual(export(datpipe="datpipe-v2"), (True, 1))
            self.assertEqual(output.read_bytes(), b"corpus v1")
            self.assertFalse(os.path.samefile(output, held))
            # It was not cached, so the next run reruns it and puts the set's file back.
            self.assertEqual(export(datpipe="datpipe-v2"), (True, 1))
            self.assertTrue(os.path.samefile(output, held))
            self.assertEqual(sorted(path.name for path in root.iterdir()),
                             ["cache.json", "corpus.accontent", "set-corpus.accontent"])
            self.assertEqual(export(datpipe="datpipe-v2"), (True, 0))

    def test_a_step_still_reads_its_previous_output_while_it_waits_aside(self):
        # The water step feeds its previous report back to its producer.
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            report = root / "report.json"
            step = pack.ExportStep("water", ("fake-water",), (report,), previous_output=report,
                                   previous_output_args=("--previous", "{previous_output}"))
            seen = []

            def run(label, command, timings):
                if "--previous" in command:
                    seen.append(Path(command[command.index("--previous") + 1]).read_bytes())
                report.write_bytes(b"report %d" % len(seen))
                return True

            with mock.patch.object(pack, "_run", side_effect=run):
                for datpipe in ("datpipe-v1", "datpipe-v2"):
                    self.assertTrue(pack._run_cached_export_steps(
                        [step], root / "cache.json", "dat-v1", datpipe, []))
            self.assertEqual(seen, [b"report 0"])
            self.assertEqual(report.read_bytes(), b"report 1")

    def test_export_cache_failed_force_run_must_retry(self):
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            output = root / "corpus.accontent"
            cache = root / "cache.json"
            step = pack.ExportStep("test corpus", ("fake-export",), (output,))

            def write_output(label, command, timings):
                output.write_bytes(b"fresh corpus")
                return True

            with mock.patch.object(pack, "_run", side_effect=write_output):
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", []))
            with mock.patch.object(pack, "_run", return_value=False):
                self.assertFalse(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", [], use_cache=False))

            # The failed force run evicted the old entry before execution, so normal mode retries.
            with mock.patch.object(pack, "_run", side_effect=write_output) as retry:
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", []))
                retry.assert_called_once()

    def test_export_cache_missing_fingerprint_input_fails_cleanly(self):
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            step = pack.ExportStep(
                "test corpus", ("fake-export",), (root / "out.accontent",),
                producer_inputs=(root / "missing-producer.py",), uses_datpipe=False)
            with mock.patch.object(pack, "_run") as run:
                self.assertFalse(pack._run_cached_export_steps(
                    [step], root / "cache.json", "dat-v1", "datpipe-v1", []))
                run.assert_not_called()

    def test_export_cache_datpipe_identity_invalidates_datpipe_step(self):
        from tools.rendition import cookless_content_pack_v1 as pack
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            output = root / "corpus.accontent"
            cache = root / "cache.json"
            step = pack.ExportStep(
                label="datpipe corpus",
                command=("fake-datpipe",),
                outputs=(output,),
            )
            calls = []

            def run(label, command, timings):
                calls.append(command)
                output.write_bytes(b"corpus")
                return True

            with mock.patch.object(pack, "_run", side_effect=run):
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", []))
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v1", "datpipe-v1", []))
                self.assertEqual(len(calls), 1)

                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v2", "datpipe-v1", []))
                self.assertTrue(pack._run_cached_export_steps(
                    [step], cache, "dat-v2", "datpipe-v2", []))
                self.assertEqual(len(calls), 3)


if __name__ == "__main__":
    unittest.main()
