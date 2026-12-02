#!/usr/bin/env python3
"""Package a React Native webOS app as an .ipk, without ares-package.

    mkipk.py --app-dir STAGE --out DIR

STAGE holds appinfo.json, the `main` executable, index.hbc and assets. An optional
STAGE/services/<service id>/ (services.json + its executable) is packaged as a native service:
usr/palm/services/<service id>/, listed in packageinfo.json; appinstalld generates its LS2 role. The ipk is written
reproducibly (fixed mtimes/owners, sorted entries) and with BARE `ar` member names: GNU `ar`
appends '/' to short names, which LG's appinstalld rejects ("Failed to extract package").
Layout: usr/palm/applications/<id>/... plus usr/palm/packages/<id>/packageinfo.json, which the
installer reads to learn which apps a package owns.
"""
import argparse, gzip, io, json, os, tarfile
from pathlib import Path

EPOCH = 1262304000

def tar_gz(entries):
    """entries: list of (arcname, bytes|None for dir, mode)"""
    raw = io.BytesIO()
    with tarfile.open(fileobj=raw, mode="w", format=tarfile.GNU_FORMAT) as tf:
        for name, data, mode in sorted(entries, key=lambda e: e[0]):
            ti = tarfile.TarInfo("./" + name if name else ".")
            ti.mtime, ti.uid, ti.gid, ti.uname, ti.gname, ti.mode = EPOCH, 0, 0, "root", "root", mode
            if data is None:
                ti.type = tarfile.DIRTYPE
                tf.addfile(ti)
            else:
                ti.size = len(data)
                tf.addfile(ti, io.BytesIO(data))
    out = io.BytesIO()
    with gzip.GzipFile(fileobj=out, mode="wb", mtime=0, compresslevel=9) as gz:
        gz.write(raw.getvalue())
    return out.getvalue()

def ar(members):
    out = bytearray(b"!<arch>\n")
    for name, data in members:
        hdr = f"{name:<16}{0:<12}{0:<6}{0:<6}{'100644':<8}{len(data):<10}`\n".encode()
        assert len(hdr) == 60
        out += hdr + data
        if len(data) % 2:
            out += b"\n"
    return bytes(out)

def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--app-dir", required=True)
    ap.add_argument("--out", required=True)
    a = ap.parse_args()
    stage = Path(a.app_dir)
    info = json.loads((stage / "appinfo.json").read_text())
    app_id, version = info["id"], info["version"]
    base = f"usr/palm/applications/{app_id}"
    entries, dirs, size = [], set(), 0
    def add_dirs(path):
        parts = path.split("/")
        for i in range(1, len(parts)):
            dirs.add("/".join(parts[:i]))
    services = []
    sdir = stage / "services"
    if sdir.is_dir():
        for svc in sorted(p for p in sdir.iterdir() if p.is_dir()):
            services.append(svc.name)
            meta = json.loads((svc / "services.json").read_text())
            for f in sorted(svc.rglob("*")):
                if f.is_file():
                    rel = f"usr/palm/services/{svc.name}/{f.relative_to(svc).as_posix()}"
                    data = f.read_bytes()
                    exe = f.name == meta.get("executable") or os.access(f, os.X_OK)
                    entries.append((rel, data, 0o755 if exe else 0o644))
                    add_dirs(rel)
                    size += len(data)
    for f in sorted(stage.rglob("*")):
        if f.is_file() and not f.relative_to(stage).as_posix().startswith("services/"):
            rel = f"{base}/{f.relative_to(stage).as_posix()}"
            data = f.read_bytes()
            exe = os.access(f, os.X_OK) or f.name == info["main"]
            entries.append((rel, data, 0o755 if exe else 0o644))
            add_dirs(rel)
            size += len(data)
    pkg = {"app": app_id, "id": app_id, "loc_name": info.get("title", app_id),
           "package_format_version": 2, "vendor": info.get("vendor", ""), "version": version}
    if services:
        pkg["services"] = services
    pkginfo = json.dumps(pkg, indent=4).encode()
    entries.append((f"usr/palm/packages/{app_id}/packageinfo.json", pkginfo, 0o644))
    add_dirs(f"usr/palm/packages/{app_id}/packageinfo.json")
    entries += [(d, None, 0o755) for d in dirs]
    control = (f"Package: {app_id}\nVersion: {version}\nSection: misc\nPriority: optional\n"
               f"Architecture: arm\nInstalled-Size: {(size + 1023) // 1024}\n"
               f"Maintainer: {info.get('vendor', 'unknown')}\nDescription: {info.get('title', app_id)}\n"
               f"webOS-Package-Format-Version: 2\nwebOS-Packager-Version: react-native-webos mkipk\n").encode()
    ipk = ar([("debian-binary", b"2.0\n"),
              ("control.tar.gz", tar_gz([("control", control, 0o644)])),
              ("data.tar.gz", tar_gz(entries))])
    Path(a.out).mkdir(parents=True, exist_ok=True)
    dest = Path(a.out) / f"{app_id}_{version}_arm.ipk"
    dest.write_bytes(ipk)
    print(dest)

if __name__ == "__main__":
    main()
