# SPDX-License-Identifier: GPL-3.0-only
"""Fetch MiSans 4.009 for the Windows build. Review Xiaomi's license at
https://hyperos.mi.com/font/zh/download/ before running this script.
"""
import argparse
import hashlib
from pathlib import Path
import shutil
import tempfile
from urllib.parse import quote
from urllib.request import urlopen
import zipfile

CACHE = Path(__file__).resolve().parents[1] / ".tools/misans"
BASE = "https://hyperos.mi.com/font-download/"
LICENSE = "MiSans字体知识产权许可协议.pdf"
ARCHIVE = "MiSans.zip"
FONTS = {
    "MiSans-Regular.ttf": "9c120f0a849bc0aa5048daae2a3c0f6eecd828b5b33fce682a9622833f5feea6",
    "MiSans-Medium.ttf": "b03e98374e971594b0b7a9706d0704241f76e1b88556cdda79c5039ef8a638d1",
    "MiSans-Demibold.ttf": "209bc982dda59dc05f6dda1c6145b91dea8fd24a28f903fe7f009313b06dc8e3",
}
SHA256 = {
    LICENSE: "4a93a27cd2bd81b3b5ecfd0a853144a876fa26938a93a68443c67d74172fcb86",
    ARCHIVE: "b6aa1fc827035922612df8edf36e5609bca1c5441e25cd57572204569b7b81d9",
    **FONTS,
}


def verified(path):
    if not path.is_file():
        return False
    with path.open("rb") as stream:
        return hashlib.file_digest(stream, "sha256").hexdigest() == SHA256[path.name]


def save(name, source):
    with tempfile.TemporaryDirectory(dir=CACHE) as scratch:
        tmp = Path(scratch) / name
        with tmp.open("wb") as out:
            shutil.copyfileobj(source, out, 1024 * 1024)
        if not verified(tmp):
            raise ValueError(f"SHA-256 mismatch for {name}")
        tmp.replace(CACHE / name)


def download(name):
    if not verified(CACHE / name):
        url = BASE + quote(name)
        print("Downloading", url, flush=True)
        with urlopen(url, timeout=120) as response:
            save(name, response)


def main():
    argparse.ArgumentParser(description=__doc__).parse_args()
    CACHE.mkdir(parents=True, exist_ok=True)
    download(LICENSE)
    missing = [name for name in FONTS if not verified(CACHE / name)]
    if missing:
        download(ARCHIVE)
        with zipfile.ZipFile(CACHE / ARCHIVE) as archive:
            for name in missing:
                with archive.open("MiSans/ttf/" + name) as font:
                    save(name, font)
    print("Verified MiSans fonts and license in", CACHE)


if __name__ == "__main__":
    main()
