#!/usr/bin/env python3
"""Create a source-only collaborator preview from a clean, audited HEAD.
No .git history, local build caches, private logs, native game data or binaries.
"""
import argparse
import hashlib
import pathlib
import subprocess
import sys
import zipfile
from audit_release import ROOT, git

def main():
    ap=argparse.ArgumentParser(description=__doc__)
    ap.add_argument("--output", type=pathlib.Path, help="ZIP destination (must not exist)")
    ns=ap.parse_args()
    if git("status","--porcelain").strip():
        raise SystemExit("Refused: commit or review all working-tree changes first.")
    subprocess.run([sys.executable,"-B",str(ROOT/"tools/audit_release.py")],check=True)
    revision=git("rev-parse","--short=12","HEAD").decode().strip()
    output=(ns.output or ROOT/"out"/f"DQB2-Mod-Manager-source-preview-{revision}.zip").resolve()
    if output.exists():
        raise SystemExit("Refused: output already exists.")
    output.parent.mkdir(parents=True,exist_ok=True)
    paths={p for p in git("ls-tree","-r","--name-only","-z","HEAD").decode("utf-8").split("\0") if p}
    prefix="DQB2-Mod-Manager/"
    # Archive exactly the tracked source tree, not the filesystem or .git.
    subprocess.run(["git","-C",str(ROOT),"archive","--format=zip","--prefix="+prefix,"-o",str(output),"HEAD"],check=True)
    with zipfile.ZipFile(output) as z:
        files={x.filename for x in z.infolist() if not x.is_dir()}
        if files!={prefix+p for p in paths} or z.testzip() is not None:
            raise SystemExit("Archive verification failed; do not distribute.")
    digest=hashlib.sha256(output.read_bytes()).hexdigest()
    print(f"Verified: {len(paths)} tracked source files, {output.stat().st_size} bytes")
    print(f"SHA-256: {digest}")
    print(f"Source preview: {output}")
if __name__=="__main__":
    main()
