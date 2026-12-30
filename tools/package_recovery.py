#!/usr/bin/env python3
"""Package only the standalone recovery executable and documentation."""
from pathlib import Path
import hashlib, re, stat, struct, subprocess, zipfile
ROOT = Path(__file__).resolve().parent.parent
if subprocess.check_output(["git","status","--porcelain"],cwd=ROOT).strip():
    raise SystemExit("Commit the audited working tree before packaging.")
version = re.search(r'DQB2ManagerVersion\[\]="([^"]+)"',(ROOT/"src/manager_version.h").read_text())[1]
files = {
    "DQB2-Save-Recovery.exe":"out/DQB2-Save-Recovery.exe",
    "START-HERE.md":"docs/SAVE-RECOVERY.md",
    "LICENSE.txt":"LICENSE.txt",
    "THIRD_PARTY_LICENSES.txt":"THIRD_PARTY_LICENSES.txt",
}
payload = {}
for name, relative in files.items():
    p=ROOT/relative
    if not p.resolve().is_relative_to(ROOT): raise ValueError("Path escaped checkout")
    for entry in (p,*p.parents):
        if entry==ROOT: break
        s=entry.lstat()
        if entry.is_symlink() or getattr(s,"st_file_attributes",0)&0x400: raise ValueError("Linked file")
    s=p.stat()
    if not stat.S_ISREG(s.st_mode) or s.st_nlink!=1 or not 0<s.st_size<64*1024*1024: raise ValueError("Invalid source size/type")
    data=p.read_bytes()
    for encoding in ("utf-8", "utf-16le"):
        if str(ROOT).encode(encoding).lower() in data.lower():
            raise ValueError("Local checkout path found in release file")
    if name.endswith(".exe"):
        if data[:2]!=b"MZ" or len(data)<64: raise ValueError("Invalid EXE")
        pe=struct.unpack_from("<I",data,0x3c)[0]
        if data[pe:pe+4]!=b"PE\0\0" or struct.unpack_from("<H",data,pe+4)[0]!=0x8664: raise ValueError("Expected x64 EXE")
    payload[name]=data
dest=ROOT/"out"/("recovery-candidate-"+version);dest.mkdir(exist_ok=False)
target=dest/f"DQB2-Save-Recovery-{version}.zip"
with zipfile.ZipFile(target,"x",compression=zipfile.ZIP_DEFLATED,compresslevel=9) as z:
    for name,data in sorted(payload.items()):
        info=zipfile.ZipInfo(name,(1980,1,1,0,0,0));info.compress_type=zipfile.ZIP_DEFLATED;info.external_attr=0o644<<16
        z.writestr(info,data)
with zipfile.ZipFile(target) as z:
    if z.testzip() or set(z.namelist())!=set(payload) or any(z.read(n)!=data for n,data in payload.items()):raise ValueError("Archive mismatch")
digest=hashlib.sha256(target.read_bytes()).hexdigest()
(dest/"SHA256SUMS.txt").write_text(f"{digest}  {target.name}\n",encoding="ascii")
print(f"Verified {target.name}, {len(payload)} allowlisted files; local candidate only.")
