#!/usr/bin/env bash
# SPDX-License-Identifier: GPL-3.0-only
# Run with MSYS2 UCRT64. Use an MSYS path without spaces for the scratch directory.
set -euo pipefail
export PATH="/ucrt64/bin:/usr/bin:$PATH"
export LC_ALL=C
archive="${1:?Pass the path to ffmpeg-9.1.tar.xz}"
root="${2:-/tmp/orange-engine}"
echo "1a4d394ae63d190a526cd052eb4415c156b5c5e2df37efab41a7de0b8fde2433  $archive" | sha256sum -c -
mkdir -p "$root"
root=$(cd "$root" && pwd)
if [[ ! -f "$root/ffmpeg-9.1/configure" ]]; then
  tar -xJf "$archive" -C "$root"
fi
cd "$root/ffmpeg-9.1"
# Preserve the /ucrt64 paths even when the MSYS installation itself contains spaces.
printf '%s\n' '#!/usr/bin/env bash' 'exec /ucrt64/bin/pkg-config --dont-define-prefix "$@"' > "$root/pkg-config"
chmod +x "$root/pkg-config"
if [[ ! -f ffbuild/config.mak || "${RECONFIGURE:-0}" == 1 ]]; then
  ./configure --prefix="$root/install" --pkg-config="$root/pkg-config" \
    --target-os=mingw32 --arch=x86_64 --enable-shared --disable-static \
    --enable-gpl --enable-version3 --disable-debug --disable-doc --disable-ffplay \
    --disable-network --disable-autodetect --disable-indevs --enable-indev=lavfi --disable-outdevs \
    --disable-protocols --enable-protocol=file,pipe,fd \
    --disable-encoders --enable-encoder=libx264,libx265,libvpx_vp9,libsvtav1,prores_ks \
    --enable-encoder=h264_nvenc,hevc_nvenc,av1_nvenc,h264_qsv,hevc_qsv,av1_qsv,h264_amf,hevc_amf,av1_amf \
    --enable-encoder=aac,libopus,flac,alac,pcm_s16le,pcm_s24le,movtext,srt,subrip,ass,webvtt \
    --enable-encoder=mjpeg,png,rawvideo,wrapped_avframe,ffv1 \
    --disable-muxers --enable-muxer=mp4,mov,matroska,webm,image2,image2pipe,null,rawvideo,srt,webvtt,wav \
    --enable-libx264 --enable-libx265 --enable-libvpx --enable-libsvtav1 --enable-libopus \
    --enable-libdav1d --enable-zlib --enable-ffnvcodec --enable-nvenc --enable-amf \
    --enable-libvpl --enable-d3d11va --enable-dxva2
fi
for encoder in LIBX264 LIBX265 LIBVPX_VP9 LIBSVTAV1 PRORES_KS MOVTEXT LIBOPUS AAC; do
  grep -q "^#define CONFIG_${encoder}_ENCODER 1$" config_components.h || {
    echo "Missing encoder: $encoder. Run again with RECONFIGURE=1." >&2
    exit 1
  }
done
make -j"${JOBS:-8}"
make install
"$root/install/bin/ffmpeg.exe" -hide_banner -version
