"""Fast negative controls for the test selector and audio checks."""

from pathlib import Path
import struct
import tempfile
import unittest
from unittest.mock import patch
import wave

from run import affected_labels, changed_paths
from stress.wav_check import check_wav, validate, validate_impulses


class SelectionTest(unittest.TestCase):
    def test_untracked_files_and_multiple_areas(self):
        with patch("run.subprocess.check_output", side_effect=[
            b"src/core/DataFile.cpp\0README.md\0", b"tests/src/core/DelayLineTest.cpp\0"
        ]):
            changed = changed_paths("HEAD")
        self.assertEqual(affected_labels(changed), {"fast", "workflow", "audio", "project", "plugins"})

    def test_unknown_and_empty_changes_select_everything(self):
        self.assertFalse(affected_labels(set()))
        self.assertFalse(affected_labels({"src/gui/Piano.cpp", "src/new/Feature.cpp"}))

    def test_editing_test_itself_selects_its_suite(self):
        self.assertIn("plugins", affected_labels({"tests/src/core/Lv2HostClientTest.cpp"}))
        self.assertIn("gui", affected_labels({"tests/src/gui/SubWindowTest.cpp"}))


class WavCheckTest(unittest.TestCase):
    def setUp(self):
        temp = tempfile.TemporaryDirectory()
        self.addCleanup(temp.cleanup)
        self.path = Path(temp.name) / "pulses.wav"

    def write_pcm(self, data):
        with wave.open(str(self.path), "wb") as wav:
            wav.setparams((2, 2, 48000, 0, "NONE", "not compressed"))
            wav.writeframes(data)

    def test_detect_changed_audio(self):
        expected = {2: (8192, 0), 4096: (0, -4096)}
        for case, markers in {
            "correct": expected,
            "shifted": {3: (8192, 0), 4097: (0, -4096)},
            "missing": {2: (8192, 0)},
            "swapped": {2: (0, 8192), 4096: (-4096, 0)},
            "gain": {2: (4096, 0), 4096: (0, -4096)},
            "extra": {**expected, 4098: (0, 2048)},
        }.items():
            with self.subTest(case=case):
                pcm = bytearray(4100 * 4)
                for index, values in markers.items():
                    struct.pack_into("<hh", pcm, index * 4, *values)
                self.write_pcm(pcm)
                self.assertEqual(validate(check_wav(str(self.path))), [])
                errors = validate_impulses(self.path, expected)
                self.assertEqual(bool(errors), case != "correct", errors)

    def test_reject_partial_stereo_frame(self):
        self.write_pcm(struct.pack("<hhh", 12, 13, 14))
        self.assertIn("incomplete audio frame", check_wav(str(self.path)).error)


if __name__ == "__main__":
    unittest.main()
