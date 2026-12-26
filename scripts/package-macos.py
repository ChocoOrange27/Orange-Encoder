# SPDX-License-Identifier: GPL-3.0-only
"""Deploy the Apple Silicon app, verify its dependencies and create a drag-install DMG."""
import argparse
import hashlib
import json
from pathlib import Path
import plistlib
import re
import shutil
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
NAME = "Orange Encoder"


def run(*args):
    subprocess.run(args, check=True)


def output(*args):
    return subprocess.check_output(args, text=True).strip()


def copy(source, target):
    target.parent.mkdir(parents=True, exist_ok=True)
    shutil.copyfile(source, target)
    shutil.copymode(source, target)


def licenses(engine, dest):
    copy(ROOT / "LICENSE", dest / "LICENSE")
    for name in ("THIRD_PARTY.md", "sources-macos.tsv"):
        copy(ROOT / "docs" / name, dest / name)
    for name in ("ffmpeg", "x264", "x265", "libvpx", "svt-av1", "opus", "dav1d"):
        for pattern in ("COPYING*", "LICENSE*", "PATENTS*"):
            for path in (engine / name).glob(pattern):
                copy(path, dest / name / path.name)
        if not (dest / name).is_dir():
            raise RuntimeError(f"No licenses found for {name}")
    qt = engine / "qtbase"
    shutil.copytree(qt / "LICENSES", dest / "qtbase/LICENSES")
    for attribution in (qt / "src").rglob("qt_attribution.json"):
        items = json.loads(attribution.read_text(encoding="utf8"), strict=False)
        for item in items if isinstance(items, list) else [items]:
            if item.get("QDocModule") not in ("qtcore", "qtgui", "qtwidgets", "qtdbus", "qtnetwork", "qtplatformintegration"):
                continue
            files = [attribution]
            for key in ("LicenseFile", "LicenseFiles", "CopyrightFile"):
                names = item.get(key, [])
                for name in [names] if isinstance(names, str) else names:
                    files.append(attribution.parent / name)
            for path in files:
                copy(path, dest / "qtbase" / path.relative_to(qt))


def prepare_binary(path, frameworks, minimum):
    archs = output("lipo", "-archs", path).split()
    if archs != ["arm64"]:
        run("lipo", path, "-thin", "arm64", "-output", path)
    commands = output("otool", "-l", path)
    required = re.search(r"\bminos ([\d.]+)", commands)
    if not required or tuple(map(int, required[1].split("."))) > minimum:
        raise RuntimeError(f"Check minimum OS version of {path}")
    for rpath in re.findall(r"cmd LC_RPATH\s+cmdsize \d+\s+path (.*?) \(offset", commands):
        if not rpath.startswith(("@executable_path/", "@loader_path/")):
            run("install_name_tool", "-delete_rpath", rpath, path)
    for entry in output("otool", "-L", path).splitlines()[1:]:
        lib = entry.strip().split(" (compatibility version")[0]
        if lib.startswith(("/usr/lib/", "/System/Library/")):
            continue
        if not lib.startswith("@rpath/") or not (frameworks / lib[7:]).is_file():
            raise RuntimeError(f"Unbundled dependency of {path}: {lib}")


def deploy(build, qt, engine, app, identity):
    shutil.copytree(build / app.name, app, symlinks=True)
    contents = app / "Contents"
    info = plistlib.loads((contents / "Info.plist").read_bytes())
    minimum = tuple(map(int, info["LSMinimumSystemVersion"].split(".")))
    run(qt / "bin/macdeployqt", app, "-no-plugins", "-no-codesign")
    resources = contents / "Resources"
    (resources / "qt.conf").write_text("[Paths]\nPrefix = .\nPlugins = PlugIns\n", encoding="ascii")
    plugins = contents / "PlugIns"
    for name in ("platforms/libqcocoa", "platforms/libqoffscreen", "imageformats/libqico",
                 "imageformats/libqjpeg", "styles/libqmacstyle", "tls/libqsecuretransportbackend"):
        lib = name + ".dylib"
        copy(qt / "plugins" / lib, plugins / lib)
    helpers = contents / "Helpers/engine"
    for name in ("ffmpeg", "ffprobe"):
        copy(engine / "install/bin" / name, helpers / name)
    if "yuv420p10le" not in output(helpers / "ffmpeg", "-hide_banner", "-h", "encoder=libx265"):
        raise RuntimeError("The bundled x265 must support 10-bit HEVC")
    licenses(engine, resources / "licenses")

    def sign(path):
        options = [] if identity == "-" else ["--options", "runtime", "--timestamp"]
        run("codesign", "--force", "--sign", identity, *options, path)

    frameworks = contents / "Frameworks"
    for framework in sorted(frameworks.glob("*.framework")):
        prepare_binary((framework / framework.stem).resolve(), frameworks, minimum)
        sign(framework)
    for binary in [*sorted(plugins.rglob("*.dylib")), helpers / "ffmpeg", helpers / "ffprobe"]:
        prepare_binary(binary, frameworks, minimum)
        sign(binary)
    prepare_binary(contents / "MacOS" / info["CFBundleExecutable"], frameworks, minimum)
    sign(app)
    run("codesign", "--verify", "--deep", "--strict", "--verbose=2", app)
    for binary in helpers.iterdir():
        run("codesign", "--verify", "--strict", binary)
        version = output(binary, "-version")
        if "--disable-network" not in version or "--enable-nonfree" in version:
            raise RuntimeError(f"Unexpected engine build: {binary}")
    return info["CFBundleShortVersionString"]


def make_dmg(app, build, version):
    import dmgbuild
    image = app.parent / f"Orange-Encoder-{version}-macos-arm64.dmg"
    if image.exists():
        raise FileExistsError(image)
    dmgbuild.build_dmg(str(image), NAME, settings={
        "format": "UDZO", "compression_level": 9,
        "files": [str(app)], "symlinks": {"Applications": "/Applications"},
        "background": str(build / "artwork/install.png"),
        "window_rect": ((160, 160), (540, 308)),
        "icon_locations": {app.name: (133, 128), "Applications": (407, 128)},
        "icon_size": 108, "text_size": 13,
    })
    verify_dmg(image, app)


def verify_dmg(image, app):
    run("hdiutil", "verify", image)
    # Verify a real installation. Finder metadata added after signing can break
    # strict validation while the original staging directory still passes.
    with tempfile.TemporaryDirectory(prefix="orange-install-") as tmp:
        installed = Path(tmp) / app.name
        # Let Disk Arbitration choose a mount point. A TMPDIR on an external
        # drive may allow writes but disallow mounting another volume there.
        attached = subprocess.check_output(["hdiutil", "attach", "-readonly", "-nobrowse", "-plist", image])
        entities = plistlib.loads(attached)["system-entities"]
        device = next(item["dev-entry"] for item in entities if "dev-entry" in item)
        try:
            mount = next(Path(item["mount-point"]) for item in entities if "mount-point" in item)
            if (mount / "Applications").readlink() != Path("/Applications"):
                raise RuntimeError("Invalid Applications link in disk image")
            run("ditto", mount / app.name, installed)
        finally:
            run("hdiutil", "detach", device)
        run("codesign", "--verify", "--deep", "--strict", installed)
    digest = hashlib.sha256(image.read_bytes()).hexdigest()
    (image.parent / "SHA256SUMS.txt").write_text(f"{digest}  {image.name}\n", encoding="ascii")
    print(image, image.stat().st_size, "SHA256", digest)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--qt-root", type=Path, required=True, help="Qt macos directory")
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    parser.add_argument("--engine", type=Path, default=ROOT / ".work/engine", help="Engine build root")
    parser.add_argument("--out", type=Path, default=ROOT / "dist")
    parser.add_argument("--identity", default="-", help="Code signing identity (default: ad hoc)")
    parser.add_argument("--no-dmg", action="store_true")
    args = parser.parse_args()
    app = args.out.resolve() / f"{NAME}.app"
    build = args.build.resolve()
    version = deploy(build, args.qt_root.resolve(), args.engine.resolve(), app, args.identity)
    print("Deployed", app, flush=True)
    if not args.no_dmg:
        make_dmg(app, build, version)


if __name__ == "__main__":
    main()
