# 第三方组件与对应源码

Orange Encoder 自有源码采用 GNU GPL 第 3 版（`GPL-3.0-only`）。主程序通过 QProcess 启动独立的 FFmpeg 和 ffprobe 进程。发行包内各第三方组件保留原有版权及许可，文本见 `licenses`。项目仓库的 `third_party` 目录存放打包时额外需要补入的文件。

## macOS arm64

在应用的「关于 Orange Encoder」窗口点「查看许可」，即可打开 `Contents/Resources/licenses`。其中包括项目许可、下列库的许可与声明以及 [源码版本和 SHA-256 清单](sources-macos.tsv)。[构建步骤](BUILD-MACOS.md)说明了如何重建应用和引擎。项目源代码、构建脚本和下载清单也可从 [GitHub 发布页](https://github.com/ChocoOrange27/Orange-Encoder/releases) 取得。

- Qt 6.12.1 使用 Qt 官方的 macOS Qt Base 二进制包，保留 arm64 架构。Core、Gui、Widgets、Network 和 DBus 作为动态框架提供，插件包括 Cocoa、离屏、macOS 样式、JPEG、ICO 和 Secure Transport。Qt 许可及对应模块的第三方声明见 `qtbase`。可用自行构建的 ABI 兼容框架替换并重新签名。
- FFmpeg 9.1 启用 GPL 和 version3，关闭网络和非必要协议。独立的 ffmpeg 与 ffprobe 静态链接 x264、x265、libvpx、SVT-AV1、Opus 和 dav1d。VideoToolbox 等苹果系统框架由 macOS 提供。具体配置见源码中的 `scripts/build-engine-macos.sh`。
- pkgconf 用于编译期查找库。CMake、Ninja、Meson、aqtinstall 和 dmgbuild 仅用于开发和打包。

## Windows x64

在标题栏点「关于」，再点「查看第三方许可」，即可打开程序目录中的 `licenses` 文件夹。对话框中还会显示实际使用的 Qt 版本及 FFmpeg 和 ffprobe 的路径。

Windows 界面使用小米科技有限责任公司的 MiSans。嵌入版使用未经修改的 Regular、Medium 和 Demibold 三个字重，原始版权信息保留在字体中。字体适用[小米的 MiSans 许可协议](https://hyperos.mi.com/font-download/MiSans字体知识产权许可协议.pdf)，在安装目录的 `licenses/MiSans` 中也可阅读。小米允许[商用和软件内嵌](https://hyperos.mi.com/font/zh/faq/)，字体不按本项目的 GPL 许可授权，不得单独分发。代码仓库与源码 ZIP 均不包含字体文件。

| 组件 | 本次用途 | 材料 |
| --- | --- | --- |
| Qt 6.12.1 | 动态链接 Core、Gui、Widgets、Network，加载 qwindows、qico 和 Schannel | `qt6-base` 中的 GPL、LGPL、例外条款及 Qt 内置组件许可 |
| FFmpeg 9.1 | 本地媒体探测、缩略图、转码和封装 | `ffmpeg/LICENSE.md`、`COPYING.*` 与 `scripts/build-engine.sh` |
| x264、x265 | H.264 与 H.265 软件编码 | `x264/COPYING` 与 `x265/COPYING` |
| libvpx、SVT-AV1、dav1d、Opus | WebM、AV1 和音频支持 | `libvpx`、`svt-av1`、`dav1d`、`opus` 中的许可和专利声明 |
| oneVPL、nv-codec-headers、AMF headers | Intel、NVIDIA、AMD 硬件接口 | `libvpl`、`ffnvcodec-headers`、`amf-headers`。GPU 驱动由操作系统或用户提供 |
| ICU、FreeType、HarfBuzz、Graphite2、GLib、PCRE2 等 | 文本、图形及基础库 | `icu` 和各同名许可目录 |
| GCC 运行库、winpthreads 等 | UCRT64 运行支持 | `libgcc`、`libstdc++` 中的 GPL 和 GCC Runtime Library Exception，另见 `libwinpthread` |
| NSIS | 生成 Windows 安装程序 | `nsis/COPYING`，构建方式见 `docs/BUILD.md` |

### 取得 Windows 依赖的源码

- 当前源码的 [Windows 构建步骤](../docs/BUILD.md)及 [Windows 依赖清单](sources.tsv)。Windows 版的 Fluent 图标由系统字体或内置绘制代码提供，安装包不分发系统字体。
- [sources.tsv](sources.tsv) 列出组件、版本、直接源码下载地址及 SHA-256。预编译依赖另列 MSYS2 UCRT64 包文件名和包校验值。可在 [MSYS2 UCRT64 软件包目录](https://repo.msys2.org/mingw/ucrt64/) 查找相应文件。
- FFmpeg 使用原始 `ffmpeg-9.1.tar.xz`，没有本地源码补丁。构建启用 `--enable-gpl --enable-version3`，未启用 `--enable-nonfree`。不包含 ffplay，关闭网络和自动探测，仅编译所需的输出编码器与封装格式。DLL 和可执行文件来自同一次构建。参阅 [FFmpeg 许可说明](https://ffmpeg.org/legal.html)。
- Qt 及其他 UCRT64 库采用 MSYS2 发行包。`.src.tar.zst` 包含相应的构建配方和上游源文件或版本库快照。可在 UCRT64 中解包后查看各自的 `PKGBUILD`、补丁与配置，使用 `makepkg-mingw` 重建。Qt 库与插件以独立动态库提供，可使用 ABI 兼容的自编译版本替换。参阅 [Qt 开源许可说明](https://www.qt.io/development/open-source-lgpl-obligations)。
- [v0.8.1 的 Windows 源码包](https://github.com/ChocoOrange27/Orange-Encoder/releases/download/v0.8.1/Orange-Encoder-0.8.1-windows-x64-sources.zip)含本项目的构建脚本、源码、版本记录和上游下载清单。下载后可核对 [SHA256SUMS-windows.txt](https://github.com/ChocoOrange27/Orange-Encoder/releases/download/v0.8.1/SHA256SUMS-windows.txt)。Windows 的 HTTPS 更新使用既有 Qt 6.12.1 包内的 Network 和 Schannel 插件，TLS 与验签调用 Windows 系统接口，运行时无需另装 OpenSSL。
- 第三方源码请按 [sources.tsv](sources.tsv) 的 `source_url` 逐项下载。与 Windows v0.5.3 的清单相同，已下载的文件可以复用。将 FFmpeg 源码放入 `.tools/mingw-w64-ffmpeg`，其余归档放入 `.tools/sources`，在检出对应标签的 Git 仓库中运行 `python scripts/package-sources.py --upstream` 即可核验并生成含上游源码的归档。运行软件无需下载源码包。若另行分发编译包，请随附匹配的源码及构建材料，并核对相关许可及专利要求。
