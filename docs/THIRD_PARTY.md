# 第三方组件与对应源码

Orange Encoder 自有源码采用 GNU GPL 第 3 版（`GPL-3.0-only`）。主程序通过 QProcess 启动独立的 FFmpeg 和 ffprobe 进程。便携包内各第三方组件保留原有版权及许可，文本见 `licenses`。项目仓库的 `third_party` 目录存放打包时额外需要补入的文件。

| 组件 | 本次用途 | 材料 |
| --- | --- | --- |
| Qt 6.12.1 | 动态链接 Core、Gui、Widgets，加载 qwindows 与 qico | `qt6-base` 中的 GPL、LGPL、例外条款及 Qt 内置组件许可 |
| FFmpeg 9.1 | 本地媒体探测、缩略图、转码和封装 | `ffmpeg/LICENSE.md`、`COPYING.*` 与 `scripts/build-engine.sh` |
| x264、x265 | H.264 与 H.265 软件编码 | `x264/COPYING` 与 `x265/COPYING` |
| libvpx、SVT-AV1、dav1d、Opus | WebM、AV1 和音频支持 | `libvpx`、`svt-av1`、`dav1d`、`opus` 中的许可和专利声明 |
| oneVPL、nv-codec-headers、AMF headers | Intel、NVIDIA、AMD 硬件接口 | `libvpl`、`ffnvcodec-headers`、`amf-headers`。GPU 驱动由操作系统或用户提供 |
| ICU、FreeType、HarfBuzz、Graphite2、GLib、PCRE2 等 | 文本、图形及基础库 | `icu` 和各同名许可目录 |
| GCC 运行库、winpthreads 等 | UCRT64 运行支持 | `libgcc`、`libstdc++` 中的 GPL 和 GCC Runtime Library Exception，另见 `libwinpthread` |
| NSIS | 生成 Windows 安装程序 | `nsis/COPYING`，构建方式见 `docs/BUILD.md` |

## 取得本次构建的源码

- [Orange Encoder 源码与构建脚本](https://github.com/ChocoOrange27/Orange-Encoder) 和 [Windows 构建步骤](https://github.com/ChocoOrange27/Orange-Encoder/blob/main/docs/BUILD.md)。
- [sources.tsv](sources.tsv) 列出组件、版本、直接源码下载地址及 SHA-256。预编译依赖另列 MSYS2 UCRT64 包文件名和包校验值。可在 [MSYS2 UCRT64 软件包目录](https://repo.msys2.org/mingw/ucrt64/) 查找相应文件。
- FFmpeg 使用原始 `ffmpeg-9.1.tar.xz`，没有本地源码补丁。构建启用 `--enable-gpl --enable-version3`，未启用 `--enable-nonfree`。不包含 ffplay，关闭网络和自动探测，仅编译所需的输出编码器与封装格式。DLL 和可执行文件来自同一次构建。参阅 [FFmpeg 许可说明](https://ffmpeg.org/legal.html)。
- Qt 及其他 UCRT64 库采用 MSYS2 发行包。`.src.tar.zst` 包含相应的构建配方和上游源文件或版本库快照。可在 UCRT64 中解包后查看各自的 `PKGBUILD`、补丁与配置，使用 `makepkg-mingw` 重建。Qt 库与插件以独立动态库提供，可使用 ABI 兼容的自编译版本替换。参阅 [Qt 开源许可说明](https://www.qt.io/development/open-source-lgpl-obligations)。
- 本地交付另有 `Orange-Encoder-0.4.1-sources.zip`，包含本项目源码及上述源码归档。运行软件无需下载或解压源码包。若另行分发编译包，请随附匹配的源码及构建材料，并核对相关许可及专利要求。
