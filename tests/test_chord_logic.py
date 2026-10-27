"""The Cherd machine's chord rules, run on the host against a table of expected chords."""
import os
import subprocess
import tempfile
import unittest
from pathlib import Path

from tooling.pipeline import ROOT
from test_sample_services import HOST_CXX


class ChordLogic(unittest.TestCase):
    @unittest.skipUnless(HOST_CXX, 'No working host C++ compiler (set OPXY_TEST_HOST_CXX)')
    def test_every_degree_modifier_and_scale_makes_the_expected_chord(self):
        platform = ROOT / 'sdk/platform/opxy-1.2.0'
        with tempfile.TemporaryDirectory(prefix='chord-logic-') as directory:
            binary = Path(directory) / ('test.exe' if os.name == 'nt' else 'test')
            hidden = dict(creationflags=subprocess.CREATE_NO_WINDOW) if os.name == 'nt' else {}
            result = subprocess.run([HOST_CXX, '-std=c++11', '-O2', '-Wall', '-Werror', '-I' + str(ROOT / 'sdk/include'),
                                     '-I' + str(platform), str(ROOT / 'tests/fixtures/chord_logic.cpp'), '-o', str(binary)],
                                    capture_output=True, text=True, timeout=120, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
            result = subprocess.run([str(binary)], capture_output=True, text=True, timeout=30, **hidden)
            self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == '__main__':
    unittest.main()
