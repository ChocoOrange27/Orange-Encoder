# SPDX-License-Identifier: GPL-3.0-only
"""Archive the exact Windows release commit, optionally including verified upstream sources."""
import argparse
import hashlib
from pathlib import Path
import shutil
import subprocess
import tempfile
import zipfile

from package import BUNDLE, ROOT, VERSION, check_tracked_inputs, components


def sha256(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def upstream_archives(sources, ffmpeg):
    archives = {}
    for row in components():
        name = row["source_url"].rsplit("/", 1)[-1]
        path = (ffmpeg if row["component"] == "ffmpeg" else sources) / name
        expected = row["source_sha256"]
        if archives.setdefault(path, expected) != expected:
            raise ValueError(f"Conflicting SHA-256 values for {path}")
    for path, expected in archives.items():
        if sha256(path) != expected:
            raise ValueError(f"Source SHA-256 mismatch: {path}")
    return sorted(archives)


def archive(output, revision, upstream):
    output = output.absolute()
    if output.exists():
        raise FileExistsError(output)
    output.parent.mkdir(parents=True, exist_ok=True)
    prefix = f"Orange-Encoder-{VERSION}/"
    with tempfile.TemporaryDirectory(dir=output.parent) as scratch:
        tmp = Path(scratch) / output.name
        subprocess.run(["git", "archive", "--format=zip", f"--prefix={prefix}",
                        f"--output={tmp}", revision], cwd=ROOT, check=True)
        with zipfile.ZipFile(tmp, "a") as z:
            stamp = z.infolist()[0].date_time
            z.writestr(zipfile.ZipInfo(prefix + "REVISION.txt", stamp), revision + "\n")
            for path in upstream:
                # Cache download dates and filesystem permissions vary between builders.
                entry = zipfile.ZipInfo(prefix + "upstream/" + path.name, stamp)
                with path.open("rb") as src, z.open(entry, "w") as dest:
                    shutil.copyfileobj(src, dest, 1024 * 1024)
        with zipfile.ZipFile(tmp) as z:
            corrupt = z.testzip()
            if corrupt:
                raise RuntimeError(f"Corrupt ZIP entry: {corrupt}")
        tmp.rename(output)
    print(output, output.stat().st_size, "SHA256", sha256(output))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--upstream", action="store_true", help="Include the source archives listed in docs/sources.tsv")
    parser.add_argument("--sources", type=Path, default=ROOT / ".tools/sources", help="MSYS2 source directory")
    parser.add_argument("--ffmpeg", type=Path, default=ROOT / ".tools/mingw-w64-ffmpeg", help="FFmpeg source directory")
    parser.add_argument("--out", type=Path)
    args = parser.parse_args()
    if subprocess.check_output(["git", "status", "--porcelain"], cwd=ROOT):
        parser.error("Commit the release changes before archiving HEAD")
    check_tracked_inputs()
    revision = subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=ROOT, text=True).strip()
    upstream = upstream_archives(args.sources, args.ffmpeg) if args.upstream else []
    suffix = "-sources-with-dependencies.zip" if args.upstream else "-sources.zip"
    archive(args.out or ROOT / "dist" / (BUNDLE + suffix), revision, upstream)


if __name__ == "__main__":
    main()
