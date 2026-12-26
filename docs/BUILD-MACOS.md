# 在 Apple 芯片 Mac 上构建 Orange Encoder

发布包面向 macOS 14.4 及以上的 arm64 机器，最低版本与 Qt 6.12.1 的官方框架一致。最终用户只需下载 [DMG](https://github.com/ChocoOrange27/Orange-Encoder/releases/tag/v0.6.0)。下文用于从源码构建，命令均在仓库根目录运行。

## 准备环境

需要 Xcode Command Line Tools（包含 Clang 和 Swift）、Python 3.9 及以上。可用 `xcode-select --install` 安装命令行工具。以下命令将其他依赖放在项目内。首次获取依赖需要网络。

发布版使用 macOS 27.2 SDK。AppKit 玻璃层由 Objective-C++ 实现，编译时有 macOS 26 SDK 即可启用原生材质。macOS 27 SDK 增加了交互反馈接口。运行时按系统版本选择可用功能，部署目标仍为 14.4。旧 SDK 或离屏插件会使用 Qt 绘制的玻璃。共享材质与折射计算在 `src/material.cpp`，本地背景在 `src/landscape.cpp`，原生层在 `src/macglass.mm`。

```bash
python3 -m venv .tools/venv
source .tools/venv/bin/activate
python -m pip install cmake==3.31.10 ninja==1.13.2 meson==1.11.2 aqtinstall==3.3.0 dmgbuild==1.6.5
aqt install-qt mac desktop 6.12.1 clang_64 --archives qtbase -O .tools/Qt
export CMAKE_PREFIX_PATH="$PWD/.tools/Qt/6.12.1/macos"
```

## 构建离线引擎

```bash
JOBS=6 bash scripts/build-engine-macos.sh
```

脚本按 [sources-macos.tsv](sources-macos.tsv) 下载并校验源码，解包到 `.work/engine`，静态编译编码库和 FFmpeg 9.1，生成 `install/bin/ffmpeg` 与 `install/bin/ffprobe`。包含用于导出 8/10 位 HEVC 的两种 x265 构建。Qt Base 源码用于收集第三方许可。引擎仅启用 file、pipe 和 fd 协议。

前两个参数分别是独立工作目录与源码归档目录。默认使用 `.work/engine` 和 `.work/sources`。工作目录路径请勿含空格。如果仓库路径中有空格，可用 `bash scripts/build-engine-macos.sh /tmp/orange-engine`，并在打包时指定 `--engine /tmp/orange-engine`。重复构建复用已完成的依赖。更改 FFmpeg 配置时设置 `RECONFIGURE=1`，更换源码或工具链时使用全新工作目录。

## 构建和打包

```bash
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DBUILD_TESTING=ON \
  -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=14.4
cmake --build build --parallel 6
ctest --test-dir build --output-on-failure
python scripts/package-macos.py --qt-root "$CMAKE_PREFIX_PATH"
```

CMake 用 Swift 和 iconutil 生成应用图标及磁盘映像背景。打包器复制 Release 应用，部署 Qt 框架与插件，复制两个引擎程序到 `Contents/Helpers/engine`，检查架构、动态库依赖与最低系统版本，依次签名所需组件和应用。它用 dmgbuild 创建可拖入「应用程序」的磁盘映像，并运行 `hdiutil verify`。

默认在 `dist` 生成 `Orange Encoder.app`、DMG 和 `SHA256SUMS.txt`。已有同名应用或映像时，请用 `--out dist/another-build` 指定新目录。仅构建应用可加 `--no-dmg`。默认签名为 ad hoc，未公证。有相应证书的维护者可用 `--identity "Developer ID Application: …"` 签名应用，并另行办理公证。

软件内检查更新使用 Qt Network 和系统 TLS。发布前确认应用带有 `Contents/Frameworks/QtNetwork.framework` 和 `Contents/PlugIns/tls/libqsecuretransportbackend.dylib`，再按[更新包签名说明](UPDATES.md)签署最终的 DMG。

## 验证

```bash
python scripts/smoke.py --app "dist/Orange Encoder.app" --hardware --cocoa
(cd dist && shasum -a 256 -c SHA256SUMS.txt)
```

测试程序先校验应用副本的签名，再向副本添加测试程序，使用仅含系统路径的 PATH 生成测试片、转码、校验并完整解码。通过临时故障模拟分别检查自动回退与手动指定设备的行为。测试会输出临时目录位置，保留日志、样片和界面截图。省略 `--cocoa` 可改用离屏插件。硬件测试需要能使用 VideoToolbox 的本地会话。

`--cocoa` 会在深色、浅色和紧凑窗口下检查原生玻璃层。常规测试截图来自 Qt 离屏绘制，只能用于检查布局和备用材质。检查实际折射时请观察 macOS 合成后的窗口。

发布前另将 DMG 挂载为只读，把应用拖到临时目录，验证 `codesign --verify --deep --strict`、启动、从访达打开视频和退出。测试记录见 [TESTING.md](TESTING.md)。
