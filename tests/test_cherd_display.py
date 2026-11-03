"""Cherd's screen: every chord name can be drawn, in the dots it has, within the screen, and the lists agree with the chord rules."""
import re
import unittest

from tooling.pipeline import ROOT

DISPLAY = (ROOT / 'machines/cherd/display.cpp').read_text(encoding='utf-8')
LOGIC = (ROOT / 'sdk/platform/opxy-1.2.1/chord_logic.hpp').read_text(encoding='utf-8')


def strings(name):
    body = re.search(r'const char\* const ' + name + r'\[\d+\] = \{(.*?)\};', DISPLAY, re.S).group(1)
    return re.findall(r'"([^"]*)"', body)


def constant(name):
    return int(re.search(r'\b' + name + r' = (\d+)', DISPLAY).group(1))


def glyphs():
    table = {}
    for char, rows, width in re.findall(r"case '(.)': return \{\{([^}]*)\}, (\d)\}", DISPLAY):
        table[char] = ([int(r, 16) for r in rows.split(',')], int(width))
    return table


def bits(rows):
    return sum(bin(r).count('1') for r in rows)


class CherdDisplay(unittest.TestCase):
    def test_the_name_list_matches_the_chord_rules(self):
        enum = re.search(r'enum Name : u32 \{(.*?)\};', LOGIC, re.S).group(1)
        self.assertEqual(len(strings('names')), len(re.findall(r'\bn_\w+', enum)))
        count = int(re.search(r'scale_count = (\d+)', LOGIC).group(1))
        self.assertEqual(len(strings('scale_names')), count + 1)
        self.assertEqual(len(strings('root_names')), 12)
        # and the screen's guard against a name it does not have lets every one through
        self.assertEqual(int(re.search(r'if \(name > (\d+)\) name = 0;', DISPLAY).group(1)), len(strings('names')) - 1)

    def test_the_modifier_key_tables_agree_with_the_chord_rules(self):
        enum = re.search(r'enum Modifier : u32 \{(.*?)\};', LOGIC, re.S).group(1)
        number = {name.strip(): i for i, name in enumerate(enum.split(','))}

        def logic_table(name):
            body = re.search(r'const u32 ' + name + r'\[\d+\] = \{(.*?)\};', LOGIC, re.S).group(1)
            return [number[item.strip()] if item.strip() in number else int(item.strip()) for item in body.split(',')]

        def display_table(name):
            return [int(item) for item in re.search(r'const u32 ' + name + r'\[\d+\] = \{(.*?)\};', DISPLAY, re.S).group(1).split(',')]

        for name in ('left_modifier',):
            self.assertEqual(display_table(name), logic_table(name), name)
        self.assertEqual(len(strings('modifier_names')), len(number))

    def test_every_character_of_every_name_has_a_glyph(self):
        known = glyphs()
        for label in strings('names') + strings('modifier_names'):
            for char in label:
                self.assertIn(char, known, 'no dot glyph for %r in %r' % (char, label))

    def test_the_flat_and_the_sharp_fit_their_dots(self):
        for glyph in ('flat', 'sharp'):
            rows = re.search(r'unsigned char %s\[5\] = \{([^}]*)\}' % glyph, DISPLAY).group(1)
            self.assertLessEqual(bits([int(r, 16) for r in rows.split(",")]), constant('flat_dots'))

    def test_every_name_fits_its_dots_and_the_screen(self):
        known = glyphs()
        pitch, dot, gap = constant('glyph_pitch'), constant('dot_diameter'), constant('glyph_gap')
        letter_width = 4 * constant('letter_pitch') + dot + 4
        flat_width = 2 * constant('flat_pitch') + dot
        pool = constant('name_dots')
        for label in strings('names') + strings('modifier_names'):
            dots = sum(bits(known[c][0]) for c in label)
            self.assertLessEqual(dots, pool, '%r needs %d dots, the pool has %d' % (label, dots, pool))
            width = sum((known[c][1] - 1) * pitch + dot + (gap if i < len(label) - 1 else 0) for i, c in enumerate(label))
            for root in strings('root_names'):
                total = letter_width + (gap + flat_width if len(root) > 1 else 0) + (2 * gap + width if label else 0)
                self.assertLess(total, 460, '%s%s is %d pixels wide' % (root, label, total))

    def test_the_screen_decodes_the_chord_word_the_way_the_logic_packs_it(self):
        # chord_logic.hpp pack(): root class 4 bits, notes 12, name 6, target 4, held 4, sharp 1, sounding 1.
        for expression in ('packed & 0xf', 'packed >> 4 & 0xfff', 'packed >> 16 & 0x3f', 'packed >> 22 & 0xf', 'packed >> 26 & 0xf',
                           'packed >> 30 & 1', 'packed >> 31 & 1'):
            self.assertIn(expression, DISPLAY)
        for field in ('(s.root_class & 0xf)', '(s.notes & 0xfff) << 4', '(s.name & 0x3f) << 16', '(s.target & 0xf) << 22',
                      '(s.held & 0xf) << 26', '1u << 30', '1u << 31'):
            self.assertIn(field, LOGIC)

    def test_the_root_letters_fit_their_dots(self):
        rows = re.search(r'const unsigned char letters\[7\]\[7\] = \{(.*?)\};', DISPLAY, re.S).group(1)
        letters = [[int(x, 16) for x in re.findall(r'0x[0-9a-f]+', group)] for group in re.findall(r'\{([^{}]*)\}', rows)]
        self.assertEqual(len(letters), 7)
        for letter in letters:
            self.assertLessEqual(bits(letter), constant('letter_dots'))
        flat = [int(x, 16) for x in re.search(r'const unsigned char flat\[5\] = \{(.*?)\}', DISPLAY).group(1).replace(' ', '').split(',')]
        self.assertLessEqual(bits(flat), constant('flat_dots'))
        che = [int(x, 16) for x in re.search(r'const unsigned char che\[7\] = \{(.*?)\}', DISPLAY).group(1).replace(' ', '').split(',')]
        self.assertLessEqual(bits(che), constant('letter_dots'))


if __name__ == '__main__':
    unittest.main()
