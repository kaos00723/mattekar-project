"""Weenie variants (ADR 0045): a Setup retail draws as unrelated things takes a payload per group of weenies. The
rows weenie_variants writes, the pipeline's payload and retail-weenies rows, and release seeing a variant's
directory."""
import json
import tempfile
import unittest
from argparse import Namespace
from pathlib import Path

from tools.items import payload_store, pipeline, weenie_variants

BUNDLE = '0x020006FF'
OWN_ROW = {'setup_id': BUNDLE, 'directory': 'salvage-bundle', 'batch': 'props-batch-24'}
EMPTY = {'version': 1, 'items': []}


def payload_args(**overrides):
    return Namespace(**{'batch': '', 'finish_surface': [], 'materials': False, 'weenies': '', **overrides})


class WeenieVariantRowTest(unittest.TestCase):
    def test_weenie_ids_parse_and_refuse_junk(self):
        self.assertEqual(weenie_variants.parse_wcids('7701, 5762,7701'), [5762, 7701])
        for text in ('', '0', '-3', 'snow', '57.5', '4294967296'):
            with self.assertRaises(ValueError, msg=text):
                weenie_variants.parse_wcids(text)

    def test_a_weenie_moves_to_the_last_entry_that_claims_it(self):
        row = weenie_variants.with_variant(OWN_ROW, 'snowball', [5762, 7701], 'props-batch-24')
        row = weenie_variants.with_variant(row, 'sealed-bag', [9000], '')
        row = weenie_variants.with_retail(row, [7701, 49431])
        self.assertEqual(row['weenies'], [
            {'directory': 'sealed-bag', 'wcids': [9000]},
            {'directory': 'snowball', 'wcids': [5762], 'batch': 'props-batch-24'},
            {'retail': True, 'wcids': [7701, 49431]}])
        # A variant given back its weenie takes it from the retail entry; an entry left with none drops.
        row = weenie_variants.with_variant(row, 'snowball', [5762, 7701], 'props-batch-24')
        row = weenie_variants.with_variant(row, 'iceball', [9000], '')
        self.assertEqual(row['weenies'], [
            {'directory': 'iceball', 'wcids': [9000]},
            {'directory': 'snowball', 'wcids': [5762, 7701], 'batch': 'props-batch-24'},
            {'retail': True, 'wcids': [49431]}])
        self.assertEqual(weenie_variants.directories(row), {'iceball', 'snowball'})

    def test_a_variant_needs_its_own_directory_and_a_weenie(self):
        for slug, wcids in (('salvage-bundle', [5762]), ('snowball', [])):
            with self.assertRaises(ValueError):
                weenie_variants.with_variant(OWN_ROW, slug, wcids, '')


class WeenieVariantPipelineTest(unittest.TestCase):
    def test_the_pipeline_writes_a_variant_onto_the_accepted_row(self):
        catalog = {'version': 1, 'items': [OWN_ROW]}
        row = pipeline.payload_row(BUNDLE, 'snowball', 'snowball', payload_args(weenies='5762'), catalog, catalog,
                                   EMPTY)
        self.assertEqual(row['weenies'], [{'directory': 'snowball', 'wcids': [5762]}])
        # A refit of the Setup's own payload keeps its variants.
        accepted = {'version': 1, 'items': [row]}
        refit = pipeline.payload_row(BUNDLE, 'salvage-bundle', '', payload_args(), accepted, accepted, EMPTY)
        self.assertEqual(refit['weenies'], row['weenies'])
        # Refused: a Setup without its own payload, another payload's directory, a variant's directory reused.
        with self.assertRaises(SystemExit):
            pipeline.payload_row(BUNDLE, 'snowball', 'snowball', payload_args(weenies='5762'), EMPTY, EMPTY, EMPTY)
        with self.assertRaises(SystemExit):
            pipeline.payload_row(BUNDLE, 'salvage-bundle', 'snowball', payload_args(weenies='5762'), catalog,
                                 catalog, EMPTY)
        other = {'version': 1, 'items': [row, {'setup_id': '0x02000181', 'directory': 'sack'}]}
        with self.assertRaises(SystemExit):
            pipeline.payload_row('0x02000181', 'snowball', '', payload_args(), other, other, EMPTY)

    def test_release_sees_a_variants_payload_directory(self):
        row = weenie_variants.with_retail(weenie_variants.with_variant(OWN_ROW, 'snowball', [5762], ''), [49431])
        with tempfile.TemporaryDirectory() as root:
            items = Path(root)
            (items / 'registrations.json').write_text(json.dumps({'version': 1, 'items': [row]}), encoding='utf-8')
            self.assertEqual(payload_store.registered(items), {'salvage-bundle', 'snowball'})


if __name__ == '__main__':
    unittest.main()
