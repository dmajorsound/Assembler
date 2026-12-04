#!/usr/bin/env python3
"""Checks the vendors' download links in manifest.json (and in Assembler's built-in list) the way Assembler uses them.

Run by .github/workflows/links.yml on a Mac and a PC. For every pasted link of this system it reports:
  - whether the link gives a file (not a web page), and what Assembler can notice an update by (ETag, Last-Modified, size)
  - what kind of file arrives (pkg, dmg, zip, exe, msi) and whether that is the type set in the admin page
  - Mac: what Assembler would install from a .dmg or .zip (the first .pkg, else the first .app)
  - Windows: which setup maker built the .exe (Inno Setup, NSIS ...) and the silent switch that fits it
Each result is printed as a GitHub annotation. Exit code 1 when a link is broken or its type is wrong.
    python3 tools/check_links.py manifest.json resources/manifest_builtin.json
"""
import json, os, re, subprocess, sys, tempfile, urllib.request, zipfile

MAC = sys.platform == "darwin"
OS = "mac" if MAC else "win"
UA = {"User-Agent": "Assembler/1.0 (HTL Spengergasse) link check"}


def kind_of(path):
    with open(path, "rb") as f:
        head = f.read(8)
        f.seek(0, 2)
        size = f.tell()
        f.seek(max(0, size - 512))
        tail = f.read(512)
    if head.startswith(b"xar!"):
        return "pkg"
    if head.startswith(b"PK"):
        return "zip"
    if head.startswith(b"MZ"):
        return "exe"
    if head.startswith(b"\xd0\xcf\x11\xe0"):
        return "msi"
    if tail.startswith(b"koly"):
        return "dmg"
    return "unknown"


def setup_maker(path):
    data = open(path, "rb").read()
    if b"Inno Setup" in data:
        return "Inno Setup", "/VERYSILENT /SUPPRESSMSGBOXES /NORESTART"
    if b"Nullsoft" in data or b"NSIS" in data:
        return "NSIS", "/S"
    if b"InstallShield" in data:
        return "InstallShield", "/s /v/qn"
    if b"WiX Toolset" in data or b"Windows Installer XML" in data:
        return "WiX bundle", "/quiet /norestart"
    if b"Squirrel" in data:
        return "Squirrel", "--silent"
    return "unknown", ""


def mac_contents(path, kind):
    """what Assembler's install script would pick: the first .pkg (not an uninstaller), else the first .app"""
    tmp = tempfile.mkdtemp()
    try:
        if kind == "dmg":
            r = subprocess.run(["bash", "-c", f"yes | hdiutil attach -nobrowse -noautoopen -noverify -quiet -mountpoint '{tmp}' '{path}'"],
                               capture_output=True, text=True)
            if r.returncode != 0:
                return "can't be mounted: " + r.stderr.strip()[:200]
        else:
            subprocess.run(["ditto", "-x", "-k", path, tmp], check=True)
        found = subprocess.run(["bash", "-c", f"cd '{tmp}' && find . -maxdepth 3 \\( -name '*.pkg' -o -name '*.app' -prune \\) | head -20"],
                               capture_output=True, text=True).stdout.split()
        return ", ".join(found) or "no .pkg or .app inside"
    finally:
        if kind == "dmg":
            subprocess.run(["hdiutil", "detach", "-force", "-quiet", tmp])


def main():
    items = {}
    for p in sys.argv[1:]:
        if os.path.exists(p):
            for it in json.load(open(p, encoding="utf-8"))["items"]:
                src = it.get("source") or {}
                if src.get("type") == "url" and src.get(OS):
                    items[it["id"]] = it
    bad = 0
    for id, it in items.items():
        url = it["source"][OS]
        want = (it.get("install") or {}).get("macType" if MAC else "winType", "")
        note = []
        try:
            head = urllib.request.urlopen(urllib.request.Request(url, method="HEAD", headers=UA), timeout=30)
            h = head.headers
            stamp = [k for k in ("ETag", "Last-Modified", "Content-Length") if h.get(k)]
            note.append("update check: " + (", ".join(stamp) or "nothing (use a version number)"))
            if (h.get("Content-Type") or "").startswith("text/html"):
                raise RuntimeError("the link opens a web page, not a file")
            path = os.path.join(tempfile.mkdtemp(), "download")
            with urllib.request.urlopen(urllib.request.Request(url, headers=UA), timeout=300) as r, open(path, "wb") as f:
                final = r.geturl()
                while True:
                    b = r.read(1 << 20)
                    if not b:
                        break
                    f.write(b)
            kind = kind_of(path)
            note.append(f"{os.path.getsize(path) // 1024} KB, {kind}")
            if final != url:
                note.append("ends at " + final[:120])
            if kind != want:
                note.append(f"set in admin: {want} - should be {kind}")
                bad += 1
            if MAC and kind in ("dmg", "zip"):
                note.append("inside: " + mac_contents(path, kind))
            if not MAC and kind == "exe":
                maker, args = setup_maker(path)
                note.append(f"setup: {maker}" + (f", silent: {args}" if args else ""))
                have = (it.get("install") or {}).get("winArgs", "")
                if args and have != args:
                    note.append(f"switches in admin: '{have}'")
            level = "notice" if kind == want else "error"
        except Exception as e:
            note.append(str(e))
            level = "error"
            bad += 1
        print(f"::{level} title={it['name']} ({OS})::" + " | ".join(note))
    print(f"{len(items)} link(s) checked, {bad} problem(s)")
    sys.exit(1 if bad else 0)


if __name__ == "__main__":
    main()
