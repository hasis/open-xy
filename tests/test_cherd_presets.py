"""Cherd's shipped presets set what their names say: each preset file is decoded the way the hook reads its controls."""
import json
import os
import re
import subprocess
import tempfile
import unittest
from pathlib import Path

from tooling.pipeline import ROOT
from test_sample_services import HOST_CXX

PRESETS = ROOT / 'machines/cherd/presets'
PROBE = (ROOT / 'sdk/platform/opxy-1.2.1/chord_probe.cpp').read_text(encoding='utf-8')
DISPLAY = (ROOT / 'machines/cherd/display.cpp').read_text(encoding='utf-8')
LOGIC = (ROOT / 'sdk/platform/opxy-1.2.1/chord_logic.hpp').read_text(encoding='utf-8')

SCALES = ['off'] + re.findall(r'"([^"]+)"', re.search(r'scale_names\[\d+\] = \{(.*?)\};', DISPLAY, re.S).group(1))[1:]
NAMES = re.findall(r'"([^"]*)"', re.search(r'const char\* const names\[\d+\] = \{(.*?)\};', DISPLAY, re.S).group(1))
PITCH = {'C': 0, 'Db': 1, 'D': 2, 'Eb': 3, 'E': 4, 'F': 5, 'Gb': 6, 'G': 7, 'Ab': 8, 'A': 9, 'Bb': 10, 'B': 11}
SPREAD = {'close': 0, 'open': 1, 'wide': 2, 'bass': 3}

# What each preset should set: key, scale name, spread, Flow (0 off, 1 color, 2 jazz, then pop, soul, gospel, bossa, ambient, blues, rock, monk, django), Smooth, lead mode.
EXPECTED = {
    'pop-majors': ('C', 'major', 'close', 0, 0, 0),
    'minor-mood': ('A', 'minor', 'close', 0, 0, 0),
    'jazz-smooth': ('C', 'major', 'close', 2, 1, 0),
    'monk-mood': ('C', 'off', 'close', 10, 0, 0),
    'wide-ballad': ('C', 'major', 'wide', 1, 0, 0),
    'bass-hall': ('C', 'major', 'bass', 0, 0, 0),
    'dorian-groove': ('D', 'dor', 'close', 1, 1, 0),
    'blues-twelve-bar': ('C', 'blues', 'close', 0, 0, 0),
    'harmonic-spice': ('A', 'harm', 'close', 2, 1, 0),
    'lydian-lift': ('F', 'lyd', 'open', 1, 0, 0),
    'pentatonic-calm': ('C', 'pent', 'open', 0, 0, 0),
    'lead-d-major': ('D', 'major', 'close', 0, 0, 1),
    'lead-bb-dorian': ('Bb', 'dor', 'close', 0, 0, 1),
    'bossa-nova': ('F', 'major', 'close', 6, 0, 0),
    'nineties-rock': ('G', 'major', 'close', 9, 0, 0),
    'gospel-hands': ('C', 'major', 'open', 5, 1, 0),
}
# The chords a preset plays on its key's first, fourth and fifth degrees.
CHORDS = {
    'pop-majors': ['', '', ''], 'minor-mood': ['-', '-', '-'], 'jazz-smooth': ['^9', '^9', '9'], 'dorian-groove': ['-', '', '-'],
    'bossa-nova': ['6', '6', '9'], 'monk-mood': ['69', '^#11', '7b9'], 'nineties-rock': ['5', '5', '5'], 'gospel-hands': ['^9', '^9', 'SUS4'],
    'blues-twelve-bar': ['', '', ''], 'lydian-lift': ['', '', '^7']}   # Color Flow gives the fifth (C in F lydian) its diatonic seventh, B


class CherdPresets(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        if not HOST_CXX:
            raise unittest.SkipTest('No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
        cls.directory = tempfile.TemporaryDirectory(prefix='cherd-presets-')
        cls.binary = Path(cls.directory.name) / ('test.exe' if os.name == 'nt' else 'test')
        result = subprocess.run([HOST_CXX, '-std=c++11', '-O2', '-Wall', '-Werror', '-I' + str(ROOT / 'sdk/include'),
                                 '-I' + str(ROOT / 'sdk/platform/opxy-1.2.1'), str(ROOT / 'tests/fixtures/cherd_preset.cpp'),
                                 '-o', str(cls.binary)], capture_output=True, text=True, timeout=120)
        assert result.returncode == 0, result.stdout + result.stderr

    @classmethod
    def tearDownClass(cls):
        cls.directory.cleanup()

    def decode(self, params):
        result = subprocess.run([str(self.binary)] + [str(p) for p in params], capture_output=True, text=True, timeout=30)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        lines = result.stdout.splitlines()
        values = dict(item.split('=') for item in lines[0].split())
        chords = [NAMES[int(re.search(r'name=(\d+)', line).group(1))] for line in lines[1:]]
        return {k: int(v) for k, v in values.items()}, chords

    def test_the_hook_still_decodes_the_controls_as_the_fixture_does(self):
        for line in ("u32 twelfths(i32 value) { return value < 0 ? 0 : ((static_cast<u32>(value) >> 16) * 12) >> 15; }",
                     "u32 eighths(i32 value) { return value < 0 ? 0 : static_cast<u32>(value) >> 28; }",
                     "lead_mode(u32 track) { return control(track, kMode) >= 0x40000000; }",
                     "const u32 flow = chord_logic::flow_zone_of(control(track, kFlow));"):
            self.assertIn(line, PROBE)
        self.assertIn('const u32 kKey = 0, kScale = 1, kSpread = 2, kTarget = 3, kMode = 4, kFlow = 5, kSmooth = 6;', PROBE)
        definition = json.loads((ROOT / 'machines/cherd/definition.json').read_text())
        self.assertEqual([p['id'] for p in definition['parameters']][:7], ['key', 'scale', 'spread', 'target', 'mode', 'flow', 'smooth'])

    def test_every_preset_file_is_expected_and_every_expected_preset_has_a_file(self):
        self.assertEqual(sorted(p.stem for p in PRESETS.glob('*.json')), sorted(EXPECTED))

    def test_each_preset_sets_what_its_name_says(self):
        for name, (key, scale, spread, flow, smooth, lead) in EXPECTED.items():
            params = json.loads((PRESETS / (name + '.json')).read_text())['engine']['params']
            values, _ = self.decode(params)
            got = (values['key'], SCALES[values['scale']], values['spread'], values['flow'], values['smooth'], values['lead'])
            self.assertEqual(got, (PITCH[key], scale, SPREAD[spread], flow, smooth, lead), name)

    def test_the_chords_a_preset_plays_are_the_ones_its_scale_gives(self):
        for name, chords in CHORDS.items():
            params = json.loads((PRESETS / (name + '.json')).read_text())['engine']['params']
            self.assertEqual(self.decode(params)[1], chords, name)

    def test_the_preset_files_match_the_built_in_presets(self):
        definition = json.loads((ROOT / 'machines/cherd/definition.json').read_text())
        ids = [p['id'] for p in definition['parameters']]
        for label, values in definition['presets'].items():
            stem = re.sub(r'[^a-z0-9]+', '-', label.lower()).strip('-')
            params = json.loads((PRESETS / (stem + '.json')).read_text())['engine']['params']
            self.assertEqual(params, [int(values[i] * 32767 + 0.5) for i in ids] + [0] * (8 - len(ids)), label)

    def test_a_preset_is_a_device_preset_of_cherd(self):
        for path in PRESETS.glob('*.json'):
            preset = json.loads(path.read_text())
            self.assertEqual((preset['type'], preset['version'], preset['platform'], preset['regions']), ('cherd', 4, 'OP-XY', []))
            self.assertTrue(all(0 <= n <= 32767 and isinstance(n, int) for n in preset['engine']['params']))


if __name__ == '__main__':
    unittest.main()
