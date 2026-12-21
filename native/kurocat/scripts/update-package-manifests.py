#!/usr/bin/env python3
"""Update and validate KuroCat Homebrew Cask and Winget package manifests.

Zero third-party dependencies (Python 3 standard library only).

Examples:
  # Validate repository manifests (and cross-check scripts/homepage/release.json):
  python3 scripts/update-package-manifests.py --check

  # Update manifests from scripts/homepage/release.json:
  python3 scripts/update-package-manifests.py --release-json scripts/homepage/release.json

  # Update manifests from SHA256SUMS.txt:
  python3 scripts/update-package-manifests.py --version 1.8.4 --sha256sums SHA256SUMS.txt

  # Update manifests from explicit arguments:
  python3 scripts/update-package-manifests.py \
      --version 1.8.4 \
      --macos-sha256 <64-hex> \
      --win-sha256 <64-hex>
"""

from __future__ import annotations

import argparse
import datetime
import json
import re
import shutil
import subprocess
import sys
from pathlib import Path
from typing import Any

REPO_ROOT = Path(__file__).resolve().parent.parent
DEFAULT_PACKAGING_DIR = REPO_ROOT / "packaging"
DEFAULT_RELEASE_JSON = REPO_ROOT / "scripts" / "homepage" / "release.json"

PACKAGE_ID = "chanke17.KuroCat"
PUBLISHER = "chanke17"
PACKAGE_NAME = "KuroCat"
HOMEPAGE_URL = "https://kurocat.cc/"
REPO_SLUG = "chanke17/KuroCat"
LICENSE_NAME = "MIT"
LICENSE_URL = f"https://github.com/{REPO_SLUG}/blob/main/LICENSE"
SUPPORT_URL = f"https://github.com/{REPO_SLUG}/issues"
COPYRIGHT_TEXT = "Copyright (c) 2026 chanke17"
MACOS_ASSET_NAME = "KuroCat-macOS-universal.zip"
WINDOWS_ASSET_NAME = "KuroCat-Windows-x64.exe"
MANIFEST_VERSION = "1.28.0"

SEMVER_RE = re.compile(r"^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)$")
SHA256_RE = re.compile(r"^[0-9a-fA-F]{64}$")
SHA256_LOWER_RE = re.compile(r"^[0-9a-f]{64}$")
SHA256_UPPER_RE = re.compile(r"^[0-9A-F]{64}$")
DATE_RE = re.compile(r"^\d{4}-\d{2}-\d{2}$")
URL_RE = re.compile(r"^https?://.+$", re.IGNORECASE)
WINGET_ID_RE = re.compile(
    r'^[^\.\s\\/:\*\?"<>\|\x01-\x1f]{1,32}(\.[^\.\s\\/:\*\?"<>\|\x01-\x1f]{1,32}){1,7}$'
)
WINGET_LOCALE_RE = re.compile(
    r"^([a-zA-Z]{2,3}|[iI]-[a-zA-Z]+|[xX]-[a-zA-Z]{1,8})(-[a-zA-Z]{1,8})*$"
)
WINGET_MANIFEST_VER_RE = re.compile(
    r"^(0|[1-9][0-9]{0,3}|[1-5][0-9]{4}|6[0-4][0-9]{3}|65[0-4][0-9]{2}|655[0-2][0-9]|6553[0-5])"
    r"(\.(0|[1-9][0-9]{0,3}|[1-5][0-9]{4}|6[0-4][0-9]{3}|65[0-4][0-9]{2}|655[0-2][0-9]|6553[0-5])){2}$"
)

VERSION_ALLOWED_KEYS = {
    "PackageIdentifier",
    "PackageVersion",
    "DefaultLocale",
    "ManifestType",
    "ManifestVersion",
}
VERSION_REQUIRED_KEYS = set(VERSION_ALLOWED_KEYS)

DEFAULT_LOCALE_ALLOWED_KEYS = {
    "PackageIdentifier",
    "PackageVersion",
    "PackageLocale",
    "Publisher",
    "PublisherUrl",
    "PublisherSupportUrl",
    "PrivacyUrl",
    "Author",
    "PackageName",
    "PackageUrl",
    "License",
    "LicenseUrl",
    "Copyright",
    "CopyrightUrl",
    "ShortDescription",
    "Description",
    "Moniker",
    "Tags",
    "Agreements",
    "ReleaseNotes",
    "ReleaseNotesUrl",
    "PurchaseUrl",
    "InstallationNotes",
    "Documentations",
    "Icons",
    "ManifestType",
    "ManifestVersion",
}
DEFAULT_LOCALE_REQUIRED_KEYS = {
    "PackageIdentifier",
    "PackageVersion",
    "PackageLocale",
    "Publisher",
    "PackageName",
    "License",
    "ShortDescription",
    "ManifestType",
    "ManifestVersion",
}

LOCALE_ALLOWED_KEYS = DEFAULT_LOCALE_ALLOWED_KEYS - {"Moniker"}
LOCALE_REQUIRED_KEYS = {
    "PackageIdentifier",
    "PackageVersion",
    "PackageLocale",
    "ManifestType",
    "ManifestVersion",
}

INSTALLER_ALLOWED_KEYS = {
    "PackageIdentifier",
    "PackageVersion",
    "Channel",
    "InstallerLocale",
    "Platform",
    "MinimumOSVersion",
    "InstallerType",
    "NestedInstallerType",
    "NestedInstallerFiles",
    "Scope",
    "InstallModes",
    "InstallerSwitches",
    "InstallerSuccessCodes",
    "ExpectedReturnCodes",
    "UpgradeBehavior",
    "Commands",
    "Protocols",
    "FileExtensions",
    "Dependencies",
    "PackageFamilyName",
    "ProductCode",
    "Capabilities",
    "RestrictedCapabilities",
    "Markets",
    "InstallerAbortsTerminal",
    "ReleaseDate",
    "InstallLocationRequired",
    "RequireExplicitUpgrade",
    "DisplayInstallWarnings",
    "UnsupportedOSArchitectures",
    "UnsupportedArguments",
    "AppsAndFeaturesEntries",
    "ElevationRequirement",
    "InstallationMetadata",
    "DownloadCommandProhibited",
    "RepairBehavior",
    "ArchiveBinariesDependOnPath",
    "Installers",
    "ManifestType",
    "ManifestVersion",
}
INSTALLER_REQUIRED_KEYS = {
    "PackageIdentifier",
    "PackageVersion",
    "Installers",
    "ManifestType",
    "ManifestVersion",
}
INSTALLER_ENTRY_ALLOWED_KEYS = {
    "InstallerLocale",
    "Platform",
    "MinimumOSVersion",
    "Architecture",
    "InstallerType",
    "NestedInstallerType",
    "NestedInstallerFiles",
    "Scope",
    "InstallerUrl",
    "InstallerSha256",
    "SignatureSha256",
    "InstallModes",
    "InstallerSwitches",
    "InstallerSuccessCodes",
    "ExpectedReturnCodes",
    "UpgradeBehavior",
    "Commands",
    "Protocols",
    "FileExtensions",
    "Dependencies",
    "PackageFamilyName",
    "ProductCode",
    "Capabilities",
    "RestrictedCapabilities",
    "Markets",
    "InstallerAbortsTerminal",
    "ReleaseDate",
    "InstallLocationRequired",
    "RequireExplicitUpgrade",
    "DisplayInstallWarnings",
    "UnsupportedOSArchitectures",
    "UnsupportedArguments",
    "AppsAndFeaturesEntries",
    "ElevationRequirement",
    "InstallationMetadata",
    "DownloadCommandProhibited",
    "RepairBehavior",
    "ArchiveBinariesDependOnPath",
}
INSTALLER_ENTRY_REQUIRED_KEYS = {"Architecture", "InstallerUrl", "InstallerSha256"}


class ValidationError(ValueError):
    """Raised when input arguments or manifest contents fail validation."""


def validate_version(version: str) -> str:
    if not isinstance(version, str) or not SEMVER_RE.fullmatch(version):
        raise ValidationError(
            f"Invalid version {version!r}: expected strict semver X.Y.Z without leading 'v'"
        )
    return version


def semver_tuple(version: str) -> tuple[int, int, int]:
    validate_version(version)
    major, minor, patch = version.split(".")
    return (int(major), int(minor), int(patch))


def validate_sha256(value: str, *, label: str, uppercase: bool = False) -> str:
    if not isinstance(value, str) or not SHA256_RE.fullmatch(value):
        raise ValidationError(
            f"Invalid {label} SHA-256 {value!r}: expected 64 hexadecimal characters"
        )
    return value.upper() if uppercase else value.lower()


def validate_release_date(value: str) -> str:
    if not isinstance(value, str) or not DATE_RE.fullmatch(value):
        raise ValidationError(
            f"Invalid release date {value!r}: expected YYYY-MM-DD"
        )
    try:
        datetime.date.fromisoformat(value)
    except ValueError as exc:
        raise ValidationError(f"Invalid calendar release date {value!r}: {exc}") from exc
    return value


def parse_sha256sums(path: Path) -> dict[str, str]:
    """Parse a standard sha256sum file into {filename: lowercase_hex}."""
    if not path.is_file():
        raise ValidationError(f"SHA256SUMS file not found: {path}")
    checksums: dict[str, str] = {}
    for lineno, raw in enumerate(path.read_text(encoding="utf-8").splitlines(), start=1):
        line = raw.strip()
        if not line or line.startswith("#"):
            continue
        match = re.fullmatch(r"([0-9a-fA-F]{64})\s+\*?(.+?)", line)
        if not match:
            raise ValidationError(
                f"{path}:{lineno}: invalid SHA256SUMS line: {raw!r}"
            )
        digest, filename = match.group(1).lower(), match.group(2).strip()
        basename = Path(filename).name
        checksums[basename] = digest
    return checksums


def load_release_json(path: Path) -> dict[str, Any]:
    """Read version, release date, and macOS/Windows SHA-256 from release.json."""
    if not path.is_file():
        raise ValidationError(f"release.json not found: {path}")
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
    except json.JSONDecodeError as exc:
        raise ValidationError(f"Invalid JSON in {path}: {exc}") from exc

    if not isinstance(data, dict):
        raise ValidationError(f"{path}: expected JSON object")

    version = validate_version(str(data.get("version", "")))
    tag = data.get("tag")
    if tag is not None and tag != f"v{version}":
        raise ValidationError(
            f"{path}: tag {tag!r} does not match version {version!r} (expected 'v{version}')"
        )

    date_val = data.get("date")
    release_date = validate_release_date(date_val) if date_val is not None else None

    assets = data.get("assets")
    if not isinstance(assets, dict):
        raise ValidationError(f"{path}: missing 'assets' object")

    mac = assets.get("mac")
    win = assets.get("win")
    if not isinstance(mac, dict) or not isinstance(win, dict):
        raise ValidationError(f"{path}: assets must contain 'mac' and 'win' objects")

    if mac.get("file") != MACOS_ASSET_NAME:
        raise ValidationError(
            f"{path}: unexpected mac asset file {mac.get('file')!r} (expected {MACOS_ASSET_NAME!r})"
        )
    if win.get("file") != WINDOWS_ASSET_NAME:
        raise ValidationError(
            f"{path}: unexpected win asset file {win.get('file')!r} (expected {WINDOWS_ASSET_NAME!r})"
        )

    macos_sha = validate_sha256(str(mac.get("sha256", "")), label="macOS", uppercase=False)
    win_sha = validate_sha256(str(win.get("sha256", "")), label="Windows", uppercase=True)
    return {
        "version": version,
        "release_date": release_date,
        "macos_sha256": macos_sha,
        "win_sha256": win_sha,
    }


def _unquote_yaml_scalar(raw: str) -> str:
    val = raw.strip()
    if len(val) >= 2 and val[0] == val[-1] and val[0] in ("'", '"'):
        if val[0] == "'":
            return val[1:-1].replace("''", "'")
        return val[1:-1].replace('\\"', '"').replace("\\\\", "\\")
    return val


def parse_winget_yaml(text: str, source: str = "<yaml>") -> dict[str, Any]:
    """Strict zero-dependency YAML subset parser for Winget manifests."""
    lines = text.splitlines()
    result: dict[str, Any] = {}
    i = 0
    n = len(lines)

    while i < n:
        raw = lines[i]
        if "\t" in raw:
            raise ValidationError(f"{source}:{i + 1}: tab characters are not allowed in YAML")
        stripped = raw.strip()
        if not stripped or stripped.startswith("#"):
            i += 1
            continue

        if raw.startswith(" "):
            raise ValidationError(f"{source}:{i + 1}: unexpected indentation at top level")

        if ":" not in raw:
            raise ValidationError(f"{source}:{i + 1}: expected 'Key: value' mapping entry")

        key, rest = raw.split(":", 1)
        key = key.strip()
        if not key or " " in key:
            raise ValidationError(f"{source}:{i + 1}: invalid YAML key {key!r}")
        if key in result:
            raise ValidationError(f"{source}:{i + 1}: duplicate YAML key {key!r}")

        val_part = rest.strip()
        i += 1

        if val_part in ("|", "|-", "|+"):
            block_lines: list[str] = []
            block_indent: int | None = None
            while i < n:
                nxt = lines[i]
                if not nxt.strip():
                    block_lines.append("")
                    i += 1
                    continue
                leading = len(nxt) - len(nxt.lstrip(" "))
                if leading == 0:
                    break
                if block_indent is None:
                    block_indent = leading
                if leading < block_indent:
                    raise ValidationError(
                        f"{source}:{i + 1}: inconsistent block scalar indentation"
                    )
                block_lines.append(nxt[block_indent:])
                i += 1
            while block_lines and block_lines[-1] == "":
                block_lines.pop()
            text_val = "\n".join(block_lines)
            if val_part == "|":
                text_val += "\n"
            result[key] = text_val
            continue

        if val_part != "":
            result[key] = _unquote_yaml_scalar(val_part)
            continue

        # Expect a sequence of scalars or mappings under this key.
        items: list[Any] = []
        while i < n:
            nxt = lines[i]
            if "\t" in nxt:
                raise ValidationError(f"{source}:{i + 1}: tab characters are not allowed in YAML")
            nxt_stripped = nxt.strip()
            if not nxt_stripped or nxt_stripped.startswith("#"):
                i += 1
                continue
            leading = len(nxt) - len(nxt.lstrip(" "))
            if leading == 0 and not nxt.startswith("- "):
                break
            if nxt_stripped.startswith("- "):
                item_indent = leading
                item_body = nxt_stripped[2:].strip()
                i += 1
                if re.match(r"^[A-Za-z][A-Za-z0-9]*\s*:", item_body):
                    sub_key, sub_rest = item_body.split(":", 1)
                    entry: dict[str, Any] = {sub_key.strip(): _unquote_yaml_scalar(sub_rest)}
                    while i < n:
                        sub_line = lines[i]
                        if "\t" in sub_line:
                            raise ValidationError(
                                f"{source}:{i + 1}: tab characters are not allowed in YAML"
                            )
                        sub_stripped = sub_line.strip()
                        if not sub_stripped or sub_stripped.startswith("#"):
                            i += 1
                            continue
                        sub_leading = len(sub_line) - len(sub_line.lstrip(" "))
                        if sub_leading <= item_indent:
                            break
                        if ":" not in sub_stripped:
                            raise ValidationError(
                                f"{source}:{i + 1}: expected nested 'Key: value' in list item"
                            )
                        sk, sr = sub_stripped.split(":", 1)
                        sk = sk.strip()
                        if sk in entry:
                            raise ValidationError(
                                f"{source}:{i + 1}: duplicate key {sk!r} in list item"
                            )
                        entry[sk] = _unquote_yaml_scalar(sr)
                        i += 1
                    items.append(entry)
                else:
                    items.append(_unquote_yaml_scalar(item_body))
            else:
                raise ValidationError(
                    f"{source}:{i + 1}: expected sequence item starting with '- '"
                )
        result[key] = items

    return result


def render_homebrew_cask(version: str, macos_sha256: str) -> str:
    version = validate_version(version)
    macos_sha256 = validate_sha256(macos_sha256, label="macOS", uppercase=False)
    return (
        'cask "kurocat" do\n'
        f'  version "{version}"\n'
        f'  sha256 "{macos_sha256}"\n'
        "\n"
        f'  url "https://github.com/{REPO_SLUG}/releases/download/v#{{version}}/{MACOS_ASSET_NAME}"\n'
        f'  name "{PACKAGE_NAME}"\n'
        '  desc "Native Swift/CoreGraphics desktop keyboard pet mirroring real-time input"\n'
        f'  homepage "{HOMEPAGE_URL}"\n'
        "\n"
        "  livecheck do\n"
        "    url :url\n"
        "    strategy :github_latest\n"
        "  end\n"
        "\n"
        "  depends_on :macos\n"
        "\n"
        '  app "KuroCat.app"\n'
        "\n"
        "  zap trash: [\n"
        '    "~/Library/Application Support/KuroCat",\n'
        '    "~/Library/LaunchAgents/com.chanke.kurocat.plist",\n'
        '    "~/Library/Preferences/com.chanke.kurocat.plist",\n'
        "  ]\n"
        "end\n"
    )


def render_winget_manifests(
    version: str,
    win_sha256: str,
    release_date: str | None = None,
) -> dict[str, str]:
    version = validate_version(version)
    win_sha256 = validate_sha256(win_sha256, label="Windows", uppercase=True)
    if release_date is not None:
        release_date = validate_release_date(release_date)

    release_notes_url = f"https://github.com/{REPO_SLUG}/releases/tag/v{version}"
    installer_url = (
        f"https://github.com/{REPO_SLUG}/releases/download/v{version}/{WINDOWS_ASSET_NAME}"
    )

    version_yaml = (
        f"# Created for microsoft/winget-pkgs (schema {MANIFEST_VERSION})\n"
        f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.version.{MANIFEST_VERSION}.schema.json\n"
        "\n"
        f"PackageIdentifier: {PACKAGE_ID}\n"
        f"PackageVersion: {version}\n"
        "DefaultLocale: en-US\n"
        "ManifestType: version\n"
        f"ManifestVersion: {MANIFEST_VERSION}\n"
    )

    en_locale_yaml = (
        f"# Created for microsoft/winget-pkgs (schema {MANIFEST_VERSION})\n"
        f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.defaultLocale.{MANIFEST_VERSION}.schema.json\n"
        "\n"
        f"PackageIdentifier: {PACKAGE_ID}\n"
        f"PackageVersion: {version}\n"
        "PackageLocale: en-US\n"
        f"Publisher: {PUBLISHER}\n"
        f"PublisherUrl: {HOMEPAGE_URL}\n"
        f"PublisherSupportUrl: {SUPPORT_URL}\n"
        f"Author: {PUBLISHER}\n"
        f"PackageName: {PACKAGE_NAME}\n"
        f"PackageUrl: {HOMEPAGE_URL}\n"
        f"License: {LICENSE_NAME}\n"
        f"LicenseUrl: {LICENSE_URL}\n"
        f"Copyright: {COPYRIGHT_TEXT}\n"
        f"CopyrightUrl: {LICENSE_URL}\n"
        "ShortDescription: Pure native Win32 C++17 desktop keyboard pet and OBS streaming overlay\n"
        "Description: |-\n"
        "  KuroCat is a lightweight, pure native Win32 C++17 desktop keyboard pet and OBS streaming tool (zero Electron, zero Tauri, zero WebView runtime) that mirrors your real-time keyboard, mouse, and gamepad input with 2.5D head tracking, hunting mode, OBS transparent/chroma-key overlay support, custom skins, and optional plugins.\n"
        "Moniker: kurocat\n"
        "Tags:\n"
        "- cpp\n"
        "- desktop-pet\n"
        "- gamepad\n"
        "- keyboard-pet\n"
        "- native\n"
        "- obs-overlay\n"
        "- streaming\n"
        "- win32\n"
        f"ReleaseNotesUrl: {release_notes_url}\n"
        "ManifestType: defaultLocale\n"
        f"ManifestVersion: {MANIFEST_VERSION}\n"
    )

    zh_locale_yaml = (
        f"# Created for microsoft/winget-pkgs (schema {MANIFEST_VERSION})\n"
        f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.locale.{MANIFEST_VERSION}.schema.json\n"
        "\n"
        f"PackageIdentifier: {PACKAGE_ID}\n"
        f"PackageVersion: {version}\n"
        "PackageLocale: zh-CN\n"
        f"Publisher: {PUBLISHER}\n"
        f"PublisherUrl: {HOMEPAGE_URL}\n"
        f"PublisherSupportUrl: {SUPPORT_URL}\n"
        f"Author: {PUBLISHER}\n"
        f"PackageName: {PACKAGE_NAME}\n"
        f"PackageUrl: {HOMEPAGE_URL}\n"
        f"License: {LICENSE_NAME}\n"
        f"LicenseUrl: {LICENSE_URL}\n"
        f"Copyright: {COPYRIGHT_TEXT}\n"
        f"CopyrightUrl: {LICENSE_URL}\n"
        "ShortDescription: 纯原生 Win32 C++17 桌面键鼠桌宠与 OBS 直播叠加工具\n"
        "Description: |-\n"
        "  KuroCat 是一款开源、纯原生 Win32 C++17 编写的桌面键盘鼠标小黑猫桌宠与 OBS 直播叠加工具（零 Electron、零 Tauri、零 WebView 运行时），通过 Raw Input 实时同步键鼠与手柄操作，支持 2.5D 球面视线追踪、狩猎模式、OBS 透明/绿幕直播叠加、自定义皮肤工坊与按需扩展插件。\n"
        "Tags:\n"
        "- desktop-pet\n"
        "- keyboard-pet\n"
        "- obs\n"
        "- streaming\n"
        "- 桌宠\n"
        "- 直播\n"
        "- 键盘猫\n"
        f"ReleaseNotesUrl: {release_notes_url}\n"
        "ManifestType: locale\n"
        f"ManifestVersion: {MANIFEST_VERSION}\n"
    )

    date_line = f"ReleaseDate: {release_date}\n" if release_date else ""
    installer_yaml = (
        f"# Created for microsoft/winget-pkgs (schema {MANIFEST_VERSION})\n"
        f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.installer.{MANIFEST_VERSION}.schema.json\n"
        "\n"
        f"PackageIdentifier: {PACKAGE_ID}\n"
        f"PackageVersion: {version}\n"
        "InstallerType: portable\n"
        "Commands:\n"
        "- kurocat\n"
        f"{date_line}"
        "Installers:\n"
        "- Architecture: x64\n"
        f"  InstallerUrl: {installer_url}\n"
        f"  InstallerSha256: {win_sha256}\n"
        "ManifestType: installer\n"
        f"ManifestVersion: {MANIFEST_VERSION}\n"
    )

    return {
        f"{PACKAGE_ID}.yaml": version_yaml,
        f"{PACKAGE_ID}.locale.en-US.yaml": en_locale_yaml,
        f"{PACKAGE_ID}.locale.zh-CN.yaml": zh_locale_yaml,
        f"{PACKAGE_ID}.installer.yaml": installer_yaml,
    }


def _check_single_match(pattern: str, text: str, label: str, path: Path) -> str:
    matches = re.findall(pattern, text, flags=re.MULTILINE)
    if len(matches) != 1:
        raise ValidationError(
            f"{path}: expected exactly 1 {label} stanza, found {len(matches)}"
        )
    return matches[0]


def validate_homebrew_cask(cask_path: Path, *, check_ruby: bool = True) -> dict[str, str]:
    if not cask_path.is_file():
        raise ValidationError(f"Homebrew Cask file not found: {cask_path}")
    text = cask_path.read_text(encoding="utf-8")

    if not re.search(r'^cask "kurocat" do\s*$', text, flags=re.MULTILINE):
        raise ValidationError(f"{cask_path}: missing `cask \"kurocat\" do` header")

    version = _check_single_match(r'^  version "([^"]+)"\s*$', text, "version", cask_path)
    validate_version(version)

    sha256 = _check_single_match(r'^  sha256 "([^"]+)"\s*$', text, "sha256", cask_path)
    if not SHA256_LOWER_RE.fullmatch(sha256):
        raise ValidationError(
            f"{cask_path}: sha256 must be 64 lowercase hex characters, got {sha256!r}"
        )

    expected_url = (
        f"https://github.com/{REPO_SLUG}/releases/download/v#{{version}}/{MACOS_ASSET_NAME}"
    )
    url = _check_single_match(r'^  url "([^"]+)"\s*$', text, "url", cask_path)
    if url != expected_url:
        raise ValidationError(
            f"{cask_path}: url {url!r} does not match expected {expected_url!r}"
        )
    if re.search(r"^\s+verified:", text, flags=re.MULTILINE):
        raise ValidationError(
            f"{cask_path}: deprecated `verified:` parameter must not be used in `url` stanza"
        )

    name = _check_single_match(r'^  name "([^"]+)"\s*$', text, "name", cask_path)
    if name != PACKAGE_NAME:
        raise ValidationError(f"{cask_path}: name {name!r} must be {PACKAGE_NAME!r}")

    desc = _check_single_match(r'^  desc "([^"]+)"\s*$', text, "desc", cask_path)
    if len(desc) > 80:
        raise ValidationError(
            f"{cask_path}: desc exceeds Homebrew 80-char limit ({len(desc)} chars)"
        )
    if re.match(r"^(a|an|the)\s+", desc, flags=re.IGNORECASE):
        raise ValidationError(f"{cask_path}: desc must not start with an article: {desc!r}")
    if desc.endswith((".", "!")):
        raise ValidationError(f"{cask_path}: desc must not end with punctuation: {desc!r}")
    if "kurocat" in desc.lower():
        raise ValidationError(f"{cask_path}: desc must not repeat the cask name: {desc!r}")

    homepage = _check_single_match(r'^  homepage "([^"]+)"\s*$', text, "homepage", cask_path)
    if homepage != HOMEPAGE_URL:
        raise ValidationError(
            f"{cask_path}: homepage {homepage!r} must be {HOMEPAGE_URL!r}"
        )

    if not re.search(
        r"^  livecheck do\n    url :url\n    strategy :github_latest\n  end$",
        text,
        flags=re.MULTILINE,
    ):
        raise ValidationError(
            f"{cask_path}: missing standard livecheck block (url :url / strategy :github_latest)"
        )

    if not re.search(
        r'^  depends_on (:macos|macos: (">= :big_sur"|:big_sur))\s*$',
        text,
        flags=re.MULTILINE,
    ):
        raise ValidationError(
            f"{cask_path}: missing valid macOS depends_on stanza (expected `depends_on :macos`)"
        )

    if '  app "KuroCat.app"' not in text:
        raise ValidationError(f"{cask_path}: missing `app \"KuroCat.app\"`")

    zap_match = re.search(r"^  zap trash: \[\n(.*?)\n  \]$", text, flags=re.MULTILINE | re.DOTALL)
    if not zap_match:
        raise ValidationError(f"{cask_path}: missing `zap trash: [...]` block")
    zap_paths = re.findall(r'^    "([^"]+)",?\s*$', zap_match.group(1), flags=re.MULTILINE)
    expected_zap_subset = {
        "~/Library/Application Support/KuroCat",
        "~/Library/Preferences/com.chanke.kurocat.plist",
    }
    if not expected_zap_subset.issubset(set(zap_paths)):
        raise ValidationError(
            f"{cask_path}: zap trash must include {sorted(expected_zap_subset)}"
        )
    if zap_paths != sorted(zap_paths):
        raise ValidationError(
            f"{cask_path}: zap trash entries must be sorted alphabetically: {zap_paths}"
        )

    if check_ruby:
        ruby_bin = shutil.which("ruby")
        if ruby_bin:
            proc = subprocess.run(
                [ruby_bin, "-c", str(cask_path)],
                capture_output=True,
                text=True,
                check=False,
            )
            if proc.returncode != 0:
                raise ValidationError(
                    f"ruby -c failed on {cask_path}: {(proc.stderr or proc.stdout).strip()}"
                )

    return {"version": version, "macos_sha256": sha256}


def _check_keys(
    data: dict[str, Any],
    *,
    allowed: set[str],
    required: set[str],
    source: Path,
) -> None:
    missing = sorted(required - set(data.keys()))
    if missing:
        raise ValidationError(f"{source}: missing required keys: {', '.join(missing)}")
    unknown = sorted(set(data.keys()) - allowed)
    if unknown:
        raise ValidationError(f"{source}: unknown schema keys: {', '.join(unknown)}")


def _validate_url(value: Any, field: str, source: Path) -> str:
    if not isinstance(value, str) or not URL_RE.fullmatch(value) or len(value) > 2048:
        raise ValidationError(f"{source}: invalid URL for {field}: {value!r}")
    return value


def _validate_locale_manifest(
    path: Path,
    *,
    expected_version: str,
    expected_locale: str,
    is_default: bool,
) -> None:
    if not path.is_file():
        raise ValidationError(f"Winget locale manifest not found: {path}")
    raw_text = path.read_text(encoding="utf-8")
    data = parse_winget_yaml(raw_text, source=str(path))

    manifest_type = "defaultLocale" if is_default else "locale"
    expected_schema = (
        f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.{manifest_type}.{MANIFEST_VERSION}.schema.json"
    )
    if expected_schema not in raw_text:
        raise ValidationError(f"{path}: missing schema header {expected_schema!r}")

    _check_keys(
        data,
        allowed=DEFAULT_LOCALE_ALLOWED_KEYS if is_default else LOCALE_ALLOWED_KEYS,
        required=DEFAULT_LOCALE_REQUIRED_KEYS if is_default else LOCALE_REQUIRED_KEYS,
        source=path,
    )

    if data["PackageIdentifier"] != PACKAGE_ID or not WINGET_ID_RE.fullmatch(
        data["PackageIdentifier"]
    ):
        raise ValidationError(
            f"{path}: PackageIdentifier must be {PACKAGE_ID!r}, got {data['PackageIdentifier']!r}"
        )
    if data["PackageVersion"] != expected_version:
        raise ValidationError(
            f"{path}: PackageVersion {data['PackageVersion']!r} != directory version {expected_version!r}"
        )
    if data["PackageLocale"] != expected_locale or not WINGET_LOCALE_RE.fullmatch(
        data["PackageLocale"]
    ):
        raise ValidationError(
            f"{path}: PackageLocale must be {expected_locale!r}, got {data['PackageLocale']!r}"
        )
    if data["ManifestType"] != manifest_type:
        raise ValidationError(
            f"{path}: ManifestType must be {manifest_type!r}, got {data['ManifestType']!r}"
        )
    if data["ManifestVersion"] != MANIFEST_VERSION or not WINGET_MANIFEST_VER_RE.fullmatch(
        data["ManifestVersion"]
    ):
        raise ValidationError(
            f"{path}: ManifestVersion must be {MANIFEST_VERSION!r}, got {data['ManifestVersion']!r}"
        )

    if data.get("Publisher") != PUBLISHER:
        raise ValidationError(f"{path}: Publisher must be {PUBLISHER!r}")
    if data.get("PackageName") != PACKAGE_NAME:
        raise ValidationError(f"{path}: PackageName must be {PACKAGE_NAME!r}")
    if data.get("License") != LICENSE_NAME:
        raise ValidationError(f"{path}: License must be {LICENSE_NAME!r}")
    if data.get("PackageUrl") != HOMEPAGE_URL:
        raise ValidationError(f"{path}: PackageUrl must be {HOMEPAGE_URL!r}")
    if data.get("PublisherUrl") != HOMEPAGE_URL:
        raise ValidationError(f"{path}: PublisherUrl must be {HOMEPAGE_URL!r}")

    expected_notes = f"https://github.com/{REPO_SLUG}/releases/tag/v{expected_version}"
    if data.get("ReleaseNotesUrl") != expected_notes:
        raise ValidationError(
            f"{path}: ReleaseNotesUrl must be {expected_notes!r}, got {data.get('ReleaseNotesUrl')!r}"
        )

    for url_field in (
        "PublisherUrl",
        "PublisherSupportUrl",
        "PackageUrl",
        "LicenseUrl",
        "CopyrightUrl",
        "ReleaseNotesUrl",
    ):
        if url_field in data:
            _validate_url(data[url_field], url_field, path)

    short_desc = data.get("ShortDescription", "")
    if not isinstance(short_desc, str) or not (3 <= len(short_desc) <= 256):
        raise ValidationError(f"{path}: ShortDescription length must be 3..256")
    desc = data.get("Description", "")
    if not isinstance(desc, str) or not (3 <= len(desc) <= 10000):
        raise ValidationError(f"{path}: Description length must be 3..10000")

    if is_default:
        moniker = data.get("Moniker")
        if moniker is not None and (not isinstance(moniker, str) or not (1 <= len(moniker) <= 40)):
            raise ValidationError(f"{path}: invalid Moniker {moniker!r}")

    tags = data.get("Tags")
    if not isinstance(tags, list) or not (1 <= len(tags) <= 16):
        raise ValidationError(f"{path}: Tags must be a list of 1..16 items")
    if len(set(tags)) != len(tags):
        raise ValidationError(f"{path}: Tags must be unique")
    for tag in tags:
        if not isinstance(tag, str) or not (1 <= len(tag) <= 40):
            raise ValidationError(f"{path}: invalid tag {tag!r}")


def validate_winget_version_dir(version_dir: Path) -> dict[str, str]:
    version = validate_version(version_dir.name)

    version_path = version_dir / f"{PACKAGE_ID}.yaml"
    en_path = version_dir / f"{PACKAGE_ID}.locale.en-US.yaml"
    zh_path = version_dir / f"{PACKAGE_ID}.locale.zh-CN.yaml"
    installer_path = version_dir / f"{PACKAGE_ID}.installer.yaml"

    if not version_path.is_file():
        raise ValidationError(f"Winget version manifest not found: {version_path}")
    v_text = version_path.read_text(encoding="utf-8")
    v_schema = f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.version.{MANIFEST_VERSION}.schema.json"
    if v_schema not in v_text:
        raise ValidationError(f"{version_path}: missing schema header {v_schema!r}")
    v_data = parse_winget_yaml(v_text, source=str(version_path))
    _check_keys(
        v_data,
        allowed=VERSION_ALLOWED_KEYS,
        required=VERSION_REQUIRED_KEYS,
        source=version_path,
    )
    if v_data["PackageIdentifier"] != PACKAGE_ID:
        raise ValidationError(f"{version_path}: PackageIdentifier must be {PACKAGE_ID!r}")
    if v_data["PackageVersion"] != version:
        raise ValidationError(
            f"{version_path}: PackageVersion {v_data['PackageVersion']!r} != {version!r}"
        )
    if v_data["DefaultLocale"] != "en-US":
        raise ValidationError(f"{version_path}: DefaultLocale must be 'en-US'")
    if v_data["ManifestType"] != "version":
        raise ValidationError(f"{version_path}: ManifestType must be 'version'")
    if v_data["ManifestVersion"] != MANIFEST_VERSION:
        raise ValidationError(f"{version_path}: ManifestVersion must be {MANIFEST_VERSION!r}")

    _validate_locale_manifest(
        en_path, expected_version=version, expected_locale="en-US", is_default=True
    )
    _validate_locale_manifest(
        zh_path, expected_version=version, expected_locale="zh-CN", is_default=False
    )

    if not installer_path.is_file():
        raise ValidationError(f"Winget installer manifest not found: {installer_path}")
    i_text = installer_path.read_text(encoding="utf-8")
    i_schema = f"# yaml-language-server: $schema=https://aka.ms/winget-manifest.installer.{MANIFEST_VERSION}.schema.json"
    if i_schema not in i_text:
        raise ValidationError(f"{installer_path}: missing schema header {i_schema!r}")
    i_data = parse_winget_yaml(i_text, source=str(installer_path))
    _check_keys(
        i_data,
        allowed=INSTALLER_ALLOWED_KEYS,
        required=INSTALLER_REQUIRED_KEYS,
        source=installer_path,
    )
    if i_data["PackageIdentifier"] != PACKAGE_ID:
        raise ValidationError(f"{installer_path}: PackageIdentifier must be {PACKAGE_ID!r}")
    if i_data["PackageVersion"] != version:
        raise ValidationError(
            f"{installer_path}: PackageVersion {i_data['PackageVersion']!r} != {version!r}"
        )
    if i_data.get("InstallerType") != "portable":
        raise ValidationError(f"{installer_path}: InstallerType must be 'portable'")
    if i_data.get("Commands") != ["kurocat"]:
        raise ValidationError(f"{installer_path}: Commands must be ['kurocat']")
    if "ReleaseDate" in i_data:
        validate_release_date(str(i_data["ReleaseDate"]))
    if i_data["ManifestType"] != "installer":
        raise ValidationError(f"{installer_path}: ManifestType must be 'installer'")
    if i_data["ManifestVersion"] != MANIFEST_VERSION:
        raise ValidationError(f"{installer_path}: ManifestVersion must be {MANIFEST_VERSION!r}")

    installers = i_data["Installers"]
    if not isinstance(installers, list) or not installers:
        raise ValidationError(f"{installer_path}: Installers must be a non-empty list")

    expected_win_url = (
        f"https://github.com/{REPO_SLUG}/releases/download/v{version}/{WINDOWS_ASSET_NAME}"
    )
    x64_sha: str | None = None
    for entry in installers:
        if not isinstance(entry, dict):
            raise ValidationError(f"{installer_path}: each Installers entry must be a mapping")
        _check_keys(
            entry,
            allowed=INSTALLER_ENTRY_ALLOWED_KEYS,
            required=INSTALLER_ENTRY_REQUIRED_KEYS,
            source=installer_path,
        )
        arch = entry["Architecture"]
        url = _validate_url(entry["InstallerUrl"], "InstallerUrl", installer_path)
        sha = entry["InstallerSha256"]
        if not isinstance(sha, str) or not SHA256_UPPER_RE.fullmatch(sha):
            raise ValidationError(
                f"{installer_path}: InstallerSha256 must be 64 uppercase hex chars, got {sha!r}"
            )
        if arch == "x64":
            if url != expected_win_url:
                raise ValidationError(
                    f"{installer_path}: InstallerUrl {url!r} != expected {expected_win_url!r}"
                )
            x64_sha = sha

    if x64_sha is None:
        raise ValidationError(f"{installer_path}: missing x64 installer entry")

    return {"version": version, "win_sha256": x64_sha}


def check_packaging(
    packaging_dir: Path,
    *,
    release_json_path: Path | None = None,
    sha256sums_path: Path | None = None,
    check_ruby: bool = True,
) -> dict[str, Any]:
    cask_path = packaging_dir / "homebrew" / "Casks" / "kurocat.rb"
    cask_info = validate_homebrew_cask(cask_path, check_ruby=check_ruby)

    winget_pkg_root = packaging_dir / "winget" / "manifests" / "c" / PUBLISHER / PACKAGE_NAME
    if not winget_pkg_root.is_dir():
        raise ValidationError(f"Winget manifest directory not found: {winget_pkg_root}")

    version_dirs = [p for p in winget_pkg_root.iterdir() if p.is_dir()]
    if not version_dirs:
        raise ValidationError(f"No Winget version directories found in {winget_pkg_root}")

    validated_versions: dict[str, dict[str, str]] = {}
    for vdir in sorted(version_dirs, key=lambda p: p.name):
        info = validate_winget_version_dir(vdir)
        validated_versions[info["version"]] = info

    latest_winget_version = max(validated_versions.keys(), key=semver_tuple)
    latest_winget = validated_versions[latest_winget_version]

    if cask_info["version"] != latest_winget_version:
        raise ValidationError(
            f"Version mismatch: Homebrew Cask is {cask_info['version']!r}, "
            f"latest Winget manifest is {latest_winget_version!r}"
        )

    if release_json_path is not None:
        rel = load_release_json(release_json_path)
        if rel["version"] != cask_info["version"]:
            raise ValidationError(
                f"Version mismatch with {release_json_path}: "
                f"release.json={rel['version']!r}, manifests={cask_info['version']!r}"
            )
        if rel["macos_sha256"] != cask_info["macos_sha256"]:
            raise ValidationError(
                f"macOS SHA-256 mismatch with {release_json_path}: "
                f"release.json={rel['macos_sha256']}, cask={cask_info['macos_sha256']}"
            )
        if rel["win_sha256"] != latest_winget["win_sha256"]:
            raise ValidationError(
                f"Windows SHA-256 mismatch with {release_json_path}: "
                f"release.json={rel['win_sha256']}, winget={latest_winget['win_sha256']}"
            )

    if sha256sums_path is not None:
        sums = parse_sha256sums(sha256sums_path)
        if MACOS_ASSET_NAME not in sums:
            raise ValidationError(f"{sha256sums_path}: missing {MACOS_ASSET_NAME}")
        if WINDOWS_ASSET_NAME not in sums:
            raise ValidationError(f"{sha256sums_path}: missing {WINDOWS_ASSET_NAME}")
        if sums[MACOS_ASSET_NAME].lower() != cask_info["macos_sha256"]:
            raise ValidationError(
                f"macOS SHA-256 mismatch with {sha256sums_path}: "
                f"sums={sums[MACOS_ASSET_NAME].lower()}, cask={cask_info['macos_sha256']}"
            )
        if sums[WINDOWS_ASSET_NAME].upper() != latest_winget["win_sha256"]:
            raise ValidationError(
                f"Windows SHA-256 mismatch with {sha256sums_path}: "
                f"sums={sums[WINDOWS_ASSET_NAME].upper()}, winget={latest_winget['win_sha256']}"
            )

    return {
        "version": cask_info["version"],
        "macos_sha256": cask_info["macos_sha256"],
        "win_sha256": latest_winget["win_sha256"],
        "winget_versions": sorted(validated_versions.keys(), key=semver_tuple),
    }


def update_packaging(
    packaging_dir: Path,
    *,
    version: str,
    macos_sha256: str,
    win_sha256: str,
    release_date: str | None = None,
    check_ruby: bool = True,
) -> list[Path]:
    version = validate_version(version)
    macos_sha = validate_sha256(macos_sha256, label="macOS", uppercase=False)
    win_sha = validate_sha256(win_sha256, label="Windows", uppercase=True)
    if release_date is not None:
        release_date = validate_release_date(release_date)

    written: list[Path] = []

    cask_path = packaging_dir / "homebrew" / "Casks" / "kurocat.rb"
    cask_path.parent.mkdir(parents=True, exist_ok=True)
    if cask_path.is_file():
        existing = cask_path.read_text(encoding="utf-8")
        updated, v_count = re.subn(
            r'^(  version )"[^"]+"$',
            rf'\1"{version}"',
            existing,
            flags=re.MULTILINE,
        )
        updated, s_count = re.subn(
            r'^(  sha256 )"[^"]+"$',
            rf'\1"{macos_sha}"',
            updated,
            flags=re.MULTILINE,
        )
        if v_count != 1 or s_count != 1:
            raise ValidationError(
                f"{cask_path}: failed to update version/sha256 cleanly "
                f"(version matches={v_count}, sha256 matches={s_count})"
            )
        cask_path.write_text(updated, encoding="utf-8")
    else:
        cask_path.write_text(render_homebrew_cask(version, macos_sha), encoding="utf-8")
    written.append(cask_path)

    winget_dir = (
        packaging_dir / "winget" / "manifests" / "c" / PUBLISHER / PACKAGE_NAME / version
    )
    winget_dir.mkdir(parents=True, exist_ok=True)
    for filename, content in render_winget_manifests(
        version, win_sha, release_date=release_date
    ).items():
        out_path = winget_dir / filename
        out_path.write_text(content, encoding="utf-8")
        written.append(out_path)

    check_packaging(packaging_dir, check_ruby=check_ruby)
    return written


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(
        description="Update and verify KuroCat Homebrew Cask and Winget manifests."
    )
    parser.add_argument(
        "--check",
        action="store_true",
        help="Validate Homebrew Cask and Winget manifests without modifying files.",
    )
    parser.add_argument(
        "--packaging-dir",
        type=Path,
        default=DEFAULT_PACKAGING_DIR,
        help=f"Path to packaging directory (default: {DEFAULT_PACKAGING_DIR}).",
    )
    parser.add_argument(
        "--release-json",
        type=Path,
        default=None,
        help="Path to release.json (e.g. scripts/homepage/release.json).",
    )
    parser.add_argument(
        "--skip-release-json",
        action="store_true",
        help="In --check mode, do not auto-compare against scripts/homepage/release.json.",
    )
    parser.add_argument(
        "--sha256sums",
        type=Path,
        default=None,
        help="Path to official SHA256SUMS.txt.",
    )
    parser.add_argument(
        "--version",
        default=None,
        help="Strict semver version without leading 'v' (e.g. 1.8.3).",
    )
    parser.add_argument(
        "--macos-sha256",
        default=None,
        help="64-character hex SHA-256 for KuroCat-macOS-universal.zip.",
    )
    parser.add_argument(
        "--win-sha256",
        default=None,
        help="64-character hex SHA-256 for KuroCat-Windows-x64.exe.",
    )
    parser.add_argument(
        "--release-date",
        default=None,
        help="Optional installer ReleaseDate (YYYY-MM-DD).",
    )
    parser.add_argument(
        "--skip-ruby",
        action="store_true",
        help="Skip invoking `ruby -c` during Cask validation.",
    )
    return parser


def main(argv: list[str] | None = None) -> int:
    parser = build_parser()
    args = parser.parse_args(argv)
    packaging_dir: Path = args.packaging_dir.resolve()
    check_ruby = not args.skip_ruby

    try:
        if args.check:
            release_json_path: Path | None = args.release_json
            if (
                release_json_path is None
                and not args.skip_release_json
                and packaging_dir == DEFAULT_PACKAGING_DIR.resolve()
                and DEFAULT_RELEASE_JSON.is_file()
            ):
                release_json_path = DEFAULT_RELEASE_JSON

            summary = check_packaging(
                packaging_dir,
                release_json_path=release_json_path,
                sha256sums_path=args.sha256sums,
                check_ruby=check_ruby,
            )
            print(
                f"OK: packaging manifests verified (version={summary['version']}, "
                f"winget_versions={','.join(summary['winget_versions'])})"
            )
            return 0

        version = args.version
        macos_sha = args.macos_sha256
        win_sha = args.win_sha256
        release_date = args.release_date

        if args.release_json is not None and args.sha256sums is not None:
            raise ValidationError("Specify either --release-json or --sha256sums, not both")

        if args.release_json is not None:
            rel = load_release_json(args.release_json)
            if version is not None and version != rel["version"]:
                raise ValidationError(
                    f"--version {version!r} conflicts with {args.release_json} ({rel['version']!r})"
                )
            version = rel["version"]
            macos_sha = macos_sha or rel["macos_sha256"]
            win_sha = win_sha or rel["win_sha256"]
            release_date = release_date or rel["release_date"]
        elif args.sha256sums is not None:
            if not version:
                raise ValidationError("--version is required when using --sha256sums")
            sums = parse_sha256sums(args.sha256sums)
            if MACOS_ASSET_NAME not in sums:
                raise ValidationError(f"{args.sha256sums}: missing {MACOS_ASSET_NAME}")
            if WINDOWS_ASSET_NAME not in sums:
                raise ValidationError(f"{args.sha256sums}: missing {WINDOWS_ASSET_NAME}")
            macos_sha = macos_sha or sums[MACOS_ASSET_NAME]
            win_sha = win_sha or sums[WINDOWS_ASSET_NAME]

        if not version or not macos_sha or not win_sha:
            raise ValidationError(
                "Update mode requires --release-json, or --version + --sha256sums, "
                "or --version + --macos-sha256 + --win-sha256 (or pass --check)"
            )

        written = update_packaging(
            packaging_dir,
            version=version,
            macos_sha256=macos_sha,
            win_sha256=win_sha,
            release_date=release_date,
            check_ruby=check_ruby,
        )
        print(f"Updated {len(written)} manifest files for KuroCat v{version}:")
        for path in written:
            print(f"  - {path}")
        return 0
    except ValidationError as exc:
        print(f"ERROR: {exc}", file=sys.stderr)
        return 1


if __name__ == "__main__":
    raise SystemExit(main())
