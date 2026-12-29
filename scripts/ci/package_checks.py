# SPDX-License-Identifier: MIT
"""The format checks of scripts/ci/package_e2e.py."""

from __future__ import annotations

import base64
import hashlib
import json
import os
import shutil
import subprocess
import sys
import tarfile
import urllib.parse
import xml.etree.ElementTree as ET
import zipfile
from pathlib import Path

LICENSES = ("LICENSE", "THIRD_PARTY_NOTICES.md", "THIRD_PARTY_LICENSES.txt", "sbom.spdx.json")
BLOCK = 65536


def fail(message: str) -> None:
    raise SystemExit(f"FAIL: {message}")


def run(command: list[str], cwd: Path | None = None, env: dict[str, str] | None = None,
        expect: int = 0) -> str:
    print("+", " ".join(command), flush=True)
    result = subprocess.run(command, cwd=cwd, env=env, text=True, stdin=subprocess.DEVNULL,
                            stdout=subprocess.PIPE, stderr=subprocess.STDOUT)
    sys.stdout.write(result.stdout)
    if result.returncode != expect:
        fail(f"{command[0]} exited {result.returncode}, expected {expect}")
    return result.stdout


def add_package_table(config: Path, table: dict) -> None:
    document = json.loads(config.read_text(encoding="utf-8"))
    document["package"] = table
    config.write_text(json.dumps(document, indent=2) + "\n", encoding="utf-8", newline="\n")


def user_env(home: Path) -> dict[str, str]:
    env = {k: v for k, v in os.environ.items() if not k.startswith("XDG_")
           or k == "XDG_RUNTIME_DIR"}
    env["HOME"] = str(home)
    env["MESA_SHADER_CACHE_DISABLE"] = "true"  # the driver's own cache is not the app's
    return env


def unpack(archive: Path, into: Path) -> Path:
    into.mkdir(parents=True)
    with tarfile.open(archive) as tar:
        tar.extractall(into, filter="tar")
    return into


def licenses_present(names: set[str], prefix: str) -> None:
    for name in LICENSES:
        if f"{prefix}slots/a/licenses/{name}" not in names:
            fail(f"{prefix}: missing {name}")


def slots(installed: Path, name: str, run_app, env: dict[str, str]) -> None:
    """The layout the updater switches: a second slot runs when `current` names it."""
    shutil.copytree(installed / "slots" / "a", installed / "slots" / "b")
    (installed / "current").write_text("b\n")
    shutil.rmtree(installed / "slots" / "a")
    run_app([str(installed / name)], env)
    (installed / "current").write_text("../x\n")
    run([str(installed / name), "--help"], env=env, expect=127)
    shutil.copytree(installed / "slots" / "b", installed / "slots" / "a")
    (installed / "current").write_text("a\n")


def updater_files(installed: Path) -> None:
    """What the updater may leave under the root; the uninstaller removes it."""
    for name in ("state.json", "state.lock", "stage.lock", "state.json.1.tmp", "current.1.tmp"):
        (installed / name).write_text("x\n")
    shutil.copytree(installed / "slots" / "a", installed / "slots" / "b")


def only_data_left(home: Path, kept: list[Path]) -> None:
    mime = home / ".local" / "share" / "mime"
    for path in home.rglob("*"):
        if path.is_dir() and not path.is_symlink():
            continue
        # The shared caches update-mime-database and update-desktop-database keep are not ours.
        if (mime in path.parents and mime / "packages" not in path.parents) or \
                path.name == "mimeinfo.cache":
            continue
        if not any(data in path.parents for data in kept):
            fail(f"left behind: {path}")


def flatpak_sources(source: Path, app_id: str, name: str) -> None:
    manifest = json.loads((source / f"{app_id}.json").read_text())
    if manifest["app-id"] != app_id or manifest["command"] != name:
        fail("flatpak manifest names the wrong app")
    if "--device=dri" not in manifest["finish-args"]:
        fail("flatpak manifest gives no GPU access")
    for path in (source / "files" / "root" / name, source / "files" / "root" / "current",
                 source / "files" / "share" / "applications" / f"{app_id}.desktop"):
        if not path.exists():
            fail(f"flatpak sources miss {path}")


def portable_zip(archive: Path, name: str) -> None:
    with zipfile.ZipFile(archive) as zipped:
        if zipped.testzip() is not None:
            fail("portable zip is corrupt")
        names = set(zipped.namelist())
        if zipped.read(f"{name}/current") != b"a\n":
            fail("portable zip: current is not a")
    for entry in (f"{name}/{name}.exe", f"{name}/slots/a/{name}.exe", f"{name}/app.ico",
                  f"{name}/slots/a/payload.json"):
        if entry not in names:
            fail(f"portable zip misses {entry}")
    licenses_present(names, f"{name}/")


def msix(package: Path, name: str) -> None:
    """Checks the block map against the stored bytes, as Windows does when it installs."""
    ns = "{http://schemas.microsoft.com/appx/2010/blockmap}"
    with zipfile.ZipFile(package) as zipped:
        if zipped.testzip() is not None:
            fail("msix: corrupt ZIP")
        infos = {urllib.parse.unquote(i.filename): i for i in zipped.infolist()}
        blocks = ET.fromstring(zipped.read("AppxBlockMap.xml"))
        listed = set()
        for file in blocks.findall(f"{ns}File"):
            path = file.get("Name").replace("\\", "/")
            listed.add(path)
            info = infos[path]
            data = zipped.read(info)
            if int(file.get("Size")) != len(data) or info.compress_type != zipfile.ZIP_STORED:
                fail(f"msix: wrong size or compression for {path}")
            if int(file.get("LfhSize")) != 30 + len(info.filename) + len(info.extra):
                fail(f"msix: wrong LfhSize for {path}")
            hashes = [base64.b64encode(hashlib.sha256(data[i:i + BLOCK]).digest()).decode()
                      for i in range(0, len(data), BLOCK)]
            if hashes != [b.get("Hash") for b in file.findall(f"{ns}Block")]:
                fail(f"msix: block hashes differ for {path}")
        if listed != set(infos) - {"AppxBlockMap.xml", "[Content_Types].xml"}:
            fail("msix: the block map does not list every file")
        ET.fromstring(zipped.read("[Content_Types].xml"))
        manifest = ET.fromstring(zipped.read("AppxManifest.xml"))
    foundation = "{http://schemas.microsoft.com/appx/manifest/foundation/windows10}"
    identity = manifest.find(f"{foundation}Identity")
    application = manifest.find(f"{foundation}Applications/{foundation}Application")
    if identity.get("Name") != "com.example.settings-app" or identity.get("Version") != "0.1.0.0":
        fail(f"msix: identity {identity.attrib}")
    if application.get("Executable") != f"{name}.exe":
        fail("msix: the application does not start the launcher")
    licenses_present(listed, "")


def msi(package: Path, name: str, per_machine: bool) -> None:
    files = run(["msiinfo", "export", str(package), "File"])
    for entry in (name + ".exe", "current", "payload.json", "sbom.spdx.json"):
        if entry not in files:
            fail(f"msi: no {entry}")
    registry = run(["msiinfo", "export", str(package), "Registry"])
    if "settings-app\\shell\\open\\command" not in registry:
        fail("msi: no protocol handler")
    run(["msiinfo", "export", str(package), "Shortcut"])
    out = package.parent / f"extract-{int(per_machine)}"
    run(["msiextract", "-C", str(out), str(package)])
    found = sorted(out.rglob("current"))
    if len(found) != 1 or not (found[0].parent / "slots" / "a" / f"{name}.exe").exists():
        fail(f"msi: the install layout is wrong under {out}")
