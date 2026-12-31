#!/usr/bin/env python3
"""Create separate, allowlisted ZIPs from a tested native build.

This is a developer-only step. It never reads the installed game directory,
runs a mod, publishes files or bundles native game archives.
"""
from pathlib import Path
import argparse
import hashlib
import json
import re
import stat
import struct
import subprocess
import zipfile

ROOT = Path(__file__).resolve().parent.parent
COMMON = {
    "START-HERE.md": "docs/BETA-INSTALL.md",
    "LICENSE.txt": "LICENSE.txt",
    "THIRD_PARTY_LICENSES.txt": "THIRD_PARTY_LICENSES.txt",
}
BUNDLES = {
    "DQB2-Mod-Manager": {"dinput8.dll": "out/dinput8.dll"},
    "World-Clock": {
        "mods/WorldClock/manifest.json": "out/packages/WorldClock/manifest.json",
        "mods/WorldClock/world_clock.dll": "out/packages/WorldClock/world_clock.dll",
    },
    "Villager-Life-Sim": {
        "mods/VillagerLifeSim/manifest.json": "out/packages/VillagerLifeSim/manifest.json",
        "mods/VillagerLifeSim/villager_life_sim.dll": "out/packages/VillagerLifeSim/villager_life_sim.dll",
    },
    "Villager-Quests": {
        "mods/VillagerQuests/manifest.json": "out/packages/VillagerQuests/manifest.json",
        "mods/VillagerQuests/villager_quests.dll": "out/packages/VillagerQuests/villager_quests.dll",
    },
    "Bulgarian-Mod-UI": {
        "mods/locales/mod_manager.bg.json": "packages/ManagerLocales/mod_manager.bg.json",
        "mods/WorldClock/locales/time_and_clock.bg.json": "packages/WorldClock/locales/time_and_clock.bg.json",
        "mods/VillagerLifeSim/locales/villager_life_sim.bg.json": "packages/VillagerLifeSim/locales/villager_life_sim.bg.json",
        "mods/VillagerQuests/locales/villager_quests.bg.json": "packages/VillagerQuests/locales/villager_quests.bg.json",
    },
}


def sha(data):
    return hashlib.sha256(data).hexdigest()


def read(rel):
    p = ROOT / rel
    if not p.resolve().is_relative_to(ROOT):
        raise ValueError("Source escapes checkout")
    for entry in (p, *p.parents):
        if entry == ROOT:
            break
        s = entry.lstat()
        if entry.is_symlink() or getattr(s, "st_file_attributes", 0) & 0x400:
            raise ValueError("Reparse point in artifact path")
    s = p.lstat()
    if not stat.S_ISREG(s.st_mode) or s.st_nlink != 1 or not 0 < s.st_size < 64 * 1024 * 1024:
        raise ValueError("Unexpected artifact file")
    data = p.read_bytes()
    for encoding in ("utf-8", "utf-16le"):
        if str(ROOT).encode(encoding).lower() in data.lower():
            raise ValueError("Local checkout path found in release file")
    if p.suffix.lower() == ".dll":
        if data[:2] != b"MZ" or len(data) < 64:
            raise ValueError("Invalid PE")
        pe = struct.unpack_from("<I", data, 0x3c)[0]
        if data[pe:pe + 4] != b"PE\0\0" or struct.unpack_from("<H", data, pe + 4)[0] != 0x8664:
            raise ValueError("Expected x64 PE")
    elif p.suffix.lower() == ".json":
        obj = json.loads(data)
        if not isinstance(obj, dict):
            raise ValueError("Invalid JSON catalog/manifest")
        if p.name == "manifest.json":
            expected = BUNDLES[
                {"WorldClock": "World-Clock", "VillagerLifeSim": "Villager-Life-Sim",
                 "VillagerQuests": "Villager-Quests"}[p.parent.name]
            ]
            if f"mods/{p.parent.name}/{obj['entrypoint']}" not in expected:
                raise ValueError("Manifest entry point is not in the package")
    return data


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--version", default="0.1.0-beta.6")
    args = ap.parse_args()
    if not re.fullmatch(r"[0-9]+\.[0-9]+\.[0-9]+-beta\.[0-9]+", args.version):
        ap.error("Expected a beta version like 0.1.0-beta.1")
    expected = re.search(r'DQB2ManagerVersion\[\]="([^"]+)"', (ROOT / "src/manager_version.h").read_text(encoding="utf-8"))
    if not expected or args.version != expected[1]:
        ap.error("Archive version must match the manager version header; rebuild before packaging")
    if subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT).strip():
        ap.error("Working tree must be committed and clean")
    dest = ROOT / "out" / ("release-candidate-" + args.version)
    dest.mkdir(exist_ok=False)
    report = {}
    for name, items in BUNDLES.items():
        payloads = {path: read(source) for path, source in (items | COMMON).items()}
        target = dest / f"{name}-{args.version}.zip"
        with zipfile.ZipFile(target, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as z:
            for path, data in sorted(payloads.items()):
                rec = zipfile.ZipInfo(path, (1980, 1, 1, 0, 0, 0))
                rec.compress_type = zipfile.ZIP_DEFLATED
                rec.external_attr = 0o644 << 16
                z.writestr(rec, data)
        with zipfile.ZipFile(target) as z:
            if z.testzip() or set(z.namelist()) != set(payloads) or len(z.namelist()) != len(payloads):
                raise ValueError("Archive inventory mismatch")
            if any(z.read(path) != data for path, data in payloads.items()):
                raise ValueError("Archive content mismatch")
        report[target.name] = {
            "sha256": sha(target.read_bytes()), "size": target.stat().st_size,
            "files": {p: sha(b) for p, b in sorted(payloads.items())},
        }
        print(f"Verified {target.name}: {len(payloads)} files")
    (dest / "SHA256SUMS.txt").write_text(
        "".join(f"{v['sha256']}  {k}\n" for k, v in report.items()), encoding="ascii"
    )
    (dest / "inventory.json").write_text(json.dumps(report, indent=2) + "\n", encoding="utf-8")
    print("Created local release candidate only; no publishing.")


if __name__ == "__main__":
    main()
