# SPDX-License-Identifier: GPL-2.0-or-later
"""scripts/make_release.py: the bundled Python is set up so it can import the preparation scripts."""
import tempfile
import unittest
import zipfile
from pathlib import Path

from paths import ROOT  # noqa: F401  (puts scripts/ on sys.path)
import make_release as mr


class AddPythonTests(unittest.TestCase):
    def make_zip(self, directory, members):
        path = Path(directory) / "embed.zip"
        with zipfile.ZipFile(path, "w") as z:
            for name, text in members.items():
                z.writestr(name, text)
        return path

    def test_scripts_folder_is_added_to_the_path_file(self):
        with tempfile.TemporaryDirectory() as tmp:
            embed = self.make_zip(tmp, {"python.exe": "x", "python313._pth": "python313.zip\n.\n"})
            dest = Path(tmp) / "python"
            mr.add_python(embed, dest)
            lines = (dest / "python313._pth").read_text(encoding="utf-8").splitlines()
            self.assertEqual(lines[0], "..\scripts")
            self.assertIn(".", lines)
            mr.add_python(embed, dest)  # a second run does not add it twice
            again = (dest / "python313._pth").read_text(encoding="utf-8").splitlines()
            self.assertEqual(again.count("..\scripts"), 1)

    def test_a_package_without_a_path_file_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            embed = self.make_zip(tmp, {"python.exe": "x"})
            with self.assertRaises(SystemExit):
                mr.add_python(embed, Path(tmp) / "python")


class AddPillowTests(unittest.TestCase):
    def test_only_the_wheel_for_the_bundled_python(self):
        with tempfile.TemporaryDirectory() as tmp:
            dest = Path(tmp) / "python"
            dest.mkdir()
            (dest / "python314._pth").write_text(".", encoding="utf-8")
            good, other = (Path(tmp) / f"pillow-13.0.0-cp{v}-cp{v}-win_amd64.whl" for v in (314, 315))
            for path in (good, other):
                with zipfile.ZipFile(path, "w") as z:
                    z.writestr("PIL/Image.py", "x")
            with self.assertRaises(SystemExit):
                mr.add_pillow(other, dest)
            self.assertFalse((dest / "PIL").exists())
            mr.add_pillow(good, dest)
            self.assertTrue((dest / "PIL" / "Image.py").is_file())

    def test_every_script_the_converter_imports_is_shipped(self):
        for script in mr.SCRIPTS:
            text = (ROOT / "scripts" / script).read_text(encoding="utf-8")
            for other in (ROOT / "scripts").glob("*.py"):
                if f"import {other.stem}" in text or f"from {other.stem} import" in text:
                    self.assertIn(other.name, mr.SCRIPTS)


class Fsr4AssetTests(unittest.TestCase):
    def folder(self, tmp, names):
        src = Path(tmp) / "fsr4_shaders"
        src.mkdir()
        for name in names:
            (src / name).write_text("x", encoding="utf-8")
        return src

    def test_assets_and_licence_are_copied_and_other_files_left_out(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = self.folder(tmp, ["LICENSE-FSR4-v07.txt", "rcas.spv", "fsr4_model_v07_i8_quality_1080_pass1.spv",
                                    "fsr4_model_v07_i8_quality_initializers.bin",
                                    "fsr4_model_v07_i8_quality_2160_pass1.spv.part", "notes.txt"])
            dest = Path(tmp) / "out"
            self.assertEqual(mr.add_fsr4(src, dest), ["1080"])
            self.assertEqual(sorted(p.name for p in dest.iterdir()),
                             ["LICENSE-FSR4-v07.txt", "fsr4_model_v07_i8_quality_1080_pass1.spv",
                              "fsr4_model_v07_i8_quality_initializers.bin", "rcas.spv"])

    def test_both_tiers_are_reported(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = self.folder(tmp, ["LICENSE-FSR4-v07.txt", "fsr4_model_v07_i8_native_1080_pre.spv",
                                    "fsr4_model_v07_i8_native_2160_pre.spv"])
            self.assertEqual(mr.add_fsr4(src, Path(tmp) / "out"), ["1080", "2160"])

    def test_missing_licence_or_1080_tier_is_refused(self):
        with tempfile.TemporaryDirectory() as tmp:
            src = self.folder(tmp, ["fsr4_model_v07_i8_native_1080_pre.spv"])
            with self.assertRaises(SystemExit):
                mr.add_fsr4(src, Path(tmp) / "out")
        with tempfile.TemporaryDirectory() as tmp:
            src = self.folder(tmp, ["LICENSE-FSR4-v07.txt", "fsr4_model_v07_i8_native_2160_pre.spv"])
            with self.assertRaises(SystemExit):
                mr.add_fsr4(src, Path(tmp) / "out")

    def test_nvidia_files_are_found(self):
        with tempfile.TemporaryDirectory() as tmp:
            stage = Path(tmp)
            (stage / "sub").mkdir()
            (stage / "pes17recomp.exe").write_text("x", encoding="utf-8")
            self.assertEqual(mr.nvidia_files(stage), [])
            (stage / "sub" / "NVNGX_DLSS.dll").write_text("x", encoding="utf-8")
            self.assertEqual([p.name for p in mr.nvidia_files(stage)], ["NVNGX_DLSS.dll"])


if __name__ == "__main__":
    unittest.main()
