# SPDX-License-Identifier: GPL-3.0-only
"""Exercise the real, per-user NSIS installers in an unused Windows account."""
import argparse
from concurrent.futures import ThreadPoolExecutor
from contextlib import contextmanager
import ctypes
from ctypes import wintypes
import hashlib
import os
from pathlib import Path
import re
import shutil
import subprocess
import tempfile
import time
import winreg


KEY = r"Software\Microsoft\Windows\CurrentVersion\Uninstall\OrangeEncoder"
REMOVE = "Uninstall Orange Encoder.exe"
SYSTEM = Path(os.environ["SystemRoot"]) / "System32"


def require(condition, message):
    if not condition:
        raise RuntimeError(message)


def programs_link():
    # CSIDL_PROGRAMS can be redirected by the user's Windows profile.
    folder = ctypes.create_unicode_buffer(260)
    result = ctypes.windll.shell32.SHGetFolderPathW(None, 2, None, 0, folder)
    require(result == 0 and folder.value, "Cannot locate current user's Start menu")
    return Path(folder.value) / "Orange Encoder.lnk"


def registration():
    try:
        key = winreg.OpenKey(winreg.HKEY_CURRENT_USER, KEY, 0, winreg.KEY_READ | winreg.KEY_WOW64_64KEY)
    except FileNotFoundError:
        return None
    with key:
        return {name: winreg.QueryValueEx(key, name)[0]
                for name in ("InstallLocation", "DisplayVersion", "UninstallString")}


def ensure_unused(link):
    default = Path(os.environ["LOCALAPPDATA"]) / "Programs" / "Orange Encoder"
    require(registration() is None and not os.path.lexists(link) and not os.path.lexists(default),
            "Existing Orange Encoder installation or shortcut. Run in a clean test account.")


def check_install(target, link, version):
    data = registration()
    require(data and Path(data["InstallLocation"]) == target and data["DisplayVersion"] == version
            and data["UninstallString"] == f'"{target / REMOVE}"', f"Wrong installation data: {data}")
    require(link.is_file() and (target / REMOVE).is_file(), "Missing shortcut or uninstaller")
    subprocess.run([SYSTEM / "WindowsPowerShell/v1.0/powershell.exe", "-NoProfile", "-NonInteractive",
                    "-Command", "$ErrorActionPreference='Stop'; "
                    "$s=(New-Object -ComObject WScript.Shell).CreateShortcut($env:OE_LINK); "
                    "if ($s.TargetPath -ne $env:OE_EXE) { exit 1 }"],
                   env=dict(os.environ, OE_LINK=str(link), OE_EXE=str(target / "OrangeEncoder.exe")),
                   creationflags=subprocess.CREATE_NO_WINDOW, check=True, timeout=30)


def snapshot(directory):
    files = {}
    for path in directory.rglob("*"):
        if path.is_file():
            with path.open("rb") as source:
                files[path.relative_to(directory)] = hashlib.file_digest(source, "sha256").digest()
    return files


@contextmanager
def deny_write(path):
    # Simulate a loaded application or DLL without opening a user's settings.
    api = ctypes.WinDLL("kernel32", use_last_error=True)
    api.CreateFileW.argtypes = (wintypes.LPCWSTR, wintypes.DWORD, wintypes.DWORD, wintypes.LPVOID,
                               wintypes.DWORD, wintypes.DWORD, wintypes.HANDLE)
    api.CreateFileW.restype = wintypes.HANDLE
    api.CloseHandle.argtypes = (wintypes.HANDLE,)
    handle = api.CreateFileW(str(path), 0x80000000, 1, None, 3, 0, None)  # read, share read, existing
    if handle == wintypes.HANDLE(-1).value:
        raise ctypes.WinError(ctypes.get_last_error())
    try:
        yield
    finally:
        api.CloseHandle(handle)


def run_setup(exe, options="", *, succeeds=True):
    # NSIS expects an unquoted /D=... as the final argument, even with spaces.
    status = subprocess.run(f'"{exe}" /S {options}', executable=exe, cwd=exe.parent,
                            env=dict(os.environ, PATH=str(SYSTEM)), timeout=180,
                            creationflags=subprocess.CREATE_NO_WINDOW).returncode
    # NSIS uses 2 for an installation aborted by the script.
    require(status == (0 if succeeds else 2), f"Unexpected exit {status}: {exe.name} /S {options}")


def setup_version(path):
    match = re.fullmatch(r"Orange-Encoder-([0-9]+\.[0-9]+\.[0-9]+)-windows-x64-setup\.exe", path.name)
    require(path.is_file() and match, f"Expected a versioned installer: {path}")
    return match[1]


def upgrade_with_running_engine(setup, target, before):
    # Keep the previous FFmpeg alive on a pipe. Sending EOF lets it release
    # its executable and DLLs while the installer is waiting for shutdown.
    with ThreadPoolExecutor(max_workers=1) as pool:
        with subprocess.Popen([target / "engine/ffmpeg.exe", "-nostdin", "-i", "pipe:0", "-f", "null", "-"],
                              stdin=subprocess.PIPE, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL,
                              cwd=target, env=dict(os.environ, PATH=str(SYSTEM)),
                              creationflags=subprocess.CREATE_NO_WINDOW) as engine:
            update = pool.submit(run_setup, setup, f"/UPDATE /D={target}")
            time.sleep(1.5)
            require(engine.poll() is None and not update.done(), "Expected a pending upgrade")
            require(snapshot(target) == before, "Installer modified files while the engine was running")
            engine.communicate(timeout=15)
        update.result()
    print("Updated in place after the previous FFmpeg exited", flush=True)


def run_probe(probe, setup, target):
    app = target / "OrangeEncoder.exe"
    backup = app.rename(target / "OrangeEncoder.test-backup")
    try:
        shutil.copyfile(probe, app)
        env = dict(os.environ, PATH=str(SYSTEM), QT_FORCE_STDERR_LOGGING="1")
        for name in ("QT_PLUGIN_PATH", "QT_QPA_PLATFORM_PLUGIN_PATH"):
            env.pop(name, None)
        subprocess.run([app, "--installed", setup], cwd=target, env=env, check=True, timeout=120,
                       creationflags=subprocess.CREATE_NO_WINDOW)
    finally:
        backup.replace(app)


def check_startup(target):
    # Exercise the actual installed EXE on Windows, closing only our own
    # main window. Do not interact with another user's open application.
    env = {k: v for k, v in os.environ.items() if not k.startswith("QT_")}
    env["PATH"] = str(SYSTEM)
    startup = subprocess.STARTUPINFO()
    startup.dwFlags |= subprocess.STARTF_USESHOWWINDOW
    startup.wShowWindow = subprocess.SW_HIDE
    proc = subprocess.Popen([target / "OrangeEncoder.exe"], cwd=target, env=env, startupinfo=startup)
    user = ctypes.windll.user32
    closed = False

    @ctypes.WINFUNCTYPE(wintypes.BOOL, wintypes.HWND, wintypes.LPARAM)
    def close_window(hwnd, _):
        nonlocal closed
        pid, title = wintypes.DWORD(), ctypes.create_unicode_buffer(256)
        window = wintypes.HWND(hwnd)
        user.GetWindowThreadProcessId(window, ctypes.byref(pid))
        if pid.value == proc.pid:
            user.GetWindowTextW(window, title, len(title))
            if title.value == "Orange Encoder":
                closed = bool(user.PostMessageW(window, 0x0010, 0, 0))  # WM_CLOSE
        return not closed

    try:
        deadline = time.monotonic() + 30
        while not closed and proc.poll() is None and time.monotonic() < deadline:
            time.sleep(0.15)
            user.EnumWindows(close_window, 0)
        require(closed and proc.wait(timeout=15) == 0, "Installed application failed startup or exit")
    finally:
        if proc.poll() is None:
            proc.kill()
            proc.wait()
    print("Installed OrangeEncoder.exe started and closed normally", flush=True)


def verify(setup, portable, previous, probe):
    new, old = setup_version(setup), setup_version(previous)
    require(tuple(map(int, old.split("."))) < tuple(map(int, new.split("."))),
            "Provide a previous Windows release older than the candidate")
    require((portable / "OrangeEncoder.exe").is_file(), "Expected a clean portable directory")
    require(probe is None or probe.is_file(), "Missing Windows update test executable")
    link = programs_link()
    ensure_unused(link)
    target = Path(tempfile.mkdtemp(prefix="Orange 升级 测试 ")).resolve()
    print(f"Installer test {old} -> {new}: {target}", flush=True)
    sentinel = target / "用户保留的文件.txt"
    try:
        run_setup(setup, f"/UPDATE /D={target}", succeeds=False)
        ensure_unused(link)
        require(not any(target.iterdir()), "Unexpected installation without registration")
        sentinel.write_bytes(b"user data")
        run_setup(setup, f"/D={target}", succeeds=False)
        ensure_unused(link)
        require(list(target.iterdir()) == [sentinel] and sentinel.read_bytes() == b"user data",
                "Nonempty folder was changed")
        sentinel.unlink()
        run_setup(previous, f"/D={target}")
        check_install(target, link, old)
        check_startup(target)
        sentinel.write_bytes(b"user data")
        before = snapshot(target)
        wrong = target / "另一个目录"
        run_setup(setup, f"/UPDATE /D={wrong}", succeeds=False)
        require(not wrong.exists(), "Installer created a different target")
        for name in ("OrangeEncoder.exe", "Qt6Widgets.dll"):
            with deny_write(target / name):
                run_setup(setup, "/UPDATE", succeeds=False)
            require(snapshot(target) == before, f"Partial installation while {name} was locked")
            check_install(target, link, old)
        print("Locked EXE/DLL and wrong-directory updates left the previous build intact", flush=True)
        upgrade_with_running_engine(setup, target, before)
        check_install(target, link, new)
        check_startup(target)
        run_setup(setup, f"/D={target}")
        check_install(target, link, new)
        if probe:
            run_probe(probe, setup, target)
        reference = snapshot(portable)
        installed = snapshot(target)
        for name, digest in reference.items():
            require(installed.get(name) == digest, f"Mismatch after update: {name}")
        require(sentinel.read_bytes() == b"user data", "User data changed during update")
        for app in ("ffmpeg", "ffprobe"):
            subprocess.run([target / "engine" / (app + ".exe"), "-version"], cwd=target,
                           env=dict(os.environ, PATH=str(SYSTEM)), stdout=subprocess.DEVNULL,
                           creationflags=subprocess.CREATE_NO_WINDOW, check=True, timeout=30)
        print(f"Verified registration, shortcut, engines and {len(reference)} installed files", flush=True)
    finally:
        data = registration()
        if data and Path(data["InstallLocation"]) == target and (target / REMOVE).is_file():
            run_setup(target / REMOVE)
            # NSIS uninstallers relaunch themselves from a temporary copy.
            deadline = time.monotonic() + 60
            while registration() or link.exists() or (target / REMOVE).exists():
                require(time.monotonic() < deadline, f"Test uninstall timed out: {target}")
                time.sleep(0.2)
    ensure_unused(link)
    run_setup(setup, "/UPDATE", succeeds=False)
    ensure_unused(link)
    require(list(target.iterdir()) == [sentinel] and sentinel.read_bytes() == b"user data",
            f"Unexpected files or user data loss after uninstall: {target}")
    sentinel.unlink()
    target.rmdir()
    print("PASS: uninstall preserved user data and removed the test registration and shortcut")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--setup", type=Path, required=True)
    parser.add_argument("--portable", type=Path, required=True)
    parser.add_argument("--previous", type=Path, required=True)
    parser.add_argument("--probe", type=Path, help="Windows update tests compiled alongside the app")
    args = parser.parse_args()
    verify(args.setup.resolve(), args.portable.resolve(), args.previous.resolve(),
           args.probe.resolve() if args.probe else None)
