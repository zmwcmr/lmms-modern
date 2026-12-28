"""Isolated save and stereo render regressions for the built LMMS executable."""

from __future__ import annotations

import os
from pathlib import Path
import struct
import subprocess
import sys
import tempfile
import unittest
import wave
import xml.etree.ElementTree as ET

from stress.wav_check import check_wav, validate, validate_impulses

TESTS = Path(__file__).resolve().parent


class CliCase(unittest.TestCase):
    def setUp(self):
        tmp = tempfile.TemporaryDirectory(prefix="lmms cli ")
        self.addCleanup(tmp.cleanup)
        self.root = Path(tmp.name)
        self.env = os.environ.copy()
        for key in ("DISPLAY", "WAYLAND_DISPLAY"):
            self.env.pop(key, None)
        for key in ("HOME", "XDG_CONFIG_HOME", "XDG_DATA_HOME", "XDG_CACHE_HOME", "XDG_RUNTIME_DIR"):
            directory = self.root / key
            directory.mkdir(mode=0o700)
            self.env[key] = str(directory)
        plugins = self.root / "empty-plugins"
        plugins.mkdir()
        for key in ("LMMS_PLUGIN_DIR", "LV2_PATH", "LADSPA_PATH", "VST_PATH", "VST3_PATH", "CLAP_PATH"):
            self.env[key] = str(plugins)
        self.env.update(QT_QPA_PLATFORM="offscreen", LMMS_DATA_DIR=str(TESTS.parent / "data"),
                        LMMS_EXPORT_TAIL_SECONDS="0")

    def cli(self, *args, success=True):
        command = [binary, "-c", self.root / "settings.xml"]
        if os.geteuid() == 0:
            command.append("--allowroot")
        result = subprocess.run([*command, *args], cwd=self.root, env=self.env, timeout=30,
                                stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
        # A signal must never satisfy a failure case. Exercise successful commands too.
        self.assertEqual(result.returncode, 0 if success else 1, result.stdout.decode(errors="replace"))


class ProjectCliTest(CliCase):
    def test_invalid_input_keeps_existing_project(self):
        target = self.root / "song.mmp"
        original = (TESTS / "emptyproject.mmp").read_bytes()
        target.write_bytes(original)
        (self.root / "invalid.mmp").write_text('<lmms-project type="song" version="31"><head/></lmms-project>')
        for source in ("missing.mmp", "invalid.mmp"):
            with self.subTest(source=source):
                self.cli("upgrade", source, target, success=False)
                self.assertEqual(target.read_bytes(), original)
                self.assertFalse((self.root / "song.mmp.bak").exists())
                self.cli("makebundle", source, "bundle.mmp", success=False)
                self.assertFalse((self.root / "bundle").exists())

    def test_destination_is_a_directory(self):
        target = self.root / "blocked.mmp"
        target.mkdir()
        self.cli("upgrade", TESTS / "emptyproject.mmp", target, success=False)
        self.assertTrue(target.is_dir())
        self.assertFalse((self.root / "blocked.mmp.new").exists())

    def test_upgrade_replaces_or_preserves_original(self):
        target = self.root / "song.mmp"
        self.cli("upgrade", TESTS / "emptyproject.mmp", target)
        original = target.read_bytes()
        doc = ET.parse(target)
        self.assertEqual(doc.find("head").get("bpm"), "140")
        doc.find("head").set("bpm", "117")
        source = self.root / "edit.mmp"
        doc.write(source)
        backup = self.root / "song.mmp.bak"
        backup.mkdir()
        self.cli("upgrade", source, target, success=False)
        self.assertEqual(target.read_bytes(), original)
        self.assertFalse((self.root / "song.mmp.new").exists())
        backup.rmdir()
        self.cli("upgrade", source, target)
        self.assertEqual(backup.read_bytes(), original)
        self.assertEqual(ET.parse(target).find("head").get("bpm"), "117")

    def test_refuse_existing_bundle(self):
        target = self.root / "copy.mmp"
        self.cli("makebundle", TESTS / "emptyproject.mmp", target)
        saved = self.root / "copy" / "copy.mmp"
        doc = ET.parse(saved)
        doc.find("head").set("bpm", "115")
        doc.write(saved)
        original = saved.read_bytes()
        self.cli("makebundle", TESTS / "emptyproject.mmp", target, success=False)
        self.assertEqual(saved.read_bytes(), original)


class RenderTracksTest(CliCase):
    def test_stems_and_mix(self):
        project = ET.Element("lmms-project", type="song", version="31", creator="LMMS")
        ET.SubElement(project, "head", bpm="120", mastervol="100", timesig_numerator="4", timesig_denominator="4")
        tracks = ET.SubElement(ET.SubElement(project, "song"), "trackcontainer", type="song")
        # Two different source paths share a basename. Only the bundled copies survive.
        expected = []
        for channel, name in enumerate(("Lead/One", "Lead\\One")):
            source = self.root / str(channel) / "pulse.wav"
            source.parent.mkdir()
            pcm = bytearray(48000 * 4)
            markers = {}
            for frame in (255, 256, 12000, 47900):
                pos = frame + 17 * channel
                value = 16384 if channel == 0 else -8192
                struct.pack_into("<h", pcm, pos * 4 + channel * 2, value)
                # The current linear sample playback path has one frame of latency at unity rate.
                markers[pos + 1] = (value, 0) if channel == 0 else (0, value)
            expected.append(markers)
            with wave.open(str(source), "wb") as wav:
                wav.setparams((2, 2, 48000, 0, "NONE", "not compressed"))
                wav.writeframes(pcm)
            track = ET.SubElement(tracks, "track", type="2", name=name, muted="0", solo="0")
            ET.SubElement(track, "sampletrack", vol="100", pan="0", mixch="0")
            ET.SubElement(track, "sampleclip", src=str(source), pos="0", len="96", sample_rate="48000")

        project_file = self.root / "source.mmp"
        ET.ElementTree(project).write(project_file, encoding="utf-8")
        self.cli("makebundle", project_file, "portable.mmp")
        for channel in range(2):
            (self.root / str(channel) / "pulse.wav").unlink()
        song = self.root / "portable" / "portable.mmp"
        stems = self.root / "stems"
        stems.mkdir()
        master = self.root / "mix.wav"
        self.cli("render", song, "-s", "48000", "-f", "wav", "-o", master)
        self.cli("rendertracks", song, "-s", "48000", "-f", "wav", "-o", stems)
        files = [stems / "1_LeadOne.wav", stems / "2_LeadOne.wav"]
        self.assertCountEqual(stems.iterdir(), files)
        for path, markers in zip([master, *files], [expected[0] | expected[1], *expected]):
            with self.subTest(output=path.name):
                report = check_wav(str(path))
                self.assertEqual(validate(report), [])
                self.assertEqual((report.sample_rate, report.channels, report.frames), (48000, 2, 96000))
                self.assertEqual(validate_impulses(path, markers), [])


if __name__ == "__main__":
    binary = Path(sys.argv.pop(1)).resolve()
    unittest.main()
