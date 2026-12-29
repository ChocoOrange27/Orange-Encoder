# SPDX-License-Identifier: GPL-3.0-only
"""Build the optional pack-vm.py guest using Python 3.11+ on Windows.

Requires Windows' built-in bsdtar and a local QEMU x86_64 system emulator.
Pass --download to populate missing files in .tools/ugos/pack. Files from
a Debian mirror or snapshot can also be supplied directly in that directory.
The kernel and initramfs are used only during the build. They never ship.
"""
import argparse
import hashlib
import io
from pathlib import Path
import subprocess
import tarfile
import urllib.request


TOOLS = Path(__file__).resolve().parents[2] / ".tools/ugos/pack"
UGCLI = "https://osswaf.ugnas.com/pro/ugcli/download/ugcli-v1.1.0.31-linux-amd64"
UGCLI_HASH = "1156e7d5a980cfad4bd6f3bc08f09fd14918f2ae8a7e6632e8e052d24a87b3b6"
# Debian 12 amd64 Packages index, verified at acquisition.
DEBS = """
82130bb6a560cd2a7234d8018baf73f188f5dd56413d5aa0accc987b2197a6a1 pool/main/b/bash/bash_5.2.15-2+b13_amd64.deb
3d3fdbe91d4660c873e14b092c213fe81c1da6362daa236eb25d0171eb108744 pool/main/b/busybox/busybox-static_1.35.0-4+deb12u1+b1_amd64.deb
8be9df5795114bfe90e2be3d208ef47a5edd3fc7b3e20d387a597486d444e5e2 pool/main/a/acl/libacl1_2.3.1-3_amd64.deb
c4945123d66d0503ba42e2fc0585abc76d0838978c6d277b9cc37a4da25d1a34 pool/main/a/attr/libattr1_2.5.1-4_amd64.deb
54149da3f44b22d523b26b692033b84503d822cc5122fed606ea69cc83ca5aeb pool/main/b/bzip2/libbz2-1.0_1.0.8-5+b1_amd64.deb
ba4f88f73dbc3ae9055f3c20f4523bfdbaf1ad13ff95e258924f77d20b4fbedf pool/main/g/glibc/libc6_2.36-9+deb12u14_amd64.deb
3016e62cb4b7cd8038822870601f5ed131befe942774d0f745622cc77d8a88f7 pool/main/g/gcc-12/libgcc-s1_12.2.0-14+deb12u1_amd64.deb
f96d8876b53ec89d76a992bc199679b818cf518225a768954d9451fb556a4eb7 pool/main/x/xz-utils/liblzma5_5.4.1-1+deb12u1_amd64.deb
030db54f4d76cdfe2bf0e8eb5f9efea0233ab3c7aa942d672c7b63b52dbaf935 pool/main/p/pcre2/libpcre2-8-0_10.42-1_amd64.deb
2b07f5287b9105f40158b56e4d70cc1652dac56a408f3507b4ab3d061eed425f pool/main/libs/libselinux/libselinux1_3.4-1+b6_amd64.deb
5cd3171216d4ab0fc911cfe9c35509bf2dd8f47761c43b7f6a4296701551a24d pool/main/g/gcc-12/libstdc++6_12.2.0-14+deb12u1_amd64.deb
072d908f38f51090ca28ca5afa3b46b2957dc61fe35094c0b851426859a49a51 pool/main/n/ncurses/libtinfo6_6.4-4_amd64.deb
efe19f605b6f54a8352e68d85a629abb2d30b72a085faef603a9152590baa791 pool/main/l/linux-signed-amd64/linux-image-6.1.0-50-cloud-amd64_6.1.176-1_amd64.deb
24fb92e98c2969171f81a8b589263d705f6b1670f95d121cd74c810d4605acc3 pool/main/t/tar/tar_1.34+dfsg-1.2+deb12u1_amd64.deb
d7dd1d1411fedf27f5e27650a6eff20ef294077b568f4c8c5e51466dc7c08ce4 pool/main/z/zlib/zlib1g_1.2.13.dfsg-1_amd64.deb
"""

INIT = """#!/bin/sh
export PATH=/bin:/usr/bin:/sbin:/usr/sbin
export HOME=/root USER=root LC_ALL=C
/bin/busybox --install -s /bin
mount -t proc none /proc
mount -t sysfs none /sys
mount -t devtmpfs none /dev
mkdir -p /dev/shm
chmod 1777 /tmp /dev/shm
ip link set lo up
uname -a
ugcli --version
for n in $(seq 1 30); do
    [ -b /dev/nvme0n1 ] && break
    sleep .1
done
if tar -xf /dev/nvme0n1 && /bin/bash /job.sh; then
    sync
    echo ORANGE_VM_SUCCESS
else
    echo ORANGE_VM_FAILURE
fi
poweroff -f
"""


def verified(path, url, digest, download):
    if not path.exists() and download:
        print(f"Fetching {url}", flush=True)
        with urllib.request.urlopen(url, timeout=180) as response:
            data = response.read()
        if hashlib.sha256(data).hexdigest() != digest:
            raise ValueError(f"Download checksum mismatch: {path}")
        path.write_bytes(data)
    with path.open("rb") as f:
        if hashlib.file_digest(f, "sha256").hexdigest() != digest:
            raise ValueError(f"Checksum mismatch: {path}")
    return path


class Initramfs:
    """Write Linux newc directly so Unix permissions survive NTFS."""
    def __init__(self):
        self.buf = io.BytesIO()
        self.seen = set()

    def add(self, name, data=b"", mode=0o40755, major=0, minor=0):
        if name in self.seen:
            return
        if "/" in name:
            self.add(name.rsplit("/", 1)[0])
        self.seen.add(name)
        filename = name.encode() + b"\0"
        fields = (len(self.seen), mode, 0, 0, 1, 1, len(data), 0, 0, major, minor, len(filename), 0)
        self.buf.write(b"070701" + "".join(f"{v:08x}" for v in fields).encode())
        for block in (filename, data):
            self.buf.write(block)
            self.buf.write(b"\0" * (-self.buf.tell() % 4))

    def deb(self, archive):
        data = subprocess.check_output(["tar.exe", "-xOf", str(archive), "data.tar.xz"])
        with tarfile.open(fileobj=io.BytesIO(data), mode="r|xz") as tf:
            for item in tf:
                name = item.name.removeprefix("./")
                if name.startswith("boot/vmlinuz"):
                    (TOOLS / "vmlinuz").write_bytes(tf.extractfile(item).read())
                    break
                if (name.startswith(("lib/x86_64-linux-gnu/", "lib64/", "usr/lib/x86_64-linux-gnu/"))
                        or name in ("bin/bash", "bin/busybox", "bin/tar", "usr/bin/tar")):
                    if item.isfile():
                        self.add(name, tf.extractfile(item).read(), 0o100000 | item.mode)
                    if item.issym():
                        self.add(name, item.linkname.encode(), 0o120777)


def prepare(download):
    TOOLS.mkdir(parents=True, exist_ok=True)
    cli = verified(TOOLS / "ugcli", UGCLI, UGCLI_HASH, download)
    fs = Initramfs()
    for name in ("dev", "proc", "sys", "usr/bin", "usr/sbin", "sbin", "tmp", "run",
                 "root", "project", "extra", "etc"):
        fs.add(name)
    fs.add("dev/console", b"", 0o20600, 5, 1)
    fs.add("dev/null", b"", 0o20666, 1, 3)
    fs.add("etc/passwd", b"root:x:0:0:root:/root:/bin/bash\napp:x:1000:1000:app:/project:/bin/bash\n", 0o100644)
    fs.add("etc/group", b"root:x:0:\napp:x:1000:\n", 0o100644)
    fs.add("etc/hosts", b"127.0.0.1 localhost\n::1 localhost\n", 0o100644)
    fs.add("etc/debian_version", b"12\n", 0o100644)
    fs.add("bin/ugcli", cli.read_bytes(), 0o100755)
    fs.add("init", INIT.encode(), 0o100755)
    fs.add("bin/sh", b"busybox", 0o120777)
    for line in DEBS.strip().splitlines():
        digest, remote = line.split()
        url = "https://deb.debian.org/debian/" + remote
        fs.deb(verified(TOOLS / Path(remote).name, url, digest, download))
    fs.add("TRAILER!!!", mode=0)
    fs.buf.write(b"\0" * (-fs.buf.tell() % 512))
    (TOOLS / "initramfs.cpio").write_bytes(fs.buf.getvalue())


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--download", action="store_true")
    prepare(parser.parse_args().download)
