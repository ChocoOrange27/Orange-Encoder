# Windows 构建与测试

项目使用 C++17、Qt 6 Widgets、CMake 和 Ninja。以下步骤在项目根目录执行。便携包的使用者不需要这些工具。

## 1. 准备编译器与库

在 [MSYS2](https://www.msys2.org/) 的 UCRT64 终端更新环境，按提示重新启动终端并完成更新。安装工具和库。

```bash
pacman -Syu
pacman -S --needed base-devel git diffutils tar xz make \
  mingw-w64-ucrt-x86_64-{gcc,binutils,qt6-base,cmake,ninja,pkgconf,nasm} \
  mingw-w64-ucrt-x86_64-{ffnvcodec-headers,amf-headers,libvpl,libx264,x265,libvpx,svt-av1,opus,dav1d,zlib}
```

另需 Windows 版 Python 3.11 或更新版本，脚本只用标准库。首版采用 GCC 16.2、Qt 6.12.1 与 FFmpeg 9.1。MSYS2 会滚动更新，可按 [sources.tsv](sources.tsv) 查找本次构建的确切库版本、归档名与 SHA-256。请保持工具链和所有库的 ABI 一致。

## 2. 构建精简引擎

从 [FFmpeg 发布目录](https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz) 取得 `ffmpeg-9.1.tar.xz`，或者使用配套源码包中的同名文件。在 UCRT64 终端运行下面的命令。第二个参数是新的工作目录，建议使用不含空格的 MSYS 路径。

```bash
JOBS=8 bash scripts/build-engine.sh /path/to/ffmpeg-9.1.tar.xz /tmp/orange-engine
```

脚本会校验源文件、配置、编译并安装到 `/tmp/orange-engine/install/bin`。如果更改了配置参数，可设置 `RECONFIGURE=1`，或换用新的工作目录。可用 `cygpath -w /tmp/orange-engine/install/bin` 确认 Windows 下的实际位置。

## 3. 编译应用并生成便携包

切换到 PowerShell，下面假定 MSYS2 安装在 `C:\msys64`。如实际路径不同，请修改前两行。也可将 `python` 换成 Windows Python 的完整路径。

```powershell
$prefix = 'C:\msys64\ucrt64'
$engine = 'C:\msys64\tmp\orange-engine\install\bin'
$env:PATH = "$prefix\bin;$env:PATH"
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release "-DCMAKE_PREFIX_PATH=$prefix" -DBUILD_TESTING=ON
cmake --build build --parallel 6
ctest --test-dir build --output-on-failure
python scripts/package.py --qt-root $prefix --engine $engine
```

打包器在 `dist` 生成新的目录和 ZIP。已存在的目标不会被覆盖，重打包可用 `--out dist/another-build`。它用 `objdump` 分别追踪 GUI 和 FFmpeg 的 DLL 依赖，并复制 Windows 平台插件、图标插件及许可。使用未打包的开发版本时，可将已打包的 `engine` 文件夹复制到 `build`，并设置 `$env:QT_PLUGIN_PATH = "$prefix\share\qt6\plugins"`。在没有专用引擎目录或便携配置的开发环境中才会查找系统 PATH。

## 4. 创建安装包

本次使用 MSYS2 UCRT64 版 NSIS 3.13-2，目标为 `amd64-unicode`。在 UCRT64 终端运行 `pacman -S --needed mingw-w64-ucrt-x86_64-nsis`。然后在项目根目录用 PowerShell 执行下面的命令。

```powershell
python scripts/installer.py --makensis "$prefix\bin\makensis.exe"
```

使用上一步刚生成的干净便携目录。脚本会生成逐文件安装和卸载清单，在 `dist` 输出 `Orange-Encoder-0.4.1-windows-x64-setup.exe`。安装程序使用当前用户的开始菜单和卸载登记项。更新前先退出应用，选择原安装目录。

## 5. 验证交付文件

```powershell
python scripts/smoke.py --qt-root $prefix --portable dist/Orange-Encoder-0.4.1-windows-x64
```

脚本把便携包复制到临时中文路径，限制子进程的 PATH，加入测试程序和 Qt 离屏插件，再生成测试视频。结果及日志保存在控制台显示的目录。使用 `--out` 指定新的空目录。在支持 NVIDIA 和 Intel 硬编的电脑上追加 `--hardware` 可检查 H.264、H.265 以及 NVENC AV1。普通测试无需专用 GPU。完整使用场景和手工验收见 [TESTING.md](TESTING.md)。

## macOS 移植入口

`orange_core` 封装探测、转码命令和异步执行，`orange_widgets` 负责界面与串行队列。核心使用参数列表启动进程，避免 shell 路径转义。macOS 下 CMake 创建应用包，`src/media.cpp` 查找 `Contents/Resources/engine`，`src/encode.cpp` 提供 VideoToolbox 候选项。移植时还需准备对应架构的 FFmpeg 构建，验证编码选项，使用 Qt 的 macOS 部署工具处理依赖，完成应用签名、公证与实机测试。Windows 打包脚本仅用于 UCRT64。
