#!/usr/bin/env python3
"""Create metadata for a locally generated, data-only DQB2 language cache.

This authoring tool never copies the game archives, modifies the game,
or activates a package. It does not certify that translations are valid.
"""
import argparse
import hashlib
import json
import os
from pathlib import Path
import re
import stat


def plain(path: Path, directory=False):
    s = path.lstat()
    if getattr(s, "st_file_attributes", 0) & getattr(stat, "FILE_ATTRIBUTE_REPARSE_POINT", 0x400):
        raise ValueError(f"Reparse point refused: {path.name}")
    if directory and not stat.S_ISDIR(s.st_mode):
        raise ValueError("Expected a directory")
    if not directory and (not stat.S_ISREG(s.st_mode) or s.st_nlink != 1):
        raise ValueError(f"Expected a single-link regular file: {path.name}")
    return s


def token(value, limit, minimum=1):
    if not minimum <= len(value) <= limit or not re.fullmatch(r"[a-z][a-z0-9]*(?:-[a-z0-9]+)*", value):
        raise ValueError(f"Invalid token: {value!r}")
    return value


def pair(path, limit):
    before = plain(path)
    if not 0 < before.st_size <= limit:
        raise ValueError(f"Invalid size: {path.name}")
    digest = hashlib.sha256()
    with path.open("rb") as stream:
        for chunk in iter(lambda: stream.read(1024 * 1024), b""):
            digest.update(chunk)
    after = plain(path)
    if (before.st_size, before.st_mtime_ns, before.st_ino) != (after.st_size, after.st_mtime_ns, after.st_ino):
        raise ValueError(f"File changed during hashing: {path.name}")
    return {"size": before.st_size, "sha256": digest.hexdigest()}


def unique(pairs):
    obj = dict(pairs)
    if len(pairs) != len(obj):
        raise ValueError("Duplicate descriptor key")
    return obj


def room_labels(path):
    if plain(path).st_size > 32768:
        raise ValueError("Oversized descriptor")
    obj = json.loads(path.read_text(encoding="utf-8-sig"), object_pairs_hook=unique)
    groups = {"sizes": {"tiny", "small", "large", "enormous"},
              "ambience": {"cute", "cool", "natural", "flamboyant", "cheeky"}}

    def exact(value, keys):
        if not isinstance(value, dict) or set(value) != keys:
            raise ValueError("Missing or unexpected room label key")

    keys = {"encoding", *groups}
    if isinstance(obj, dict) and "field_gender" in obj:
        keys.add("field_gender")
        if obj["field_gender"] not in ("M", "F", "N"):
            raise ValueError("Invalid generic Field gender")
    exact(obj, keys)
    if obj["encoding"] != "eu-carrier-v1":
        raise ValueError("Unsupported room label encoding")
    for group, keys in groups.items():
        exact(obj[group], keys)
        for key, forms in obj[group].items():
            exact(forms, {"M", "F", "N"})
            for slot, text in forms.items():
                if (not isinstance(text, str) or not 2 <= len(text) <= 17
                        or len(text.encode("utf-8")) > 31 or text.startswith(" ")
                        or not text.endswith(" ") or "  " in text
                        or not re.fullmatch(r"[ A-Za-zÀ-ÖØ-öø-ÿŒœ℃☆♥♫○]+", text)):
                    raise ValueError(f"Invalid room label {group}.{key}.{slot}")
    return obj


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("directory", type=Path)
    parser.add_argument("--name", required=True)
    parser.add_argument("--locale", required=True)
    parser.add_argument("--version", required=True)
    parser.add_argument("--room-labels", type=Path, help="Validated EU carrier descriptor for schema 2")
    parser.add_argument("--battle-banner", action="store_true", help="Add the fixed local battle_banner.bgra file to a schema 3 pack")
    args = parser.parse_args()
    try:
        directory = args.directory.absolute()
        plain(directory, True)
        pack_id = token(directory.name, 64)
        locale = token(args.locale, 16, 2)
        for value, limit in [(args.name, 128), (args.version, 32)]:
            if not value or len(value.encode("utf-8")) > limit or any(ord(c) < 32 or ord(c) == 127 for c in value):
                raise ValueError("Invalid package name or version")
        manifest = {
            "schema": 1, "type": "language", "id": pack_id,
            "name": args.name, "locale": locale, "version": args.version,
            "profile": "steam-eu-1-7-3d", "restart_required": True,
            "idx": pair(directory / "LINKDATA_PATCH.IDX", 64 * 1024 * 1024),
            "bin": pair(directory / "LINKDATA_PATCH.BIN", 4 * 1024 * 1024 * 1024),
        }
        if args.room_labels:
            manifest.update(schema=2, room_labels=room_labels(args.room_labels))
        if args.battle_banner:
            if not args.room_labels:
                raise ValueError("Schema 3 requires --room-labels")
            banner = pair(directory / "battle_banner.bgra", 22369620)
            if banner["size"] != 22369620:
                raise ValueError("Battle banner must have exactly 22369620 bytes")
            manifest.update(schema=3, battle_banner=banner)
        # Exclusive creation: an existing manifest is never overwritten.
        with (directory / "manifest.json").open("x", encoding="utf-8", newline="\n") as f:
            json.dump(manifest, f, ensure_ascii=False, indent=2)
            f.write("\n")
            f.flush()
            os.fsync(f.fileno())
        print("Created manifest.json only; activation remains an explicit player choice.")
    except (OSError, ValueError, RecursionError) as exc:
        parser.exit(1, f"Refused: {exc}\n")


if __name__ == "__main__":
    main()
