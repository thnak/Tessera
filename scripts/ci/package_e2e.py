#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
"""Package a `tessera new` app and install, run and uninstall what comes out (issue #1863).

Scaffolds the settings template, builds it against this checkout, runs `tessera package` and checks
every Linux format for real and the Windows formats structurally (they are packaged from stand-in PE
files: nothing Windows runs here).

    xvfb-run -a python3 -B scripts/ci/package_e2e.py --tessera build/ci/src/harness/tessera_harness_cli \
        --work build/package-e2e [--appimage-runtime FILE] [--require appimage,msi]

The update checks launch the installed app in a window, so run it under xvfb-run.

A format whose host tool is missing (mksquashfs and a runtime, flatpak-builder, wixl) is reported
as SKIP; --require turns a skip into a failure. Exit 0 when nothing failed.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
from pathlib import Path

sys.path.insert(0, str(Path(__file__).resolve().parent))
import new_project_capture as capture  # noqa: E402
import package_checks as checks  # noqa: E402

ROOT = Path(__file__).resolve().parents[2]
NAME = "settings-app"
APP_ID = "com.example.settings_app"
PACKAGE_TABLE = {
    "protocols": ["settings-app"],
    "fileAssociations": [
        {"extension": "sapp", "mimeType": "application/x-settings-app", "name": "Settings file"}
    ],
    "perMachine": True,
    "data": [
        # The window title's cache: the pipeline cache a launch with a window writes.
        {"kind": "cache", "path": "Settings-App"},
        {"kind": "cache", "path": APP_ID},
        {"kind": "settings", "path": APP_ID},
        {"kind": "documents", "path": "Settings App"},
    ],
}
BASES = {"cache": ".cache", "settings": ".config", "documents": ".local/share"}


class Lane:
    def __init__(self, args: argparse.Namespace):
        self.args = args
        self.work = Path(args.work).resolve()
        self.tessera = str(Path(args.tessera).resolve())
        self.project = self.work / NAME
        self.dist = self.work / "dist"
        self.build = self.project / "build"
        self.required = set(filter(None, args.require.split(",")))
        self.skipped: list[str] = []

    def skip(self, what: str, why: str) -> None:
        if what in self.required:
            checks.fail(f"{what} is required but skipped: {why}")
        print(f"SKIP: {what}: {why}")
        self.skipped.append(what)

    def scaffold_and_build(self) -> None:
        capture.run([self.tessera, "new", str(self.project), "--template", "settings"])
        fonts = self.project / "assets" / "fonts"
        fonts.mkdir(parents=True, exist_ok=True)
        shutil.copy(capture.FONT, fonts / "NotoSans-Regular.ttf")
        checks.add_package_table(self.project / "tessera.json", PACKAGE_TABLE)
        self.update_key = self.enable_updates()
        capture.run(["cmake", "-S", str(self.project), "-B", str(self.build), "-G", "Ninja",
                     "-DCMAKE_BUILD_TYPE=Release", f"-DTESSERA_SOURCE_DIR={ROOT}",
                     *self.args.cmake_arg])
        capture.run(["cmake", "--build", str(self.build), "--target", NAME, "-j", self.args.jobs])

    def enable_updates(self) -> str:
        """A release key, and the `updates` table that makes the packaged app update itself."""
        tool = Path(self.args.update_tool).resolve()
        if not tool.is_file():
            checks.fail(f"tessera-update not found at {tool}; build tessera_update_tool")
        self.update_tool = str(tool)
        key = checks.run([self.update_tool, "keygen", "--secret",
                          str(self.work / "release.key")]).strip().splitlines()[-1]
        config = self.project / "tessera.json"
        document = json.loads(config.read_text())
        document["updates"] = {"enabled": True, "channel": "stable",
                               "source": str(self.work / "share"),
                               "publicKey": f"ed25519:{key}", "autoApply": "onRestart", "applyWithoutAsking": False}
        config.write_text(json.dumps(document, indent=2) + "\n")
        return key

    def publish(self, installed: Path, version: str, broken: bool = False) -> None:
        """A newer release of the installed payload, checked the way a publisher would."""
        payload = self.work / f"payload-{version}"
        shutil.copytree(installed / "slots" / "a", payload)
        document = json.loads((payload / "payload.json").read_text())
        document["version"] = version
        (payload / "payload.json").write_text(json.dumps(document) + "\n")
        if broken:  # the same binary, which now fails before it can present a frame
            (payload / "assets" / "fonts" / "NotoSans-Regular.ttf").write_bytes(b"not a font")
        share = str(self.work / "share")
        checks.run([self.update_tool, "publish", "--payload", str(payload), "--release", share,
                    "--secret", str(self.work / "release.key")])
        checks.run([self.tessera, "package", "verify", share, "--project", str(self.project)])

    def present(self, launcher: Path, env: dict[str, str]) -> None:
        """Runs the installed app in its window: the framework reports it healthy by itself."""
        elsewhere = self.work / "elsewhere"
        elsewhere.mkdir(exist_ok=True)
        output = checks.run([str(launcher), "--frames", "3"], cwd=elsewhere, env=env)
        if f"{NAME}: skipped" in output:
            checks.fail("no window: the update checks need a display (run under xvfb-run)")
        if "TESSERA_UPDATE_HEALTH" in output or " presented=0" in output:
            checks.fail("the launched app presented nothing or could not report its health")

    def updates(self, installed: Path, launcher: Path, env: dict[str, str]) -> None:
        """An update that fails before its first frame is rolled back; a good one is confirmed by
        the launched app and kept. All through the installed launcher."""
        where = ["--root", str(installed), "--app", APP_ID, "--platform",
                 f"linux-{os.uname().machine}", "--key", self.update_key]

        def fetch() -> None:
            checks.run([self.update_tool, "fetch", *where, "--source",
                        str(self.work / "share"), "--auto", "yes"], env=env)

        def expect(slot: str, pending: bool, when: str) -> None:
            found = (installed / "current").read_text().strip()
            state = json.loads((installed / "state.json").read_text())
            if found != slot or state["pending"] != pending:
                checks.fail(f"{when}: current={found!r} pending={state['pending']}, expected "
                            f"{slot!r} pending={pending}")

        self.publish(installed, "0.2.0", broken=True)
        fetch()
        expect("a", False, "after download")
        for attempt in ("first", "second"):
            checks.run([str(launcher), "--frames", "3"], cwd=self.work, env=env, expect=-6)
            expect("b", True, f"{attempt} launch of the broken version")
        self.present(launcher, env)
        expect("a", False, "rollback after two launches without a frame")

        self.publish(installed, "0.3.0")
        fetch()
        self.run_app([str(launcher)], env)  # a capture exits without presenting a window frame
        expect("b", True, "a launch that presents nothing")
        self.present(launcher, env)
        expect("b", False, "the first presented frame")
        for _ in range(3):
            self.run_app([str(launcher)], env)
        expect("b", False, "confirmed update")

        tampered = self.work / "share-tampered"
        shutil.copytree(self.work / "share", tampered)
        (tampered / "releases" / "0.3.0" / f"linux-{os.uname().machine}" / NAME).write_bytes(b"x")
        checks.run([self.tessera, "package", "verify", str(tampered), "--key",
                    f"ed25519:{self.update_key}"], expect=1)

    def package(self, out: Path, *extra: str) -> str:
        command = [self.tessera, "package", "--project", str(self.project), "--out", str(out),
                   "--build", str(self.build), *extra]
        if self.args.launcher:
            command += ["--launcher", self.args.launcher]
        if self.args.appimage_runtime:
            command += ["--appimage-runtime", str(Path(self.args.appimage_runtime).resolve())]
        return capture.run(command)

    def run_app(self, command: list[str], env: dict[str, str] | None = None) -> None:
        """Runs a packaged app from an unrelated directory and compares its frame."""
        shot = self.work / "shot.png"
        shot.unlink(missing_ok=True)
        elsewhere = self.work / "elsewhere"
        elsewhere.mkdir(exist_ok=True)
        output = checks.run([*command, "--capture", str(shot)], cwd=elsewhere, env=env)
        if not shot.exists():
            if "skipped" in output and self.args.allow_skip:
                self.skip("render", "no Vulkan device")
                return
            checks.fail("the packaged app wrote no capture")
        width, height, actual = capture.decode_png(shot.read_bytes())
        gwidth, gheight, golden = capture.decode_png(capture.GOLDEN.read_bytes())
        if (width, height) != (gwidth, gheight):
            checks.fail(f"capture size {width}x{height} != golden {gwidth}x{gheight}")
        if capture.mismatch(actual, golden) > capture.MAX_MISMATCH:
            checks.fail(f"the packaged app renders differently; see {shot}")

    def reproducible(self) -> None:
        again = self.work / "dist-again"
        self.package(again)
        first = (self.dist / "SHA256SUMS").read_text()
        second = (again / "SHA256SUMS").read_text()
        if first != second:
            checks.fail(f"two packagings differ:\n{first}\n{second}")
        checks.run(["sha256sum", "-c", "SHA256SUMS"], cwd=self.dist)

    def data_dirs(self, home: Path) -> dict[str, Path]:
        paths = {e["kind"]: home / BASES[e["kind"]] / e["path"] for e in PACKAGE_TABLE["data"]}
        for path in paths.values():
            path.mkdir(parents=True, exist_ok=True)
            (path / "file").write_text("data\n")
        return paths

    def tarball(self, stem: str) -> None:
        unpacked = checks.unpack(self.dist / f"{stem}.tar.gz", self.work / "tar")
        source = unpacked / stem
        home = self.work / "home with space"
        home.mkdir()
        env = checks.user_env(home)
        checks.run([str(source / "install.sh")], env=env)
        installed = home / ".local" / "opt" / APP_ID
        link = home / ".local" / "bin" / NAME
        desktop = home / ".local" / "share" / "applications" / f"{APP_ID}.desktop"
        for path in (installed / "slots" / "a" / NAME, installed / "current", link, desktop):
            if not path.exists():
                checks.fail(f"install did not write {path}")
        text = desktop.read_text()
        if f'Exec="{installed / NAME}" %U' not in text or "x-scheme-handler/settings-app" not in text:
            checks.fail(f"desktop entry is wrong:\n{text}")
        validator = shutil.which("desktop-file-validate")
        if validator:
            checks.run([validator, str(desktop)])
        else:
            self.skip("desktop-file-validate", "not installed")
        self.run_app([str(link)], env)
        checks.slots(installed, NAME, self.run_app, env)
        checks.run([str(source / "install.sh")], env=env)  # reinstall over itself

        self.updates(installed, link, env)
        checks.run([str(source / "install.sh")], env=env)  # a reinstall wins over updater state
        if (installed / "state.json").exists() or (installed / "current").read_text() != "a\n":
            checks.fail("reinstall kept the updater's state")
        self.run_app([str(link)], env)

        data = self.data_dirs(home)
        checks.updater_files(installed)
        checks.run([str(installed / "uninstall.sh"), "--keep-data"], env=env)
        if data["cache"].exists():
            checks.fail("uninstall left the cache")
        if not (data["settings"] / "file").exists() or not (data["documents"] / "file").exists():
            checks.fail("uninstall removed user data without --purge")
        if installed.exists() or link.is_symlink() or desktop.exists():
            checks.fail("uninstall left program files")
        checks.only_data_left(home, [data["settings"], data["documents"]])

        checks.run([str(source / "install.sh")], env=env)
        self.data_dirs(home)
        checks.run([str(installed / "uninstall.sh"), "--purge"], env=env)
        checks.only_data_left(home, [])
        self.per_machine(source)

    def per_machine(self, source: Path) -> None:
        prefix = self.work / "system"
        prefix.mkdir()
        env = dict(os.environ, TESSERA_SYSTEM_PREFIX=str(prefix))
        checks.run([str(source / "install.sh"), "--system"], env=env)
        installed = prefix / "opt" / APP_ID
        self.run_app([str(prefix / "usr" / "local" / "bin" / NAME)])
        checks.run([str(installed / "uninstall.sh")], env=env)
        if installed.exists():
            checks.fail("per-machine uninstall left the install")

    def portable(self, stem: str) -> None:
        unpacked = checks.unpack(self.dist / f"{stem}-portable.tar.gz", self.work / "portable")
        self.run_app([str(unpacked / NAME / NAME)])

    def appimage(self, stem: str) -> None:
        image = self.dist / f"{stem}.AppImage"
        if not image.exists():
            self.skip("appimage", "no runtime or mksquashfs")
            return
        env = dict(os.environ, APPIMAGE_EXTRACT_AND_RUN="1")
        self.run_app([str(image)], env)

    def flatpak(self, stem: str) -> None:
        unpacked = checks.unpack(self.dist / f"{stem}-flatpak.tar.gz", self.work / "flatpak")
        source = unpacked / f"{stem}-flatpak"
        checks.flatpak_sources(source, APP_ID, NAME)
        self.run_app([str(source / "files" / "root" / NAME)])
        if not (self.dist / f"{stem}.flatpak").exists():
            self.skip("flatpak", "flatpak-builder is not installed; only the manifest is checked")

    def windows(self) -> None:
        fake = self.work / "fake-pe"
        fake.mkdir()
        for name in (f"{NAME}.exe", "tessera_launcher.exe"):
            (fake / name).write_bytes(b"MZ" + name.encode() * 4096)
        out = self.work / "dist-windows"
        capture.run([self.tessera, "package", "--project", str(self.project), "--out", str(out),
                     "--platform", "windows", "--exe", str(fake / f"{NAME}.exe"),
                     "--launcher", str(fake / "tessera_launcher.exe")])
        stem = f"{NAME}-0.1.0-windows-x86_64"
        checks.portable_zip(out / f"{stem}-portable.zip", NAME)
        checks.msix(out / f"{stem}.msix", NAME)
        for suffix in ("", "-machine"):
            if not (out / f"{stem}{suffix}-wix.zip").exists():
                checks.fail("no WiX source archive")
            msi = out / f"{stem}{suffix}.msi"
            if msi.exists():
                checks.msi(msi, NAME, per_machine=bool(suffix))
            else:
                self.skip("msi", "neither wixl nor candle/light is installed")

    def rejects(self) -> None:
        """Input that must be refused before anything is written."""
        config = self.project / "tessera.json"
        original = config.read_text()
        for bad in ({"data": [{"kind": "cache", "path": "../.."}]}, {"protocols": ["a b"]},
                    {"unknown": 1}):
            checks.add_package_table(config, bad)
            checks.run([self.tessera, "package", "--project", str(self.project), "--build",
                        str(self.build), "--out", str(self.work / "bad")], expect=1)
            config.write_text(original)


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("--tessera", required=True, help="the tessera CLI binary")
    parser.add_argument("--work", required=True, help="scratch directory (removed first)")
    parser.add_argument("--launcher", help="tessera_launcher (default: the tool finds it)")
    parser.add_argument("--appimage-runtime", help="AppImage type 2 runtime")
    parser.add_argument("--require", default="", help="formats that must not be skipped")
    parser.add_argument("--allow-skip", action="store_true", help="no Vulkan device is not fatal")
    parser.add_argument("--jobs", default="4")
    parser.add_argument("--cmake-arg", action="append", default=[],
                        help="extra configure argument for the scaffold (repeatable)")
    parser.add_argument("--update-tool", help="tessera-update (default: beside the CLI's build)")
    args = parser.parse_args()
    if not args.update_tool:
        build = Path(args.tessera).resolve().parents[2]
        args.update_tool = str(build / "tools" / "update" / "tessera-update")
    lane = Lane(args)
    shutil.rmtree(lane.work, ignore_errors=True)
    lane.work.mkdir(parents=True)

    lane.scaffold_and_build()
    lane.package(lane.dist)
    stem = f"{NAME}-0.1.0-linux-{os.uname().machine}"
    lane.reproducible()
    lane.tarball(stem)
    lane.portable(stem)
    lane.appimage(stem)
    lane.flatpak(stem)
    lane.windows()
    lane.rejects()
    print("package_e2e: ok" + (f" (skipped: {', '.join(lane.skipped)})" if lane.skipped else ""))
    return 0


if __name__ == "__main__":
    sys.exit(main())
