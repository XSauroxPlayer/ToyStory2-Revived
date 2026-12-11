"""Builds the game folder from the two original discs, reading the ISO images directly (no mounting, no installer).

    python tools/build.py [--en EN.iso|EN.zip] [--it IT.iso|IT.zip] [--out game]

A .zip holding the image (as the discs are often kept) is unpacked to scratch/ first with 7-Zip.
Layout written:
    game/toy2_en.exe, game/toy2_it.exe   the original executables, unchanged
    game/data/common/                    files identical on both discs
    game/data/en/, game/data/it/         files that differ or exist on one disc only
Inside each: the installed folder (Setup/Toy2/HD/data on the disc) and, under cd/, the files the game reads from the
CD (Setup/Toy2/CD: music, films, validate.tta). The port's ddraw.dll resolves every game file through
data/<language> first, then data/common.
"""
import argparse
import hashlib
import shutil
import struct
import subprocess
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
ZIP_EN = "Disney-Pixar-Toy-Story-2-Buzz-Lightyear-to-the-Rescue_Win_EN_ISO-Version.zip"
ZIP_IT = "Disney-Pixar-Toy-Story-2-Buzz-Lightyear-to-the-Rescue_Win_IT_ISO.zip"
SECTOR = 2048
HD_DIR = "setup/toy2/hd/data/"
CD_DIR = "setup/toy2/cd/"
EXE = "setup/toy2/hd/toy2.exe"
# Leftovers of the developers' tools and of the PlayStation version: never loaded by the game. toy200.sav, only on the
# English disc, is a developer's saved game.
SKIP_SUFFIXES = {".exe", ".bak", ".btm", ".67", ".93", ".cnf"}
SKIP_NAMES = {"toy200.sav"}


class Iso:
    """Minimal ISO 9660 reader with Joliet names when present."""

    def __init__(self, path):
        self.f = open(path, "rb")
        root = None
        for lba in range(16, 64):
            vd = self.read(lba, SECTOR)
            if vd[0] == 255:
                break
            if vd[1:6] != b"CD001":
                raise ValueError(f"{path}: not an ISO 9660 image")
            if vd[0] == 1 and root is None:
                root, self.joliet = vd[156:190], False
            elif vd[0] == 2 and vd[88:91] in (b"%/@", b"%/C", b"%/E"):
                root, self.joliet = vd[156:190], True
        if root is None:
            raise ValueError(f"{path}: no volume descriptor")
        self.files = {}
        self._walk(struct.unpack_from("<I", root, 2)[0], struct.unpack_from("<I", root, 10)[0], "")

    def read(self, lba, size):
        self.f.seek(lba * SECTOR)
        return self.f.read(size)

    def _walk(self, lba, size, prefix):
        data = self.read(lba, size)
        pos = 0
        while pos < len(data):
            n = data[pos]
            if n == 0:  # records do not cross sectors: skip to the next one
                pos = (pos // SECTOR + 1) * SECTOR
                continue
            rec = data[pos:pos + n]
            pos += n
            extent, length, flags, name_len = struct.unpack_from("<I", rec, 2)[0], struct.unpack_from("<I", rec, 10)[0], rec[25], rec[32]
            raw = rec[33:33 + name_len]
            if raw in (b"\0", b"\1"):
                continue
            name = raw.decode("utf-16-be") if self.joliet else raw.decode("ascii")
            name = name.split(";")[0].rstrip(".")
            if flags & 2:
                self._walk(extent, length, prefix + name + "/")
            else:
                self.files[(prefix + name).lower()] = (prefix + name, extent, length)

    def data(self, key):
        _, lba, length = self.files[key]
        return self.read(lba, length)


def open_disc(path, lang):
    """An ISO image, or the zip that holds one (unpacked once to scratch/<lang>/)."""
    if path.suffix.lower() != ".zip":
        return Iso(path)
    out = ROOT / "scratch" / f"iso_{lang}"
    isos = list(out.glob("*.iso")) if out.exists() else []
    if not isos:
        seven = shutil.which("7z") or r"C:\Program Files\7-Zip\7z.exe"
        subprocess.run([seven, "x", str(path), f"-o{out}", "-y", "*.iso"], check=True, stdout=subprocess.DEVNULL)
        isos = list(out.glob("*.iso"))
    if len(isos) != 1:
        raise SystemExit(f"{path}: expected one .iso inside")
    return Iso(isos[0])


def game_files(iso):
    """lower-case path in the game's data folder -> ISO key"""
    out = {}
    for key in iso.files:
        name = Path(key).name
        if Path(key).suffix in SKIP_SUFFIXES or name in SKIP_NAMES:
            continue
        if key.startswith(HD_DIR):
            out[key[len(HD_DIR):]] = key
        elif key.startswith(CD_DIR):
            out["cd/" + key[len(CD_DIR):]] = key
    return out


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    if not path.exists() or path.stat().st_size != len(data) or path.read_bytes() != data:
        path.write_bytes(data)


def default(name, lang):
    for p in (ROOT / "iso" / lang / "ToyStory2.iso", ROOT / name):
        if p.exists():
            return p
    return ROOT / name


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--en", type=Path, default=default(ZIP_EN, "en"))
    ap.add_argument("--it", type=Path, default=default(ZIP_IT, "it"))
    ap.add_argument("--out", type=Path, default=ROOT / "game")
    args = ap.parse_args()

    discs = {"en": open_disc(args.en, "en"), "it": open_disc(args.it, "it")}
    files = {lang: game_files(iso) for lang, iso in discs.items()}
    out = args.out
    for lang, iso in discs.items():
        write(out / f"toy2_{lang}.exe", iso.data(EXE))

    counts = {"common": 0, "en": 0, "it": 0}
    for rel in sorted(set(files["en"]) | set(files["it"])):
        blobs = {lang: discs[lang].data(files[lang][rel]) for lang in discs if rel in files[lang]}
        if len(blobs) == 2 and blobs["en"] == blobs["it"]:
            write(out / "data" / "common" / rel, blobs["en"])
            counts["common"] += 1
        else:
            for lang, blob in blobs.items():
                write(out / "data" / lang / rel, blob)
                counts[lang] += 1
    print(f"{out}: {counts['common']} common files, {counts['en']} English, {counts['it']} Italian")
    for lang in discs:
        print(f"toy2_{lang}.exe md5 {hashlib.md5((out / f'toy2_{lang}.exe').read_bytes()).hexdigest()}")


if __name__ == "__main__":
    sys.exit(main())
