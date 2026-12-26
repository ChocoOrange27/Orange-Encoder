# SPDX-License-Identifier: GPL-3.0-only
"""Build a per-user Windows setup from a clean portable distribution."""
import argparse
from pathlib import Path
import os
import subprocess
import tempfile

from package import BUNDLE, ROOT, VERSION


def build_installer(compiler, folder, output):
    if os.name != "nt":
        raise RuntimeError("Use a Windows NSIS build with the amd64-unicode target")
    for required in ["OrangeEncoder.exe", "Qt6Network.dll", "plugins/tls/qschannelbackend.dll",
                     "engine/ffmpeg.exe", "engine/ffprobe.exe",
                     "LICENSE", "licenses/sources.tsv", "plugins/platforms/qwindows.dll"]:
        if not (folder / required).is_file():
            raise FileNotFoundError(folder / required)
    if output.exists():
        raise FileExistsError(output)
    check, install, remove, dirs = [], [], [], set()
    size = 0
    for src in sorted(folder.rglob("*")):
        if not src.is_file():
            continue
        relative = src.relative_to(folder)
        if "$" in str(relative) or src.resolve() != src or relative.name.startswith("Uninstall "):
            raise ValueError(f"Unexpected installer input: {src}")
        size += src.stat().st_size
        dirs.update(relative.parents)
        sub = "\\" + str(relative.parent) if relative.parent.parts else ""
        install.append(f'SetOutPath "$INSTDIR{sub}"')
        install.append(f'File "{src}"')
        if relative != Path("OrangeEncoder.exe"):
            check.extend([f'Push "{relative}"', 'Call WaitForExit'])
            remove.append(f'Delete "$INSTDIR\\{relative}"')
    for directory in sorted(dirs, key=lambda p: (-len(p.parts), str(p))):
        if directory.parts:
            remove.append(f'RMDir "$INSTDIR\\{directory}"')
    output.parent.mkdir(exist_ok=True, parents=True)
    with tempfile.TemporaryDirectory(dir=output.parent) as scratch:
        for name, lines in (("check", check), ("install", install), ("uninstall", remove)):
            (Path(scratch) / (name + ".nsh")).write_text("\n".join(lines) + "\n", encoding="utf-8-sig")
        subprocess.run([compiler, "/V2", "/INPUTCHARSET", "UTF8", f"/DVERSION={VERSION}",
                        f"/DDEST={output}", f"/DICON={ROOT / 'assets/orange.ico'}",
                        f"/DMANIFEST={scratch}", f"/DKIB={(size + 1023) // 1024}",
                        ROOT / "scripts/installer.nsi"], check=True)
    print(output, output.stat().st_size, "bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--makensis", type=Path, required=True)
    parser.add_argument("--portable", type=Path, default=ROOT / "dist" / BUNDLE)
    parser.add_argument("--out", type=Path, default=ROOT / "dist" / (BUNDLE + "-setup.exe"))
    args = parser.parse_args()
    build_installer(args.makensis.resolve(), args.portable.resolve(), args.out.resolve())
