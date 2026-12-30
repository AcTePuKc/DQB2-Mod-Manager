#!/usr/bin/env python3
"""Offline release hygiene check. Reports paths/categories, never secret values.
Scans committed history plus current tracked contents; does not read game files.
This is not a malware detector or a guarantee of binary/plugin safety.
"""
import argparse
import pathlib
import re
import subprocess
import sys

ROOT = pathlib.Path(__file__).resolve().parents[1]
BAD_PATH = re.compile(
    r"(?i)(?:^|/)(?:[.]work|build|out|mods|saves?|logs?|[.]env(?:[.][^/]*)?)(?:/|$)"
    r"|[.](?:bin|idx|dll|exe|zip|rar|7z|log|bak|sqlite|pdb|dmp|mdmp|gt1g)$"
    r"|(?:^|/)(?:mod_config[.]json|catalog[.](?:json|lock)|[^/]+_state[.]json)$"
)
PATTERNS = {
    "private absolute path": re.compile(r"(?i)(?:[A-Z]:[/\\]+(?:Users|WebStuff|MyGame|SteamLibrary)[/\\]+|/home/[^/]+/)"),
    "possible credential": re.compile(r"(?i)(?:ghp_[a-z0-9]{30,}|github_pat_[a-z0-9_]{30,}|sk-[a-z0-9_-]{24,}|AKIA[0-9A-Z]{16}|-----BEGIN (?:RSA |OPENSSH |EC )?PRIVATE KEY-----)"),
    "email outside vendored attribution": re.compile(r"[A-Za-z0-9._%+-]+@[A-Za-z0-9.-]+[.][A-Za-z]{2,}"),
}
def git(*args):
    return subprocess.check_output(["git", "-C", str(ROOT), *args])
def path_check(path):
    # src/mods is the source implementation, not a runtime mods directory.
    normalized = path.replace("\\", "/")
    if normalized.startswith("src/mods/"):
        normalized = "src/implementation/" + normalized[len("src/mods/"):]
    if BAD_PATH.search(normalized):
        return [("forbidden path", path, 0)]
    return []
def inspect(path, data):
    findings = path_check(path)
    if b"\x00" in data:
        return findings + [("binary content", path, 0)]
    try:
        text = data.decode("utf-8-sig")
    except UnicodeError:
        return findings + [("non-UTF8 content (review)", path, 0)]
    # This script contains example patterns, not actual matched data.
    if path == "tools/audit_release.py":
        return findings
    for number, line in enumerate(text.splitlines(), 1):
        for kind, pattern in PATTERNS.items():
            if kind.startswith("email") and path.startswith("vendor/"):
                continue
            if pattern.search(line):
                findings.append((kind, path, number))
    return findings
def main():
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--history", action="store_true", help="also scan every unique historical file blob and author metadata")
    options=parser.parse_args()
    paths=[p for p in git("ls-files","-z").decode("utf-8").split("\0") if p]
    issues=set()
    for path in paths:
        local=ROOT/path
        if local.is_symlink() or not local.is_file():
            issues.add(("not a regular tracked file",path,0))
            continue
        issues.update(inspect(path,local.read_bytes()))
    history_count=0
    if options.history:
        seen=set()
        historical_paths = {p.strip() for p in git("log", "--all", "--format=", "--name-only", "-z").decode("utf-8", "replace").split("\0") if p.strip()}
        for path in historical_paths:
            issues.update(path_check(path))
        issues.update(inspect("Git commit messages", git("log", "--all", "--format=%B")))
        # Every distinct historical blob/path pair; never print blob contents.
        objects=git("rev-list","--objects","--all").decode("utf-8","replace").splitlines()
        for line in objects:
            if " " not in line:
                continue
            oid,path=line.split(" ",1)
            if (oid,path) in seen:
                continue
            seen.add((oid,path))
            if git("cat-file","-t",oid).strip()!=b"blob":
                continue
            history_count+=1
            issues.update(inspect(path,git("cat-file","blob",oid)))
        metadata=git("log","--all","--format=%ae%x00%ce").decode("utf-8","replace")
        non_noreply={v for row in metadata.splitlines() for v in row.split("\x00") if v and "noreply" not in v.lower()}
        if non_noreply:
            issues.add(("non-noreply author/committer email (review)", "Git history", 0))
    for category,path,line in sorted(issues):
        print(f"{category}: {path}" + (f":{line}" if line else ""))
    print(f"Checked {len(paths)} tracked files, {history_count} historical blobs; {len(issues)} findings.")
    return 1 if issues else 0
if __name__ == "__main__":
    sys.exit(main())
