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

使用上一步刚生成的干净便携目录。脚本会生成逐文件安装和卸载清单，在 `dist` 输出 `Orange-Encoder-0.5.2-windows-x64-setup.exe`。安装程序使用当前用户的开始菜单和卸载登记项。更新前先退出应用，选择原安装目录。

## 5. 验证交付文件

```powershell
python scripts/smoke.py --qt-root $prefix --portable dist/Orange-Encoder-0.5.2-windows-x64
```

脚本把便携包复制到临时中文路径，限制子进程的 PATH，加入测试程序和 Qt 离屏插件，再生成测试视频。结果及日志保存在控制台显示的目录。使用 `--out` 指定新的空目录。在支持 NVIDIA 和 Intel 硬编的电脑上追加 `--hardware` 可检查 H.264、H.265 以及 NVENC AV1。普通测试无需专用 GPU。完整使用场景和手工验收见 [TESTING.md](TESTING.md)。

## 6. 重建 Windows 发布源码包

v0.5.2 标签对应最初发布的 Mac 版本。请使用同一发布页的 `Orange-Encoder-0.5.2-windows-x64-sources.zip` 或其中 `REVISION.txt` 指向的 Git 提交来重建 Windows 版。在干净的 Git 工作区运行 `python scripts/package-sources.py` 可以归档当前提交。另加 `--upstream --sources <MSYS2 源码包目录> --ffmpeg <FFmpeg 源码包目录>` 可将 [sources.tsv](sources.tsv) 中的上游源码一并校验、归档。

Windows 使用 Qt 6.9 及以上版本的扩展客户区接口，并通过 DWM 设置窗框外观。较早的 Qt 保留标准标题栏。曲面采样在 Qt 的本地画面上完成，无需额外图形驱动或录屏权限。

## macOS

Apple 芯片版的依赖、构建、签名、DMG 打包和实机测试见 [macOS 构建说明](BUILD-MACOS.md)。
