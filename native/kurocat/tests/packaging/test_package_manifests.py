"""Unit tests for scripts/update-package-manifests.py and packaging/ manifests."""

from __future__ import annotations

import importlib.util
import json
import shutil
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parent.parent.parent
SCRIPT_PATH = REPO_ROOT / "scripts" / "update-package-manifests.py"
PACKAGING_DIR = REPO_ROOT / "packaging"
RELEASE_JSON = REPO_ROOT / "scripts" / "homepage" / "release.json"

_SPEC = importlib.util.spec_from_file_location("update_package_manifests", SCRIPT_PATH)
assert _SPEC and _SPEC.loader
MOD = importlib.util.module_from_spec(_SPEC)
_SPEC.loader.exec_module(MOD)

SAMPLE_MAC_SHA = "a1" * 32
SAMPLE_WIN_SHA = "b2" * 32


def run_cli(*args: str) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        [sys.executable, str(SCRIPT_PATH), *args],
        capture_output=True,
        text=True,
        check=False,
    )


class PackageManifestsTest(unittest.TestCase):
    def test_repo_check_cli_passes(self) -> None:
        proc = run_cli("--check")
        self.assertEqual(
            proc.returncode,
            0,
            msg=f"stdout={proc.stdout}\nstderr={proc.stderr}",
        )
        self.assertIn("OK: packaging manifests verified", proc.stdout)

    def test_generate_from_release_json_in_temp_dir(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            pkg_dir = tmp_path / "packaging"
            rel_path = tmp_path / "release.json"
            rel_path.write_text(
                json.dumps(
                    {
                        "version": "1.9.0",
                        "tag": "v1.9.0",
                        "date": "2026-12-20",
                        "assets": {
                            "mac": {
                                "file": "KuroCat-macOS-universal.zip",
                                "sha256": SAMPLE_MAC_SHA.upper(),
                            },
                            "win": {
                                "file": "KuroCat-Windows-x64.exe",
                                "sha256": SAMPLE_WIN_SHA.lower(),
                            },
                        },
                    }
                ),
                encoding="utf-8",
            )

            proc = run_cli(
                "--packaging-dir",
                str(pkg_dir),
                "--release-json",
                str(rel_path),
            )
            self.assertEqual(proc.returncode, 0, msg=proc.stderr)

            cask_text = (pkg_dir / "homebrew" / "Casks" / "kurocat.rb").read_text(
                encoding="utf-8"
            )
            self.assertIn('version "1.9.0"', cask_text)
            self.assertIn(f'sha256 "{SAMPLE_MAC_SHA.lower()}"', cask_text)
            self.assertIn('homepage "https://kurocat.cc/"', cask_text)

            winget_dir = (
                pkg_dir / "winget" / "manifests" / "c" / "chanke17" / "KuroCat" / "1.9.0"
            )
            self.assertTrue((winget_dir / "chanke17.KuroCat.yaml").is_file())
            self.assertTrue((winget_dir / "chanke17.KuroCat.locale.en-US.yaml").is_file())
            self.assertTrue((winget_dir / "chanke17.KuroCat.locale.zh-CN.yaml").is_file())
            installer_text = (winget_dir / "chanke17.KuroCat.installer.yaml").read_text(
                encoding="utf-8"
            )
            self.assertIn(f"InstallerSha256: {SAMPLE_WIN_SHA.upper()}", installer_text)
            self.assertIn("ReleaseDate: 2026-12-20", installer_text)
            self.assertIn(
                "https://github.com/chanke17/KuroCat/releases/download/v1.9.0/KuroCat-Windows-x64.exe",
                installer_text,
            )

            check_proc = run_cli(
                "--check",
                "--packaging-dir",
                str(pkg_dir),
                "--release-json",
                str(rel_path),
            )
            self.assertEqual(check_proc.returncode, 0, msg=check_proc.stderr)

    def test_generate_from_sha256sums_and_upgrade_copied_tree(self) -> None:
        orig_cask = (PACKAGING_DIR / "homebrew" / "Casks" / "kurocat.rb").read_text(
            encoding="utf-8"
        )
        cur_major, cur_minor, cur_patch = MOD.semver_tuple(
            MOD.load_release_json(RELEASE_JSON)["version"]
        )
        next_version = f"{cur_major}.{cur_minor}.{cur_patch + 1}"
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)
            pkg_dir = tmp_path / "packaging"
            shutil.copytree(PACKAGING_DIR, pkg_dir)

            sums_path = tmp_path / "SHA256SUMS.txt"
            sums_path.write_text(
                f"{SAMPLE_MAC_SHA}  KuroCat-macOS-universal.zip\n"
                f"{SAMPLE_WIN_SHA}  KuroCat-Windows-x64.exe\n"
                f"{'c3' * 32}  KuroCat-Linux-amd64.deb\n",
                encoding="utf-8",
            )

            proc = run_cli(
                "--packaging-dir",
                str(pkg_dir),
                "--version",
                next_version,
                "--sha256sums",
                str(sums_path),
            )
            self.assertEqual(proc.returncode, 0, msg=proc.stderr)

            # All prior winget directories plus the new next_version directory exist and validate cleanly.
            winget_root = (
                pkg_dir / "winget" / "manifests" / "c" / "chanke17" / "KuroCat"
            )
            self.assertTrue((winget_root / "1.8.3").is_dir())
            self.assertTrue((winget_root / next_version).is_dir())

            check_proc = run_cli(
                "--check",
                "--packaging-dir",
                str(pkg_dir),
                "--sha256sums",
                str(sums_path),
            )
            self.assertEqual(check_proc.returncode, 0, msg=check_proc.stderr)
            self.assertIn(f"version={next_version}", check_proc.stdout)
            self.assertIn("winget_versions=", check_proc.stdout)
            self.assertIn("1.8.3", check_proc.stdout)
            self.assertIn(next_version, check_proc.stdout)

        # Ensure original repository packaging directory was not modified.
        self.assertEqual(
            (PACKAGING_DIR / "homebrew" / "Casks" / "kurocat.rb").read_text(
                encoding="utf-8"
            ),
            orig_cask,
        )

    def test_reject_invalid_versions(self) -> None:
        bad_versions = [
            "v1.8.3",
            "1.8",
            "1.8.3-beta.1",
            "01.8.3",
            "../1.8.3",
            "1.8.3;rm -rf /",
            "",
        ]
        with tempfile.TemporaryDirectory() as tmp:
            pkg_dir = Path(tmp) / "packaging"
            for bad in bad_versions:
                with self.subTest(version=bad):
                    proc = run_cli(
                        "--packaging-dir",
                        str(pkg_dir),
                        "--version",
                        bad,
                        "--macos-sha256",
                        SAMPLE_MAC_SHA,
                        "--win-sha256",
                        SAMPLE_WIN_SHA,
                    )
                    self.assertNotEqual(proc.returncode, 0)
                    self.assertIn("ERROR:", proc.stderr)
                    self.assertFalse(pkg_dir.exists())

    def test_reject_invalid_sha256(self) -> None:
        bad_hashes = [
            "deadbeef",
            "g" * 64,
            "a" * 63,
            "a" * 65,
            "a" * 63 + " ",
            "",
        ]
        with tempfile.TemporaryDirectory() as tmp:
            pkg_dir = Path(tmp) / "packaging"
            for bad in bad_hashes:
                with self.subTest(macos_sha256=bad):
                    proc = run_cli(
                        "--packaging-dir",
                        str(pkg_dir),
                        "--version",
                        "1.9.2",
                        "--macos-sha256",
                        bad,
                        "--win-sha256",
                        SAMPLE_WIN_SHA,
                    )
                    self.assertNotEqual(proc.returncode, 0)
                with self.subTest(win_sha256=bad):
                    proc = run_cli(
                        "--packaging-dir",
                        str(pkg_dir),
                        "--version",
                        "1.9.2",
                        "--macos-sha256",
                        SAMPLE_MAC_SHA,
                        "--win-sha256",
                        bad,
                    )
                    self.assertNotEqual(proc.returncode, 0)

    def test_check_detects_manifest_tampering(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            tmp_path = Path(tmp)

            # Case 1: Wrong PackageUrl in Winget locale
            pkg1 = tmp_path / "case1"
            shutil.copytree(PACKAGING_DIR, pkg1)
            en_locale = (
                pkg1
                / "winget"
                / "manifests"
                / "c"
                / "chanke17"
                / "KuroCat"
                / "1.8.3"
                / "chanke17.KuroCat.locale.en-US.yaml"
            )
            en_locale.write_text(
                en_locale.read_text(encoding="utf-8").replace(
                    "PackageUrl: https://kurocat.cc/",
                    "PackageUrl: https://github.com/chanke17/KuroCat",
                ),
                encoding="utf-8",
            )
            with self.assertRaises(MOD.ValidationError):
                MOD.check_packaging(pkg1, check_ruby=False)

            # Case 2: Lowercase InstallerSha256 in Winget installer
            pkg2 = tmp_path / "case2"
            shutil.copytree(PACKAGING_DIR, pkg2)
            installer = (
                pkg2
                / "winget"
                / "manifests"
                / "c"
                / "chanke17"
                / "KuroCat"
                / "1.8.3"
                / "chanke17.KuroCat.installer.yaml"
            )
            installer.write_text(
                installer.read_text(encoding="utf-8").replace(
                    "E8E2D9EF0ED8A115E0C885201FE6939AA00E2018A6EF07989AAD6A929BAEB4AE",
                    "e8e2d9ef0ed8a115e0c885201fe6939aa00e2018a6ef07989aad6a929baeb4ae",
                ),
                encoding="utf-8",
            )
            with self.assertRaises(MOD.ValidationError):
                MOD.check_packaging(pkg2, check_ruby=False)

            # Case 3: Disallowed Moniker key in non-default zh-CN locale
            pkg3 = tmp_path / "case3"
            shutil.copytree(PACKAGING_DIR, pkg3)
            zh_locale = (
                pkg3
                / "winget"
                / "manifests"
                / "c"
                / "chanke17"
                / "KuroCat"
                / "1.8.3"
                / "chanke17.KuroCat.locale.zh-CN.yaml"
            )
            zh_locale.write_text(
                zh_locale.read_text(encoding="utf-8") + "Moniker: kurocat\n",
                encoding="utf-8",
            )
            with self.assertRaises(MOD.ValidationError):
                MOD.check_packaging(pkg3, check_ruby=False)

            # Case 4: Version mismatch between Cask and Winget
            pkg4 = tmp_path / "case4"
            shutil.copytree(PACKAGING_DIR, pkg4)
            cask = pkg4 / "homebrew" / "Casks" / "kurocat.rb"
            cask_text = cask.read_text(encoding="utf-8")
            cask_lines = [
                '  version "9.9.9"' if line.strip().startswith('version "') else line
                for line in cask_text.splitlines()
            ]
            cask.write_text("\n".join(cask_lines) + "\n", encoding="utf-8")
            with self.assertRaises(MOD.ValidationError):
                MOD.check_packaging(pkg4, check_ruby=False)

            # Case 5: Wrong homepage in Cask
            pkg5 = tmp_path / "case5"
            shutil.copytree(PACKAGING_DIR, pkg5)
            cask5 = pkg5 / "homebrew" / "Casks" / "kurocat.rb"
            cask5.write_text(
                cask5.read_text(encoding="utf-8").replace(
                    'homepage "https://kurocat.cc/"',
                    'homepage "https://example.com/"',
                ),
                encoding="utf-8",
            )
            with self.assertRaises(MOD.ValidationError):
                MOD.check_packaging(pkg5, check_ruby=False)


if __name__ == "__main__":
    unittest.main()
