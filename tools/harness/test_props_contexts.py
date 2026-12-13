"""The props context survey (batch 24): every weenie drawing a Setup, grouped by the texture set it draws it in."""
import unittest

from tools.props import contexts

LUMP = 0x020006FF
FROST = 0x10000181


def weenie(wcid, name, clothing_base=None, palette=None, setup=LUMP):
    entry = {'wcid': wcid, 'classname': name.lower().replace(' ', ''), 'name': name, 'setup': setup}
    if clothing_base:
        entry['clothing_base'] = clothing_base
    if palette:
        entry['palette_template'] = palette
    return entry


class ContextSurveyTest(unittest.TestCase):
    def test_weenies_group_by_the_texture_set_they_draw(self):
        weenies = [weenie(1, 'Salvage Bundle'), weenie(2, 'Hops'), weenie(3, 'Sealed Bag of Salvage', FROST, 2),
                   weenie(4, 'Snowball', FROST, 61), weenie(5, 'Snowball', FROST, 61),
                   weenie(6, 'Same Textures', 0x10000999), weenie(7, 'Mystery', 0x10000666),
                   weenie(8, 'A Sword', setup=0x02000125)]
        asked = []

        def changes_for(base):
            asked.append(base)
            return {FROST: [{'old': 0x05000ADD, 'new': 0x05001876}, {'old': 0x05000ADE, 'new': 0x05000ADE}],
                    0x10000999: [{'old': 0x05000ADD, 'new': 0x05000ADD}]}.get(base)

        found = contexts.groups(weenies, LUMP, changes_for)
        self.assertEqual(sorted(asked), [0x10000181, 0x10000666, 0x10000999], 'each ClothingBase asked once')
        by_set = {str(group['textures']): group for group in found}
        own = by_set[contexts.OWN]
        self.assertEqual(own['wcids'], [1, 2, 6], 'a ClothingBase that changes nothing draws the own textures')
        frost = found[0]
        self.assertEqual(frost['textures'], (('0x05000ADD', '0x05001876'),))
        self.assertEqual(frost['names'][0], ('Snowball', 2))
        self.assertEqual(dict(frost['palettes']), {61: 2, 2: 1})
        self.assertEqual(by_set['unknown']['wcids'], [7])
        advice = contexts.advice(found)
        self.assertIn('3 texture sets', advice)
        self.assertIn('2 palettes', advice)
        self.assertEqual(contexts.advice(contexts.groups(weenies[:2], LUMP, changes_for)), 'one look: one payload')
        report = contexts.markdown('batch-24', [({'key': 'salvage-bag', 'setup': '0x020006FF'}, found)])
        self.assertIn('0x05000ADD->0x05001876 (via 0x10000181)', report)


if __name__ == '__main__':
    unittest.main()
