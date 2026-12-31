# SPDX-License-Identifier: GPL-3.0-only
"""Test a deployed Windows directory or macOS bundle with fresh synthetic inputs."""
import argparse
import hashlib
import json
import os
from pathlib import Path
import shutil
import subprocess
import sys
import tempfile

ROOT = Path(__file__).resolve().parents[1]


def verify(condition, note):
    if not condition:
        raise RuntimeError(note)


def prepare_macos(args, base, env):
    app = base / "离线测试 环境" / args.app.name
    # Preserve versioned framework symlinks. Verify the unmodified copy before
    # adding test executables, which intentionally invalidates this copy's seal.
    shutil.copytree(args.app.resolve(), app, symlinks=True)
    subprocess.run(["/usr/bin/codesign", "--verify", "--deep", "--strict", app], check=True)
    contents = app / "Contents"
    env.update(PATH="/usr/bin:/bin:/usr/sbin:/sbin", QT_QPA_PLATFORM="cocoa" if args.cocoa else "offscreen")
    if not args.cocoa:
        # This auxiliary executable isn't CFBundleExecutable. When Launch Services
        # is unavailable Qt may not find its bundle prefix in headless sessions.
        env["QT_PLUGIN_PATH"] = str(contents / "PlugIns")
    for platform in {"cocoa", env["QT_QPA_PLATFORM"]}:
        plugin = contents / "PlugIns/platforms" / f"libq{platform}.dylib"
        verify(plugin.is_file(), f"Missing Qt platform plugin: {plugin}")
    cli, gui = (Path(shutil.copy2(args.build / name, contents / "MacOS"))
                for name in ("orange_tests", "orange_ui_tests"))
    engine = contents / "Helpers/engine"
    return cli, gui, engine / "ffmpeg", engine / "ffprobe"


def prepare_windows(args, base, env):
    app = base / "离线测试 环境"
    shutil.copytree(args.portable.resolve(), app)
    env.update(PATH=os.path.join(os.environ["SystemRoot"], "System32"), QT_QPA_PLATFORM="offscreen")
    plugins = args.qt_root / "share/qt6/plugins"
    shutil.copy2(plugins / "platforms/qoffscreen.dll", app / "plugins/platforms")
    cli = Path(shutil.copy2(args.build / "orange_tests.exe", app))
    gui = Path(shutil.copy2(args.build / "orange_ui_tests.exe", app))
    return cli, gui, app / "engine/ffmpeg.exe", app / "engine/ffprobe.exe"


def check_fallback(encoder, cli, source, out, run, check):
    # Simulate VideoToolbox being unavailable even on Macs with working hardware.
    # The shell shim is used only in the disposable test copy.
    original = encoder.with_name("ffmpeg.real")
    attempts = encoder.with_name("ffmpeg.attempts")
    encoder.rename(original)
    try:
        encoder.write_text("""#!/bin/sh
for arg do
    case "$arg" in
        h264_videotoolbox)
            echo "$arg" >> "$0.attempts"
            # Audio can advance the muxer's clock before the video session opens.
            echo "out_time_us=500000"
            echo "progress=end"
            echo "h264_videotoolbox: Cannot create compression session: -12908" >&2
            exit 1 ;;
        libx264) echo "$arg" >> "$0.attempts" ;;
    esac
done
exec "$0.real" "$@"
""", encoding="utf8")
        encoder.chmod(0o755)
        check(0, "h264", "mp4", "tracks", "auto")
        verify(attempts.read_text().splitlines() == ["h264_videotoolbox", "libx264"],
               "Auto mode did not retry with x264")
        attempts.write_text("")
        before = set(out.iterdir())
        run(cli, source, out, "0", "videotoolbox", "tracks", expected=1)
        verify(attempts.read_text().splitlines() == ["h264_videotoolbox"] and before == set(out.iterdir()),
               "Manual hardware selection retried or left partial files")
        print("Forced VideoToolbox failure: automatic fallback and manual failure verified", flush=True)
    finally:
        original.replace(encoder)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--build", type=Path, default=ROOT / "build")
    parser.add_argument("--qt-root", type=Path, default=Path("C:/msys64/ucrt64"))
    package = parser.add_mutually_exclusive_group(required=True)
    package.add_argument("--portable", type=Path, help="Unpacked Windows portable directory")
    package.add_argument("--app", type=Path, help="Signed macOS .app with Qt and the engine bundled")
    parser.add_argument("--cocoa", action="store_true", help="Exercise the native macOS GUI instead of offscreen")
    parser.add_argument("--hardware", action="store_true", help="Require VideoToolbox (Mac) or NVENC and Quick Sync (Windows)")
    parser.add_argument("--out", type=Path, help="New empty directory for samples and reports")
    args = parser.parse_args()
    if args.app and sys.platform != "darwin":
        parser.error("--app requires macOS")
    if args.cocoa and not args.app:
        parser.error("--cocoa requires --app")
    base = args.out.resolve() if args.out else Path(tempfile.mkdtemp(prefix="orange-smoke-"))
    base.mkdir(parents=True, exist_ok=True)
    verify(not any(base.iterdir()), "Use an empty output directory")
    print("Test data:", base, flush=True)
    env = {k: v for k, v in os.environ.items() if not k.startswith(("QT_", "DYLD_"))}
    env["QT_FORCE_STDERR_LOGGING"] = "1"
    prepare = prepare_macos if args.app else prepare_windows
    cli, gui, encoder, probe = prepare(args, base, env)
    for tool in (encoder, probe):
        verify(not shutil.which(tool.name, path=env["PATH"]), f"Unexpected system {tool.name}")
        verify(tool.is_file() and os.access(tool, os.X_OK), f"Missing or non-executable tool: {tool}")
    gallery, queue, out = base / "样片 01", base / "队列", base / "输出"
    for folder in [gallery, queue, out]:
        folder.mkdir()

    def run(*cmd, expected=0, diagnostics=False):
        result = subprocess.run(cmd, cwd=base, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE, timeout=150)
        with (base / "tests.log").open("ab") as f:
            f.write((" ".join(map(str, cmd)) + "\n").encode("utf8") + result.stderr)
        if result.returncode != expected:
            print(result.stderr[-2400:].decode("utf8", errors="replace"))
            raise RuntimeError(f"{cmd[0]} returned {result.returncode}")
        return result.stderr if diagnostics else result.stdout

    def ffmpeg(*params):
        return run(encoder, "-nostdin", "-n", "-v", "error", "-xerror", *params)

    def streams(path):
        info = json.loads(run(probe, "-v", "error", "-show_streams", "-show_format", "-of", "json", path))
        ffmpeg("-i", path, "-map", "0:v", "-map", "0:a?", "-f", "null", "-")
        return info["streams"], float(info["format"]["duration"])

    def digest(path):
        return hashlib.sha256(path.read_bytes()).hexdigest()

    source, landscape, portrait = gallery / "海岸线 多轨.mkv", gallery / "晨光.mov", gallery / "竖屏无声.mp4"
    srt = gallery / "字幕.srt"
    srt.write_text("1\n00:00:00,400 --> 00:00:04,100\nOrange Encoder 测试字幕\n", encoding="utf8")
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=640x360:r=30:d=6",
           "-f", "lavfi", "-i", "sine=frequency=440:sample_rate=48000:duration=6",
           "-f", "lavfi", "-i", "sine=frequency=650:sample_rate=48000:duration=6", "-i", srt,
           "-map", "0:v", "-map", "1:a", "-map", "2:a", "-map", "3:s", "-metadata:s:a:0", "language=zho",
           "-metadata:s:a:1", "language=eng", "-metadata:s:s:0", "language=zho", "-disposition:a:0", "0",
           "-disposition:a:1", "default", "-c:v", "libx264", "-c:a", "aac", "-c:s", "srt", source)
    for path, size in [(landscape, "800x450"), (portrait, "360x640")]:
        ffmpeg("-f", "lavfi", "-i", f"testsrc2=s={size}:r=25:d=3", "-c:v", "libx264", path)
    inputs = [source, landscape, portrait]
    before = [digest(p) for p in inputs]

    def check(index, codec, ext, mode, device="cpu"):
        prior = set(out.iterdir())
        result = run(cli, source, out, str(index), device, mode)
        [file] = set(out.iterdir()) - prior
        tracks, duration = streams(file)
        video = tracks[0]
        verify(abs(duration-6) < .20, file)
        verify(file.suffix == "." + ext and video["codec_name"] == codec, file)
        if codec == "hevc" and ext in ("mov", "mp4"):
            verify(video.get("codec_tag_string") == "hvc1", file)
        if mode == "tracks":
            verify(len(tracks) == 4 and tracks[3]["codec_type"] == "subtitle", file)
            expected_audio = "opus" if ext == "webm" else "pcm_s24le" if codec == "prores" else "aac"
            verify(all(s["codec_name"] == expected_audio for s in tracks[1:3]), file)
        if mode in ("deep", "deep422"):
            verify(video["height"] == 240 and video["avg_frame_rate"] == "24/1", file)
            verify("10" in video["pix_fmt"] and video.get("color_space") == "bt709", file)
            if mode == "deep422":
                verify(video["pix_fmt"] == "yuv422p10le", file)
        if mode == "size":
            verify(.8e6 < file.stat().st_size < 1.2e6, "Unexpected size for fixture")
        if mode == "bitrate":
            verify(len(tracks) == 1, file)
        if mode == "4444":
            verify(video["pix_fmt"].startswith("yuv444"), file)
        if mode.startswith("quality="):
            estimated, low, high = map(int, result.split())
            # Sanity check for this one deterministic, moving test pattern.
            actual = file.stat().st_size
            verify(0 < low < estimated < high and low < actual < high, file)
            print(f"{mode} estimated={estimated} actual={actual} delta={estimated / actual - 1:+.1%}", flush=True)
            return estimated, actual
        print(f"{device:6} {mode:8} {codec:6} {ext:4} {video['pix_fmt']:14} {file.stat().st_size:9} B", flush=True)

    run(cli)
    # The bundled engine reads TS but does not mux it. Repeat a two-second
    # solid-blue fixture so that every segment restarts its timestamps.
    recording = gallery / "分段录制.ts"
    recording.write_bytes((ROOT / "tests/fixtures/blue-2s.mpegts").read_bytes() * 6)
    original = digest(recording)
    for mode in ("duration=12", "unknown", "underreported"):
        prior = set(out.iterdir())
        run(cli, recording, out, "0", "cpu", mode)
        [file] = set(out.iterdir()) - prior
        tracks, duration = streams(file)
        verify(len(tracks) == 1 and abs(duration-12) < .25, file)
    ts_queue = base / "TS 预览"
    ts_queue.mkdir()
    run(gui, ts_queue, "--ts", recording, "12")
    verify(digest(recording) == original, "Transport stream changed")
    print("TS duration, progress fallback and preview verified", flush=True)
    presets = [("h264", "mp4"), ("hevc", "mp4"), ("hevc", "mkv"), ("vp9", "webm"),
               ("av1", "webm"), ("prores", "mov"), ("h264", "mov")]
    for n, (codec, extension) in enumerate(presets):
        check(n, codec, extension, "tracks")
    for n in (0, 1, 3, 4):
        check(n, *presets[n], "deep")
    check(0, "h264", "mp4", "size")
    check(0, "h264", "mp4", "bitrate")
    check(1, "hevc", "mov", "mov")
    check(0, "h264", "mkv", "mkv")
    check(0, "h264", "mp4", "copy")
    check(5, "prores", "mov", "4444")
    sizes = [check(0, "h264", "mp4", f"quality={q}") for q in [34, 28, 22, 18, 14]]
    for lower, higher in zip(sizes, sizes[1:]):
        verify(lower[0] < higher[0] and lower[1] < higher[1], "Unexpected quality step order")
    if args.app:
        check_fallback(encoder, cli, source, out, run, check)
        if args.hardware:
            for index, mode in [(0, "tracks"), (1, "tracks"), (0, "size"), (0, "bitrate"),
                                (1, "deep"), (1, "deep422")]:
                check(index, *presets[index], mode, "videotoolbox")
    elif args.hardware:
        for device in ("nvenc", "qsv"):
            check(0, *presets[0], "size", device)
            check(1, *presets[1], "deep", device)
        check(4, *presets[4], "deep", "nvenc")
        # Audio can advance out_time_us before a device rejects the first video
        # frame. The minimum supported dimensions depend on the GPU and driver.
        tiny = gallery / "微型 含音频.mp4"
        ffmpeg("-f", "lavfi", "-i", "testsrc2=s=16x16:r=30:d=2",
               "-f", "lavfi", "-i", "sine=frequency=850:sample_rate=48000:duration=2",
               "-c:v", "libx264", "-c:a", "aac", tiny)
        original = digest(tiny)
        prior = set(out.iterdir())
        log = run(cli, tiny, out, "0", "auto", "tracks", diagnostics=True)
        [file] = set(out.iterdir()) - prior
        tracks, duration = streams(file)
        verify(abs(duration - 2) < .2 and [t["codec_name"] for t in tracks] == ["h264", "aac"], file)
        verify(tracks[0]["width"] == tracks[0]["height"] == 16 and b"h264_nvenc" in log, file)
        alternatives = (b"h264_qsv", b"h264_amf", b"libx264")
        if any(name in log for name in alternatives):
            prior = set(out.iterdir())
            log = run(cli, tiny, out, "0", "nvenc", "tracks", expected=1, diagnostics=True)
            verify(b"h264_nvenc" in log and not any(name in log for name in alternatives)
                   and set(out.iterdir()) == prior, "Manual NVENC retried or left partial files")
            print("16x16 with audio: automatic fallback and manual NVENC failure verified", flush=True)
        else:
            print("16x16 with audio: NVENC accepted input, skipping forced failure check", flush=True)
        verify(digest(tiny) == original, "Tiny input changed")
    run(gui, queue, *inputs)
    verify(before == [digest(p) for p in inputs] == [digest(queue / p.name) for p in inputs], "Source changed")
    outputs = [p for p in queue.iterdir() if p.suffix in (".mp4", ".mov", ".mkv") and not (gallery / p.name).exists()]
    verify(len(outputs) == 8 and not list(queue.glob(".orange-*")), "Unexpected queue output")
    for path in outputs:
        streams(path)
    print("PASS — originals unchanged, all outputs decoded", flush=True)


if __name__ == "__main__":
    main()
