#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Build a local-only Apple Silicon engine. No runtime dependency on Homebrew.
set -euo pipefail
export LC_ALL=C MACOSX_DEPLOYMENT_TARGET=14.4
[[ "$(uname -sm)" == "Darwin arm64" ]] || { echo "Requires Apple Silicon" >&2; exit 1; }
project=$(cd "$(dirname "$0")/.." && pwd)
mkdir -p "${1:-$project/.work/engine}" "${2:-$project/.work/sources}"
root=$(cd "${1:-$project/.work/engine}" && pwd)
archives=$(cd "${2:-$project/.work/sources}" && pwd)
[[ "$root" != *" "* ]] || { echo "Use a scratch path without spaces" >&2; exit 1; }
prefix="$root/install"
export PATH="$prefix/bin:$PATH" PKG_CONFIG_LIBDIR="$prefix/lib/pkgconfig" PKG_CONFIG_PATH=
# pkgconf otherwise strips its own prefix, even though Clang doesn't search it.
export PKG_CONFIG_ALLOW_SYSTEM_CFLAGS=1 PKG_CONFIG_ALLOW_SYSTEM_LIBS=1
export CC=clang CXX=clang++
jobs=${JOBS:-6}
cd "$root"

while IFS=$'\t' read -r name version url hash; do
    [[ "$name" != component ]] || continue
    file="$archives/${url##*/}"
    if [[ ! -f "$file" ]]; then
        curl -fL --retry 3 "$url" -o "$file.part"
        mv "$file.part" "$file"
    fi
    printf '%s  %s\n' "$hash" "$file" | shasum -a 256 -c -
    if [[ ! -e "$name/.extracted-$hash" ]]; then
        mkdir "$name"
        tar -xf "$file" --strip-components=1 -C "$name"
        touch "$name/.extracted-$hash"
    fi
done < "$project/docs/sources-macos.tsv"

# Stop on any failed dependency. Preserve completed builds on reruns.
build_component() {
    local name="$1"
    shift
    if [[ ! -f "$root/.$name-built" ]]; then
        echo "Building $name"
        (cd "$name"; "$@")
        touch "$root/.$name-built"
    fi
}
make_install() {
    ./configure --prefix="$prefix" "$@"
    make -j"$jobs"
    make install
}
build_component pkgconf make_install --disable-shared --enable-static
ln -sf pkgconf "$prefix/bin/pkg-config"
build_component x264 make_install --enable-static --disable-cli --bit-depth=all
build_x265() {
    local flags=(-G Ninja -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_BUILD_TYPE=Release
                 -DENABLE_SHARED=OFF -DENABLE_CLI=OFF)
    cmake -S source -B main10 "${flags[@]}" -DHIGH_BIT_DEPTH=ON -DEXPORT_C_API=OFF
    cmake --build main10 --parallel "$jobs"
    # x265 only compiles its 10-bit API dispatcher if EXTRA_LIB is also set.
    cmake -S source -B main8 "${flags[@]}" -DLINKED_10BIT=ON -DEXTRA_LIB="$PWD/main10/libx265.a"
    cmake --build main8 --parallel "$jobs"
    cmake --install main8
    libtool -static -o "$prefix/lib/libx265.a" main8/libx265.a main10/libx265.a
}
build_component x265 build_x265
build_component libvpx make_install --target=arm64-darwin23-gcc --enable-vp9-highbitdepth \
    --disable-examples --disable-tools --disable-docs --disable-unit-tests --disable-shared
build_component opus make_install --disable-shared --disable-doc --disable-extra-programs
build_dav1d() {
    meson setup build --prefix="$prefix" --default-library=static --buildtype=release \
        -Denable_tools=false -Denable_tests=false
    meson compile -C build -j "$jobs"
    meson install -C build
}
build_component dav1d build_dav1d
build_svt() {
    cmake -S . -B static -G Ninja -DCMAKE_INSTALL_PREFIX="$prefix" -DCMAKE_BUILD_TYPE=Release \
        -DBUILD_SHARED_LIBS=OFF -DBUILD_APPS=OFF -DSVT_AV1_LTO=OFF -DEXCLUDE_HASH=ON
    cmake --build static --parallel "$jobs"
    cmake --install static
}
build_component svt-av1 build_svt

cd ffmpeg
if [[ ! -e ffbuild/config.mak || "${RECONFIGURE:-0}" == 1 ]]; then
    ./configure --prefix=/ --enable-static --disable-shared --pkg-config-flags=--static \
        --extra-libs=-lc++ --enable-gpl --enable-version3 --disable-debug --disable-doc --disable-ffplay \
        --disable-network --disable-autodetect --disable-indevs --enable-indev=lavfi --disable-outdevs \
        --disable-protocols --enable-protocol=file,pipe,fd \
        --disable-encoders --enable-encoder=libx264,libx265,libvpx_vp9,libsvtav1,prores_ks \
        --enable-encoder=h264_videotoolbox,hevc_videotoolbox --enable-videotoolbox \
        --enable-encoder=aac,libopus,flac,alac,pcm_s16le,pcm_s24le,movtext,srt,subrip,ass,webvtt \
        --enable-encoder=mjpeg,png,rawvideo,wrapped_avframe,ffv1 \
        --disable-muxers --enable-muxer=mp4,mov,matroska,webm,image2,image2pipe,null,rawvideo,srt,webvtt,wav \
        --enable-libx264 --enable-libx265 --enable-libvpx --enable-libsvtav1 --enable-libopus \
        --enable-libdav1d --enable-zlib
fi
for codec in LIBX264 LIBX265 LIBVPX_VP9 LIBSVTAV1 PRORES_KS MOVTEXT LIBOPUS AAC H264_VIDEOTOOLBOX HEVC_VIDEOTOOLBOX; do
    grep -q "^#define CONFIG_${codec}_ENCODER 1$" config_components.h || {
        echo "Missing encoder: $codec" >&2
        exit 1
    }
done
# FFmpeg's Makefiles do not track external static archives on incremental builds.
if [[ -f ffmpeg && -f libavcodec/libavcodec.a && "$prefix/lib/libx265.a" -nt ffmpeg ]]; then
    make -j"$jobs" -W libavcodec/libavcodec.a
else
    make -j"$jobs"
fi
make DESTDIR="$prefix" install
"$prefix/bin/ffmpeg" -hide_banner -h encoder=libx265 | grep 'Supported pixel formats:.*yuv420p10le'
"$prefix/bin/ffmpeg" -hide_banner -version
"$prefix/bin/ffprobe" -hide_banner -version
