# SPDX-License-Identifier: GPL-3.0-only
"""Assemble a Windows UCRT64 portable build. Only traverse our own runtime roots."""
import argparse
import csv
import hashlib
from pathlib import Path
import os
import re
import shutil
import subprocess
import zipfile

ROOT = Path(__file__).resolve().parents[1]
VERSION = re.search(r"project\(OrangeEncoder VERSION ([\d.]+)", (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")).group(1)
BUNDLE = f"Orange-Encoder-{VERSION}-windows-x64"


def components():
    with (ROOT / "docs/sources.tsv").open(encoding="utf-8", newline="") as f:
        return list(csv.DictReader(f, delimiter="\t"))


def check_tracked_inputs():
    # git archive would otherwise include even a force-added, ignored key.
    ignored = subprocess.check_output(
        ["git", "ls-files", "--cached", "--ignored", "--exclude-per-directory=.gitignore"], cwd=ROOT)
    if ignored:
        raise RuntimeError("Refusing to package tracked files excluded by .gitignore:\n"
                           + ignored.decode("utf-8", errors="replace"))


def copy_materials(out):
    # Do not pick up personal files or build logs in docs/ or third_party/.
    if (ROOT / ".git").exists():
        check_tracked_inputs()
        names = subprocess.check_output(
            ["git", "ls-files", "-z", "--", "docs", "third_party"], cwd=ROOT).decode("utf-8")
        files = [ROOT / name for name in names.split("\0") if name]
    else:
        # Source ZIPs have no Git index.
        files = [p for p in (ROOT / "docs").glob("*") if p.suffix in {".md", ".png", ".tsv"}]
        files.extend(p for p in (ROOT / "third_party").glob("*/*")
                     if p.name.startswith(("COPYING", "LICENSE", "PATENTS")))
    for src in files:
        if src.resolve() != src or not src.is_file():
            raise ValueError(f"Unexpected package input: {src}")
        top, *parts = src.relative_to(ROOT).parts
        dest = out / ("licenses" if top == "third_party" else "docs") / Path(*parts)
        dest.parent.mkdir(exist_ok=True, parents=True)
        shutil.copy2(src, dest)


def deploy(prefix, engine, build, out):
    out.mkdir(parents=True, exist_ok=False)
    runtime = prefix / "bin"
    dependencies = {f.name.lower(): f for f in runtime.glob("*.dll")}
    system = Path(os.environ["SystemRoot"]) / "System32"

    def copy(src, folder):
        folder.mkdir(exist_ok=True, parents=True)
        dst = folder / src.name
        shutil.copy2(src, dst)
        return dst

    def collect(seeds, folder):
        # ffmpeg.exe and the GUI run in separate processes with different DLL search roots.
        pending = list(seeds)
        known = {p.name.lower() for p in seeds}
        while pending:
            file = pending.pop()
            # MinGW binutils can reject non-ASCII directory names in argv.
            data = subprocess.check_output([runtime / "objdump.exe", "-p", file.name], cwd=file.parent)
            if b"pei-x86-64" not in data:
                raise RuntimeError(f"Expected an x64 Windows executable or DLL: {file}")
            for entry in re.findall(rb"DLL Name:\s*(\S+)", data):
                name = entry.decode("ascii").lower()
                if name in known:
                    continue
                known.add(name)
                if name in dependencies:
                    pending.append(copy(dependencies[name], folder))
                elif not (name.startswith(("api-ms-", "ext-ms-")) or (system / name).is_file()):
                    raise RuntimeError(f"{file.name} imports unavailable {name}")

    app = copy(build / "OrangeEncoder.exe", out)
    subprocess.run([runtime / "strip.exe", "-s", app.name], check=True, cwd=out)
    plugins = prefix / "share/qt6/plugins"
    gui = [app]
    # Qt loads its TLS provider at runtime, outside the import table.
    for subpath in ("platforms/qwindows.dll", "imageformats/qico.dll", "tls/qschannelbackend.dll"):
        gui.append(copy(plugins / subpath, out / "plugins" / Path(subpath).parent))
    # Use the Windows GDI font database. DirectWrite enumeration is memory-heavy
    # on workstations with large installed font collections.
    (out / "qt.conf").write_text(
        "[Paths]\nPrefix=.\nPlugins=plugins\n[Platforms]\nWindowsArguments=fontengine=gdi\n",
        encoding="ascii")
    collect(gui, out)
    if not (out / "Qt6Network.dll").is_file():
        raise RuntimeError("The deployed updater is missing Qt6Network.dll")
    tools = out / "engine"
    binaries = [copy(engine / filename, tools) for filename in ("ffmpeg.exe", "ffprobe.exe")]
    for lib in ("avcodec", "avdevice", "avformat", "avfilter", "avutil", "swresample", "swscale"):
        [file] = engine.glob(f"{lib}-*.dll")
        binaries.append(copy(file, tools))
    collect(binaries, tools)

    runtime_env = dict(os.environ, PATH=str(system))
    for exe in binaries[:2]:
        subprocess.run([exe, "-version"], check=True, env=runtime_env, cwd=tools, stdout=subprocess.DEVNULL)
    # Check the compiled-in encoders even on hosts without the corresponding GPU.
    listing = subprocess.check_output([binaries[0], "-hide_banner", "-encoders"], env=runtime_env, cwd=tools)
    available = {name.decode("ascii") for name in re.findall(rb"^\s*V\S{5}\s+([\w-]+)", listing, re.M)}
    required = {"libx264", "libx265", "libsvtav1", "libvpx-vp9", "prores_ks", "png"}
    required.update(f"{codec}_{gpu}" for codec in ("h264", "hevc", "av1") for gpu in ("nvenc", "qsv", "amf"))
    if required - available:
        raise RuntimeError(f"Missing FFmpeg encoders: {sorted(required - available)}")

    copy(ROOT / "LICENSE", out)
    copy(ROOT / "README.md", out)
    copy_materials(out)
    licenses = out / "licenses"
    font_license = ROOT / ".tools/misans/MiSans字体知识产权许可协议.pdf"
    if font_license.is_file():
        copy(font_license, licenses / "MiSans")
    copy(ROOT / "docs/THIRD_PARTY.md", licenses)
    copy(ROOT / "docs/sources.tsv", licenses)
    for row in components():
        name = row["component"]
        dest = licenses / ("x264" if name == "libx264" else name)
        if not dest.is_dir():  # Some notices are supplied in third_party.
            shutil.copytree(prefix / "share/licenses" / name, dest)
        if not any(p.is_file() for p in dest.rglob("*")):
            raise RuntimeError(f"Missing license files for {name}")
    print(f"{out}  {sum(f.stat().st_size for f in out.rglob('*') if f.is_file()):,} bytes")


def archive(folder):
    dest = folder.with_name(folder.name + ".zip")
    with zipfile.ZipFile(dest, "x", compression=zipfile.ZIP_DEFLATED, compresslevel=9) as z:
        for path in sorted(folder.rglob("*")):
            if path.is_file():
                z.write(path, path.relative_to(folder.parent))
    print(dest, dest.stat().st_size, "SHA256", hashlib.sha256(dest.read_bytes()).hexdigest())


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qt-root", type=Path, default=Path("C:/msys64/ucrt64"))
    parser.add_argument("--engine", required=True, type=Path, help="FFmpeg installation bin directory")
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    parser.add_argument("--out", type=Path, default=ROOT / "dist" / BUNDLE)
    parser.add_argument("--no-zip", action="store_true")
    args = parser.parse_args()
    deploy(args.qt_root.resolve(), args.engine.resolve(), args.build.resolve(), args.out.resolve())
    if not args.no_zip:
        archive(args.out.resolve())


if __name__ == "__main__":
    main()
