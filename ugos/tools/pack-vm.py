# SPDX-License-Identifier: GPL-3.0-only
"""Run ugcli or a local smoke test in a disposable, offline Debian 12 VM.

Optional Windows build helper. The VM uses a prepared project-local QEMU
installation, a Debian kernel and an initramfs. No guest access to host disks.
For ordinary Linux builds run ugcli directly from the staged project.
"""
from __future__ import annotations

import argparse
import hashlib
import json
from pathlib import Path
import re
import shutil
import subprocess
import tarfile
import tempfile


ROOT = Path(__file__).resolve().parents[2]
TOOLS = ROOT / ".tools/ugos/pack"
WORK = ROOT / ".work/ugos/pack"


def stage(source: Path, output: tarfile.TarFile, prefix: str) -> None:
    if not source.is_dir():
        raise ValueError(f"Missing directory: {source}")
    for item in sorted(source.rglob("*")):
        relative = item.relative_to(source)
        if relative.parts[0] in ("build_dir", ".git", ".tools", ".work"):
            continue
        if item.is_symlink() or not item.resolve().is_relative_to(source.resolve()):
            raise ValueError(f"Unexpected link in staging tree: {item}")
        entry = output.gettarinfo(str(item), f"{prefix}/{relative.as_posix()}")
        entry.uid = entry.gid = 0
        entry.uname = entry.gname = "root"
        if entry.isdir():
            entry.mode = 0o755
            output.addfile(entry)
        elif entry.isfile():
            with item.open("rb") as stream:
                executable = (item.parent.name == "bin" or item.suffix == ".sh"
                              or (stream.read(4) == b"\x7fELF" and ".so" not in item.name))
                stream.seek(0)
                entry.mode = 0o755 if executable else 0o644
                output.addfile(entry, stream)
        else:
            raise ValueError(f"Unexpected file type in staging tree: {item}")


def run_vm(args, work: Path) -> None:
    disk = work / "exchange.raw"
    job = work / "job.sh"
    if args.test:
        script = args.test.read_text(encoding="utf-8-sig")
    else:
        script = f"""
ugcli check
GODEBUG=tlskyber=0 ./rootfs_amd64/bin/orange-encoder --help
ugcli pack --arch amd64 --product-series nasync --build {args.build}
stat -c '%a %n' build_dir/rootfs/bin/* build_dir/rootfs/icon.png build_dir/rootfs/.check-app
for program in orange-encoder ffmpeg ffprobe; do
    test "$(stat -c '%a' build_dir/rootfs/bin/$program)" = 755
done
test "$(stat -c '%a' build_dir/rootfs/.check-app)" = 600
test "$(stat -c '%a' build_dir/rootfs/icon.png)" = 644
cd build_dir/pkgs/upk
sha256sum *.upk *.product.json
tar -cf /dev/nvme0n1 *.upk *.product.json
"""
    job.write_text("set -eo pipefail\ncd /project\n" + script,
                   encoding="utf-8", newline="\n")
    with tarfile.open(disk, "w", format=tarfile.GNU_FORMAT) as archive:
        stage(args.project, archive, "project")
        if args.extra:
            stage(args.extra, archive, "extra")
        archive.add(job, "job.sh")
    with disk.open("r+b") as stream:
        stream.truncate(disk.stat().st_size + 16 * 1024**2)

    runtime = args.ucrt64.resolve()
    qemu = runtime / "bin/qemu-system-x86_64.exe"
    if not qemu.is_file() or not (TOOLS / "initramfs.cpio").is_file():
        raise SystemExit("Set up QEMU and the guest first. See ugos/tools/pack-vm.md")
    command = [
        str(qemu), "-L", str(runtime / "share/qemu"),
        "-machine", "q35,accel=whpx" if args.whpx else "q35,accel=tcg",
        "-cpu", "qemu64,-svm" if args.whpx else "max",
        "-m", "4096" if not args.test else "2048", "-smp", "2",
        "-nodefaults", "-display", "none", "-monitor", "none", "-serial", "stdio",
        "-nic", "none", "-no-reboot",
        "-kernel", str(TOOLS / "vmlinuz"), "-initrd", str(TOOLS / "initramfs.cpio"),
        "-append", "quiet console=ttyS0 panic=-1 random.trust_cpu=on",
        "-drive", "file=exchange.raw,format=raw,if=none,id=exchange",
        "-device", "nvme,drive=exchange,serial=orange",
    ]
    result = subprocess.run(command, cwd=work, timeout=args.timeout,
                            stdin=subprocess.DEVNULL, stdout=subprocess.PIPE,
                            stderr=subprocess.STDOUT)
    log = result.stdout.decode("utf-8", "replace").replace("\r", "")
    print(log, flush=True)
    if result.returncode or "ORANGE_VM_SUCCESS" not in log.splitlines():
        raise SystemExit("Linux build or test failed.")
    if args.test:
        return
    with tarfile.open(disk, "r:") as archive:
        entries = archive.getmembers()
        if len(entries) != 2 or any(not obj.isfile() for obj in entries):
            raise ValueError("Expected one UPK and product metadata")
        entry, product = entries
        if (not re.fullmatch(r"amd64_nasync_[\w.-]+\.upk", entry.name)
                or product.name != entry.name[:-4] + ".product.json"):
            raise ValueError("Unexpected package filenames")
        for item in entries:
            with archive.extractfile(item) as stream:
                digest = hashlib.file_digest(stream, "sha256").hexdigest()
                if f"{digest}  {item.name}" not in log.splitlines():
                    raise ValueError("VM transfer checksum mismatch")
        with archive.extractfile(product) as meta:
            data = json.load(meta)
        version = data["version"]
        if (entry.size != version["size"] or data["arch"] != "amd64"
                or data["productSeries"] != "nasync"
                or entry.name != f"amd64_nasync_{data['appId']}_{version['version']}.upk"):
            raise ValueError("Package metadata mismatch")
        args.output.mkdir(parents=True, exist_ok=True)
        targets = entries if args.metadata else [entry]
        if any((args.output / item.name).exists() for item in targets):
            raise FileExistsError("Output file already exists")
        for item in targets:
            destination = args.output / item.name
            with archive.extractfile(item) as source, destination.open("xb") as target:
                shutil.copyfileobj(source, target)
            print(destination)


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("project", type=Path)
    parser.add_argument("--build", type=int, default=1)
    parser.add_argument("--output", type=Path)
    parser.add_argument("--metadata", action="store_true", help="Also save ugcli product JSON")
    parser.add_argument("--test", type=Path, help="Run this Bash script instead of packing")
    parser.add_argument("--extra", type=Path, help="Copy additional files to /extra")
    parser.add_argument("--whpx", action="store_true", help="Use Windows Hypervisor Platform instead of TCG")
    parser.add_argument("--timeout", type=int, default=1200)
    parser.add_argument("--ucrt64", type=Path, default=TOOLS / "ucrt64",
                        help="Path to MSYS2 ucrt64 containing QEMU and share/qemu")
    args = parser.parse_args()
    if not args.test and (not args.output or not 0 <= args.build <= 9999):
        parser.error("Supply --output and a build number in 0..9999")
    WORK.mkdir(parents=True, exist_ok=True)
    with tempfile.TemporaryDirectory(dir=WORK) as temp:
        run_vm(args, Path(temp))
