# SPDX-License-Identifier: GPL-3.0-only
"""Build, test and sign a Windows release. Only --publish changes GitHub."""
import argparse
from concurrent.futures import ThreadPoolExecutor
import hashlib
import json
import os
from pathlib import Path
import re
import shutil
import subprocess
import sys
import tempfile
import time
import zipfile

from package import BUNDLE, ROOT, VERSION, check_tracked_inputs

REPO = "ChocoOrange27/Orange-Encoder"
TAG = "v" + VERSION
NOTES = ROOT / f"docs/releases/{TAG}-windows.md"
BUILD = ROOT / "build-win"
OUT = ROOT / "dist" / TAG
SETUP = BUNDLE + "-setup.exe"
ZIP = BUNDLE + ".zip"
SOURCE = BUNDLE + "-sources.zip"
SUMS = "SHA256SUMS-windows.txt"
FILES = [SETUP, ZIP, SETUP + ".sig", ZIP + ".sig", SOURCE]
SYSTEM = str(Path(os.environ.get("SystemRoot", "C:/Windows")) / "System32")
PYTHON = sys.executable


def require(ok, message):
    if not ok:
        raise RuntimeError(message)


def run(*cmd, **kwargs):
    print(">", *cmd, flush=True)
    subprocess.run(cmd, check=True, cwd=ROOT, **kwargs)


def read(*cmd):
    return subprocess.check_output(cmd, cwd=ROOT, timeout=90).decode("utf-8").strip()


def sha(path):
    with path.open("rb") as f:
        return hashlib.file_digest(f, "sha256").hexdigest()


def revision():
    require(not read("git", "status", "--porcelain"), "Commit the release changes in a clean tree first")
    check_tracked_inputs()
    rc = (ROOT / "assets/windows.rc").read_text(encoding="utf-8")
    require(rc.count(VERSION.replace(".", ",") + ",0") == 2 and rc.count(f'"{VERSION}"') == 2,
            "Version mismatch between CMakeLists.txt and windows.rc")
    return read("git", "rev-parse", "HEAD")


def isolated():
    return {**{k: v for k, v in os.environ.items() if not k.startswith("QT_")},
            "PATH": SYSTEM, "QT_FORCE_STDERR_LOGGING": "1"}


def previous_setup(explicit):
    # The last unsigned release is pinned here. Later installers must also
    # authenticate with the compiled Windows update key before being executed.
    candidates = [explicit.resolve()] if explicit else (ROOT / "dist").glob("**/Orange-Encoder-*-windows-x64-setup.exe")
    versions = {}
    for path in candidates:
        match = re.fullmatch(r"Orange-Encoder-(\d+\.\d+\.\d+)-windows-x64-setup\.exe", path.name)
        if match and path.is_file():
            number = tuple(map(int, match[1].split(".")))
            if (0, 5, 3) <= number < tuple(map(int, VERSION.split("."))):
                versions[number] = path
    require(versions, "Supply a prior official installer with --previous")
    old = versions[max(versions)]
    if max(versions) == (0, 5, 3):
        require(sha(old) == "46c35796324eaee6dec32cd117d7e28dc482f344a4ec597101e642de3bbfe0c0",
                "Unrecognized 0.5.3 installer")
    else:
        run(BUILD / "orange_signature_tests.exe", old)
    return old


def build(args, trial):
    run(PYTHON, "tests/release-windows.py")
    msys = args.msys.resolve()
    prefix = msys / "ucrt64"
    os.environ["PATH"] = str(prefix / "bin") + os.pathsep + os.environ["PATH"]
    compiler = args.makensis or prefix / "bin/makensis.exe"
    if not args.makensis and not compiler.exists():
        compiler = ROOT / ".tools/oe-nsis/ucrt64/bin/makensis.exe"
    require(compiler.is_file(), "Missing makensis.exe")
    engine = args.engine or msys / "oe-final/install/bin"
    if args.rebuild_engine or not (engine / "ffmpeg.exe").is_file():
        require(not args.engine, "Use the MSYS2 engine path for --rebuild-engine")
        archive = ROOT / ".tools/mingw-w64-ffmpeg/ffmpeg-9.1.tar.xz"
        run(msys / "usr/bin/bash.exe", "scripts/build-engine.sh", archive.as_posix(), "/oe-final",
            env=dict(os.environ, MSYSTEM="UCRT64", RECONFIGURE="1", JOBS=str(args.jobs)))
    run(PYTHON, "scripts/sign-update.py", "--check-key")
    run("cmake", "-S", ROOT, "-B", BUILD, "-G", "Ninja", "-DCMAKE_BUILD_TYPE=Release",
        f"-DCMAKE_PREFIX_PATH={prefix}", "-DBUILD_TESTING=ON")
    run("cmake", "--build", BUILD, "--parallel", str(args.jobs))
    run("ctest", "--test-dir", BUILD, "--output-on-failure")
    previous = previous_setup(args.previous) if args.test_upgrade else None
    stage = OUT / BUNDLE
    setup, portable = OUT / SETUP, OUT / ZIP
    run(PYTHON, "scripts/package.py", "--qt-root", prefix, "--engine", engine, "--build", BUILD, "--out", stage)
    with ThreadPoolExecutor(max_workers=1) as pool:
        installer = pool.submit(run, PYTHON, "scripts/installer.py", "--makensis", compiler,
                                "--portable", stage, "--out", setup)
        smoke = trial / "smoke"
        run(PYTHON, "scripts/smoke.py", "--qt-root", prefix, "--build", BUILD, "--portable", stage,
            "--out", smoke, *(["--hardware"] if args.hardware else []))
        native = trial / "native"
        native.mkdir()
        clips = smoke / "样片 01"
        run(smoke / "离线测试 环境/orange_ui_tests.exe", "-platform", "windows", native,
            clips / "海岸线 多轨.mkv", clips / "晨光.mov", clips / "竖屏无声.mp4", env=isolated(), timeout=240)
        frame = shutil.copy2(BUILD / "orange_winframe_tests.exe", smoke / "离线测试 环境")
        run(frame, "-platform", "windows", trial / "frame", env=isolated(), timeout=60)
        installer.result()
    run(PYTHON, "scripts/sign-update.py", setup, portable)
    run(BUILD / "orange_signature_tests.exe", setup, portable)
    probe = BUILD / "orange_winupdate_tests.exe"
    run(shutil.copy2(probe, smoke / "离线测试 环境"), "--portable", portable, env=isolated(), timeout=120)
    if previous:
        run(PYTHON, "tests/windows-installer.py", "--setup", setup, "--previous", previous,
            "--portable", stage, "--probe", probe)
    run(PYTHON, "scripts/package-sources.py", "--out", OUT / SOURCE)
    (OUT / SUMS).write_bytes(manifest(OUT))
    log = ROOT / ".work" / f"{TAG}-tests.log"
    shutil.copy2(smoke / "tests.log", log)
    print("Test log:", log, flush=True)


def manifest(folder):
    return "".join(f"{sha(folder / name)}  {name}\n" for name in FILES).encode("ascii")


def api(endpoint):
    for attempt in range(4):
        try:
            return json.loads(read("gh", "api", f"repos/{REPO}/{endpoint}"))
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired):
            if attempt == 3:
                raise
            time.sleep(2 ** attempt)


def current():
    return next((r for r in api("releases?per_page=100") if r["tag_name"] == TAG), None)


def create_draft(commit, notes):
    # A freshly created draft can take a while to appear in the release list.
    # Consume the creation response directly. Never POST twice after a timeout.
    body = dict(tag_name=TAG, name=f"Orange Encoder {TAG} · Windows x64",
                target_commitish=commit, draft=True, prerelease=False, body=notes)
    try:
        return json.loads(subprocess.check_output(
            ["gh", "api", f"repos/{REPO}/releases", "--method", "POST", "--input", "-"],
            input=json.dumps(body).encode("utf-8"), cwd=ROOT, timeout=90))
    except (subprocess.CalledProcessError, subprocess.TimeoutExpired, json.JSONDecodeError):
        for delay in (2, 4, 8, 16):
            time.sleep(delay)
            found = current()
            if found:
                return found
        raise


def require_free_tag():
    refs = api("git/matching-refs/tags/" + TAG)
    require(not any(item["ref"] == f"refs/tags/{TAG}" for item in refs), f"{TAG} already exists")


def remote_git(*args):
    # Use the same GitHub account as gh release. Keep credentials out of
    # command lines, config files and logs. Repeating these operations is safe.
    for attempt in range(3):
        try:
            return read("git", "-c", "credential.helper=", "-c", "credential.https://github.com.helper=!gh auth git-credential",
                        "-c", "http.version=HTTP/1.1", *args)
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired):
            if attempt == 2:
                raise
            time.sleep(2 ** attempt)


def check_assets(release, *, complete=True):
    assets = {a["name"]: a for a in release["assets"]}
    require(assets.keys() <= set(FILES + [SUMS]), "Unexpected assets on release")
    for name, a in assets.items():
        path = OUT / name
        require(a["state"] == "uploaded" and a["size"] == path.stat().st_size
                and a["digest"] == "sha256:" + sha(path), f"GitHub upload mismatch: {name}")
    if complete:
        require(set(assets) == set(FILES + [SUMS]), "Incomplete release")
    return assets


def clear_incomplete(release, commit, name):
    # GitHub can leave an empty "starter" after an interrupted upload.
    # Never replace a completed asset or touch another draft.
    require(release["draft"] and release["tag_name"] == TAG and release["target_commitish"] == commit,
            "Draft changed during upload")
    for asset in release["assets"]:
        if asset["state"] == "starter" and asset["size"] == 0 and asset["name"] == name:
            run("gh", "api", "--method", "DELETE", f"repos/{REPO}/releases/assets/{asset['id']}")
            return api("releases/" + str(release["id"]))
    return release


def publish(commit):
    require(revision() == commit and read("git", "branch", "--show-current") == "main",
            "Publish the verified commit from main")
    origin = read("git", "remote", "get-url", "--push", "origin").removesuffix(".git")
    require(origin in {f"https://github.com/{REPO}", f"git@github.com:{REPO}"}, "Unexpected origin")
    require_free_tag()
    release = current()
    notes = NOTES.read_text(encoding="utf-8").strip()
    require(notes and TAG in notes, "Missing version in release notes")
    if not release:
        if api("git/ref/heads/main")["object"]["sha"] != commit:
            remote_git("push", "origin", f"{commit}:refs/heads/main")
        release = create_draft(commit, notes)
    require(release and release["tag_name"] == TAG and release["draft"] and not release["prerelease"]
            and release["target_commitish"] == commit and release["body"].replace("\r\n", "\n").strip() == notes,
            "Refusing to modify an unrelated draft or existing release")
    endpoint = "releases/" + str(release["id"])
    for name in FILES + [SUMS]:
        for attempt in range(4):
            release = clear_incomplete(release, commit, name)
            require(release["draft"] and release["tag_name"] == TAG and release["target_commitish"] == commit,
                    "Draft changed during upload")
            if name in check_assets(release, complete=False):
                print("Verified GitHub upload:", name, flush=True)
                break
            require(attempt < 3, f"Upload failed: {name}. Re-run with --publish --resume")
            try:
                run("gh", "release", "upload", TAG, OUT / name, "--repo", REPO, timeout=600)
            except (subprocess.CalledProcessError, subprocess.TimeoutExpired):
                time.sleep(2 ** attempt)
            release = api(endpoint)
    check_assets(release)
    require(release["body"].replace("\r\n", "\n").strip() == notes and not release["prerelease"]
            and api("git/ref/heads/main")["object"]["sha"] == commit and revision() == commit,
            "Release notes or commit changed")
    require_free_tag()
    run("gh", "api", "--method", "PATCH", f"repos/{REPO}/{endpoint}", "-F", "draft=false",
        "-f", "make_latest=true", "--silent")
    # The published lightweight tag points to an already local commit.
    tag = api("git/ref/tags/" + TAG)["object"]
    require(tag["type"] == "commit" and tag["sha"] == commit, "Published tag mismatch")
    if not read("git", "tag", "--list", TAG):
        run("git", "update-ref", "refs/tags/" + TAG, commit, "0" * 40)
    require(read("git", "rev-parse", "refs/tags/" + TAG) == commit, "Local tag mismatch")


def fetch_asset(client, name, trial):
    # A slow setup download can outlive GitHub's idle HTTP/2 connection.
    # Give each package a fresh client, time budget and independent retries.
    kind = {SETUP: "setup", ZIP: "portable"}.get(name)
    for attempt in range(4):
        folder = trial / f"attempt-{attempt}"
        folder.mkdir(exist_ok=True)
        try:
            if kind:
                run(client, "--live-windows", "0.0.0", VERSION, folder, kind, env=isolated(), timeout=1230)
            else:
                env = dict(os.environ)
                if env.get("ORANGE_TEST_PROXY"):
                    env["HTTPS_PROXY"] = env["ORANGE_TEST_PROXY"]
                run("gh", "release", "download", TAG, "--repo", REPO, "--dir", folder,
                    "--pattern", name, env=env, timeout=300)
            downloaded = folder / name
            require(sha(downloaded) == sha(OUT / name), f"Unexpected downloaded content: {name}")
            downloaded.rename(trial / name)
            return
        except (subprocess.CalledProcessError, subprocess.TimeoutExpired):
            if attempt == 3:
                raise
            time.sleep(10 * (attempt+1))


def verify_publication(commit, *, latest):
    release = api("releases/tags/" + TAG)
    require(release["tag_name"] == TAG and not release["draft"] and not release["prerelease"]
            and api("git/ref/tags/" + TAG)["object"]["sha"] == commit, "Unexpected published revision")
    check_assets(release)
    if latest:
        require(api("releases/latest")["id"] == release["id"], "Published release is not the latest release")
    print("Verified published assets:", release["html_url"], flush=True)


def verify_online(commit, trial):
    verify_publication(commit, latest=False)
    # Use the shipped Qt libraries and Schannel, never the MSYS2 plug-ins.
    app = shutil.copytree(OUT / BUNDLE, trial / "app")
    client = shutil.copy2(BUILD / "orange_update_tests.exe", app)
    verifier = shutil.copy2(BUILD / "orange_signature_tests.exe", app)
    for name in FILES + [SUMS]:
        fetch_asset(client, name, trial)
    require(manifest(trial) == (trial / SUMS).read_bytes() == (OUT / SUMS).read_bytes(),
            "Unexpected downloaded content")
    run(verifier, trial / SETUP, trial / ZIP, env=isolated())
    print("Verified all six downloads for", TAG, flush=True)


def parse_args(argv=None):
    parser = argparse.ArgumentParser(description=__doc__)
    msys = ROOT / ".tools/msys64"
    parser.add_argument("--msys", type=Path, default=msys if msys.is_dir() else Path("C:/msys64"))
    parser.add_argument("--engine", type=Path)
    parser.add_argument("--makensis", type=Path)
    parser.add_argument("--test-upgrade", action="store_true", help="Also install and upgrade a prior Windows build")
    parser.add_argument("--previous", type=Path, help="Run upgrade tests using this previous installer")
    parser.add_argument("--jobs", type=int, default=8)
    parser.add_argument("--hardware", action="store_true", help="Also require NVENC and Quick Sync")
    parser.add_argument("--rebuild-engine", action="store_true")
    mode = parser.add_mutually_exclusive_group()
    mode.add_argument("--publish", action="store_true", help="Push main, publish and check the tag and asset digests")
    mode.add_argument("--verify-online", action="store_true", help="Run full download verification for a published build")
    parser.add_argument("--resume", action="store_true", help="Use completed local build to retry publication")
    args = parser.parse_args(argv)
    args.test_upgrade = args.test_upgrade or args.previous is not None
    if args.test_upgrade and (args.resume or args.verify_online):
        parser.error("Upgrade testing requires a new build")
    return args


def main():
    args = parse_args()
    require(os.name == "nt" and sys.version_info >= (3, 11), "Requires Windows and Python 3.11+")
    os.chdir(ROOT)
    os.environ["PYTHONUTF8"] = "1"
    os.environ["QT_FORCE_STDERR_LOGGING"] = "1"
    if not shutil.which("git"):
        os.environ["PATH"] += os.pathsep + str(ROOT / ".tools/git/cmd")
        require(shutil.which("git"), "Install Git for Windows or unpack portable Git in .tools/git")
    if args.publish or args.verify_online:
        require(shutil.which("gh"), "Install GitHub CLI and run gh auth login")
    commit = revision()
    stamp = OUT / "tested.json"
    scratch = ROOT / ".work"
    scratch.mkdir(exist_ok=True)
    if args.verify_online:
        # The release script may have been maintained since publication.
        # Use the tested tag and source archive for read-only verification.
        commit = read("git", "rev-parse", f"refs/tags/{TAG}^{{commit}}")
    if not args.resume and not args.verify_online:
        require(not OUT.exists(), f"{OUT} already exists. Use --resume or move the old output first")
        if args.publish:
            require(NOTES.is_file() and current() is None, "Missing release notes or occupied version")
        with tempfile.TemporaryDirectory(prefix="win-" + TAG + "-", dir=scratch) as trial:
            build(args, Path(trial))
        require(revision() == commit, "Source changed while building")
        stamp.write_text(json.dumps({"commit": commit, "manifest": sha(OUT / SUMS)}), encoding="ascii")
    require(json.loads(stamp.read_text(encoding="ascii")) == {"commit": commit, "manifest": sha(OUT / SUMS)}
            and manifest(OUT) == (OUT / SUMS).read_bytes(), "Stale or modified build")
    with zipfile.ZipFile(OUT / SOURCE) as source:
        require(source.read(f"Orange-Encoder-{VERSION}/REVISION.txt").decode().strip() == commit,
                "Wrong source revision")
    if args.publish:
        if args.resume:
            # A resumed upload does not go through build() and has no Qt in PATH.
            os.environ["PATH"] = str(args.msys.resolve() / "ucrt64/bin") + os.pathsep + os.environ["PATH"]
            run(BUILD / "orange_signature_tests.exe", OUT / SETUP, OUT / ZIP)
        publish(commit)
        verify_publication(commit, latest=True)
    if args.verify_online:
        with tempfile.TemporaryDirectory(prefix="verify-" + TAG + "-", dir=scratch) as trial:
            verify_online(commit, Path(trial))
    print("PASS:", TAG, commit, OUT)


if __name__ == "__main__":
    main()
