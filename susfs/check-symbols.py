#!/usr/bin/env python3
"""Gate statik SUSFS: setiap simbol yang dideklarasikan `extern` oleh patch
harus punya definisi di salah satu dari:

  * tree kernel itu sendiri (fs/susfs.c dll),
  * source KazeSU (--ksu),
  * compat layer (extension/susfs_kz_compat.c).

Supaya cepat di tree kernel penuh (~70 ribu file), pencarian kandidat dilakukan
dengan SATU pemanggilan grep untuk semua simbol, lalu hanya baris hasil grep
yang diklasifikasikan sebagai definisi. Versi sebelumnya membaca ulang seluruh
tree untuk setiap simbol (O(simbol x tree)) dan menggantung di CI.

  python3 susfs/check-symbols.py --kernel DIR --ksu DIR [--patch P]
"""
import argparse
import re
import shutil
import subprocess
import sys
from pathlib import Path

SKIP_DIRS = {".git", "Documentation", "tools", "scripts", "samples"}

NOT_A_SYMBOL = {
    "__attribute__", "__read_mostly", "__maybe_unused", "__cold", "__hot",
    "__init", "__exit", "__user", "__iomem", "__rcu", "__percpu",
    "noinline", "inline", "extern", "const", "volatile", "struct", "union",
    "enum", "void", "int", "bool", "long", "char", "unsigned", "signed",
}

EXTERN_RE = re.compile(r"\bextern\b[^;{}]*?([A-Za-z_]\w*)\s*(\(|;)", re.S)
ATTR_RE = re.compile(
    r"__attribute__\s*\(\([^)]*\)\)|"
    r"\b(?:__maybe_unused|__read_mostly|__cold|__hot|__init|__exit|__user|"
    r"__iomem|__rcu|__percpu|__must_check|noinline|inline|extern)\b"
)


def sources(root: Path):
    for p in root.rglob("*"):
        if p.suffix in (".c", ".h") and not any(x in SKIP_DIRS for x in p.parts):
            yield p


def externs_from_patch(patch: Path):
    """Hanya extern yang DITAMBAHKAN patch SUSFS (baris '+')."""
    found = {}
    cur = ""
    for raw in patch.read_text(errors="ignore").splitlines():
        if raw.startswith("+++ b/"):
            cur = raw[6:]
            continue
        if not raw.startswith("+") or raw.startswith("+++"):
            continue
        for m in EXTERN_RE.finditer(raw[1:]):
            if m.group(1) not in NOT_A_SYMBOL:
                found.setdefault(m.group(1), cur)
    return found


def externs_from_tree(files):
    found = {}
    for f in files:
        for m in EXTERN_RE.finditer(f.read_text(errors="ignore")):
            if m.group(1) not in NOT_A_SYMBOL:
                found.setdefault(m.group(1), str(f))
    return found


def is_definition_line(name: str, line: str) -> bool:
    if not line or line[0] in " \t":
        return False                      # definisi file-scope mulai di kolom 0
    stripped = line.lstrip()
    if stripped.startswith(("extern", "return", "#", "/*", "*", "//", "}")):
        return False
    if re.search(r"DEFINE_\w+\s*\(\s*" + re.escape(name) + r"\s*\)", line):
        return True
    cleaned = ATTR_RE.sub("", line).strip()
    if cleaned.startswith("static "):
        return False          # definisi static tidak memenuhi extern (link error)
    return bool(re.match(r"[\w \t\*]*\b" + re.escape(name) + r"\s*(?:\(|=|;)",
                         cleaned))


def resolve(names, roots):
    """Satu grep untuk semua nama, lalu klasifikasi baris hasilnya."""
    if not shutil.which("grep") or not names:
        return set()
    pattern = "|".join(sorted({re.escape(n) for n in names}))
    resolved = set()
    for root in roots:
        cmd = ["grep", "-rnwE", "--include=*.c", "--include=*.h", pattern, str(root)]
        proc = subprocess.run(cmd, capture_output=True, text=True, errors="ignore")
        for raw in proc.stdout.splitlines():
            # path bisa mengandung ':' (drive Windows), jadi ambil dari kanan
            m = re.match(r"^(.+):(\d+):(.*)$", raw)
            if not m:
                continue
            text = m.group(3)
            for name in names:
                if name in resolved:
                    continue
                if re.search(r"\b" + re.escape(name) + r"\b", text) and \
                        is_definition_line(name, text):
                    resolved.add(name)
    return resolved


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--kernel", required=True)
    ap.add_argument("--ksu", required=True)
    ap.add_argument("--patch", help="patch SUSFS; bila diberi, hanya extern dari patch yang dicek")
    args = ap.parse_args()

    kroot = Path(args.kernel)
    sroot = Path(args.ksu)
    # KazeSU bisa terpasang sebagai KSU_DIR/kernel atau langsung di KSU_DIR.
    if (sroot / "kernel" / "Kbuild").is_file():
        sroot = sroot / "kernel"
    compat = sroot / "extension/susfs_kz_compat.c"

    decl = (externs_from_patch(Path(args.patch)) if args.patch
            else externs_from_tree(list(sources(kroot))))
    names = sorted(decl)
    print(f"extern dicek          : {len(names)}")

    resolved = resolve(names, [kroot, sroot])
    missing = [(n, decl[n]) for n in names if n not in resolved]

    print(f"tanpa definisi        : {len(missing)}")
    for name, where in missing:
        print(f"  MISSING {name:<46} (dideklarasikan di {where})")

    if not compat.exists():
        print(f"  peringatan: compat layer tidak ditemukan di {compat}")
    return 1 if missing else 0


if __name__ == "__main__":
    sys.exit(main())
