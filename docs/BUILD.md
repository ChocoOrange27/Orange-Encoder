# Windows 构建与测试

项目使用 C++17、Qt 6 Widgets 和 Network、CMake 和 Ninja。以下步骤在项目根目录执行。便携包的使用者不需要这些工具。

## 一键构建和发布

在 Windows 发布账户执行 `py -3 -X utf8 scripts/release-windows.py --publish --hardware`。也可以双击 `scripts\release-windows.cmd`，该入口会实际推送和发布，省略需要两种 GPU 的扩展测试。只测试本地构建请运行 `py -3 -X utf8 scripts/release-windows.py`。默认流程仅测试新版本，包括离线测试、Windows 原生窗口、打包和签名校验。发布后核对 GitHub 上的正式版、标签和附件摘要。覆盖安装测试与发布后的完整下载验证（`--verify-online`）按需执行，详见[独立发布步骤](UPDATES.md#windows-独立发布)。普通开发构建无需私钥，可按下列分步命令执行。

如果 PATH 中没有 Git，脚本也会查找项目内的便携 Git（`.tools/git/cmd/git.exe`）。编译工具链优先使用项目内的 `.tools/msys64`，否则使用 `C:\msys64`。可传 `--msys`、`--engine`、`--makensis` 和 `--jobs` 指定路径及并行数。自动构建引擎时，从 `.tools/mingw-w64-ffmpeg/ffmpeg-9.1.tar.xz` 校验并构建到 MSYS2 的 `/oe-final/install/bin`，已有引擎可用 `--rebuild-engine` 重新配置构建。应用构建放在 `build-win`，测试结果放在 `.work`。最终文件位于 `dist/v版本号/`。脚本拒绝覆盖已有输出。

## 1. 准备编译器与库

如需在 Windows 软件内嵌 MiSans，先阅读[小米的字体许可](https://hyperos.mi.com/font/zh/download/)，同意后在配置 CMake 前运行 `py -3 -X utf8 scripts/fetch-misans.py`。脚本从小米官网下载并核对原包、三份静态字体及协议的 SHA-256，缓存在 `.tools/misans`。下载后重新运行 CMake 配置和构建。程序只在本进程注册字体，不修改系统字体。没有缓存时构建仍可使用本机的 MiSans 或系统后备字体。

在 [MSYS2](https://www.msys2.org/) 的 UCRT64 终端更新环境，按提示重新启动终端并完成更新。安装工具和库。

```bash
pacman -Syu
pacman -S --needed base-devel git diffutils tar xz make \
  mingw-w64-ucrt-x86_64-{gcc,binutils,qt6-base,cmake,ninja,pkgconf,nasm} \
  mingw-w64-ucrt-x86_64-{ffnvcodec-headers,amf-headers,libvpl,libx264,x265,libvpx,svt-av1,opus,dav1d,zlib}
```

另需 Windows 版 Python 3.11 或更新版本，脚本只用标准库。首版采用 GCC 16.2、Qt 6.12.1 与 FFmpeg 9.1。MSYS2 会滚动更新，可按 [sources.tsv](sources.tsv) 查找本次构建的确切库版本、归档名与 SHA-256。请保持工具链和所有库的 ABI 一致。

## 2. 构建精简引擎

从 [FFmpeg 发布目录](https://ffmpeg.org/releases/ffmpeg-9.1.tar.xz) 取得 `ffmpeg-9.1.tar.xz`，或者使用含上游依赖的源码归档中 `upstream` 目录下的同名文件。在 UCRT64 终端运行下面的命令。第二个参数是新的工作目录，建议使用不含空格的 MSYS 路径。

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

打包器在 `dist` 生成新的目录和 ZIP。已存在的目标不会被覆盖，重打包可用 `--out dist/another-build`。它用 `objdump` 分别追踪 GUI 和 FFmpeg 的 DLL 依赖，并复制 Windows 平台插件、图标插件、Schannel TLS 插件及许可。请确认便携目录中有 `Qt6Network.dll` 和 `plugins\tls\qschannelbackend.dll`，以便通过 HTTPS 获取更新。使用未打包的开发版本时，可将已打包的 `engine` 文件夹复制到 `build`，并设置 `$env:QT_PLUGIN_PATH = "$prefix\share\qt6\plugins"`。在没有专用引擎目录或便携配置的开发环境中才会查找系统 PATH。

## 4. 创建安装包

本次使用 MSYS2 UCRT64 版 NSIS 3.13-2，目标为 `amd64-unicode`。在 UCRT64 终端运行 `pacman -S --needed mingw-w64-ucrt-x86_64-nsis`。然后在项目根目录用 PowerShell 执行下面的命令。

```powershell
python scripts/installer.py --makensis "$prefix\bin\makensis.exe"
```

使用上一步刚生成的干净便携目录。脚本会生成逐文件安装和卸载清单，在 `dist` 输出 `Orange-Encoder-0.8.1-windows-x64-setup.exe`。版本号取自 CMake。发布前请按[更新包签名说明](UPDATES.md)为安装程序和便携 ZIP 分别生成同名的 `.sig` 文件。

从旧版手动升级时，退出应用后直接运行新版安装程序，保留原安装目录即可。使用软件内更新时，安装版在用户确认后以 `/UPDATE` 启动安装程序，跳过目录选择。安装程序核对当前用户的安装登记、主程序和卸载程序，等待旧进程释放文件后再写入。安装完成可勾选启动新版。便携版使用 ZIP，解压到新目录即可，不改动安装版。

## 5. 验证交付文件

```powershell
$trial = Join-Path $PWD ".work\smoke-$([guid]::NewGuid())"
python scripts/smoke.py --qt-root $prefix --portable dist/Orange-Encoder-0.8.1-windows-x64 --out $trial
```

脚本把便携包复制到临时中文路径，限制子进程的 PATH，加入测试程序和 Qt 离屏插件，再生成测试视频。结果及日志保存在控制台显示的目录。使用 `--out` 指定新的空目录。在支持 NVIDIA 和 Intel 硬编的电脑上追加 `--hardware` 可检查 H.264、H.265 以及 NVENC AV1。普通测试无需专用 GPU。完整使用场景和手工验收见 [TESTING.md](TESTING.md)。

### 检查覆盖更新

默认构建不安装旧版。若需检查覆盖更新，在新构建时加 `--test-upgrade` 自动选取旧安装包，或用 `--previous PATH` 指定旧安装包。脚本会向 `tests/windows-installer.py` 传入旧版和新版安装程序、新版便携目录以及 `orange_winupdate_tests.exe`。测试在临时中文路径登记安装，验证应用启动、文件被占用时旧版不变、引擎释放后原地更新、用户文件保留以及卸载清理。探针在独立的设置目录中测试安装版和便携版识别、真实签名包的下载检查、转码忙时的保护以及安装前再次校验。Windows 系统安全提示取决于本机策略。

手工复测时，在 Windows 测试账户中将上一版安装到带空格和中文的路径，切换主题并在目录内放一个不与程序文件同名的测试文件。保持旧版运行，用 PowerShell 执行 `& .\dist\Orange-Encoder-0.8.1-windows-x64-setup.exe /UPDATE`。等待提示后取消，确认旧版和测试文件完好。关闭旧版再运行同一命令，确认自动使用原路径、主题和测试文件保留，开始菜单和「已安装的应用」各有一个条目，版本号正确。卸载后测试文件应保留，此时再运行 `/UPDATE` 应提示找不到原安装目录。

验证应用内检查时，请分别从安装目录和便携目录启动，确认 HTTPS 请求可用、对应包类型正确。测试期间从 PATH 移除 MSYS2，并清除 `QT_PLUGIN_PATH`，避免开发环境掩盖遗漏的插件。

### 复查 Windows 标题栏、主题和下拉菜单

离屏测试完成后，在同一 PowerShell 窗口中使用刚生成的样片和原生 Windows 平台插件再运行一次。每次运行使用新的空目录。

```powershell
$native = New-Item -ItemType Directory -Path "$trial\native-$([guid]::NewGuid())"
$clips = Join-Path $trial '样片 01'
& "$trial\离线测试 环境\orange_ui_tests.exe" -platform windows $native.FullName "$clips\海岸线 多轨.mkv" "$clips\晨光.mov" "$clips\竖屏无声.mp4"
if ($LASTEXITCODE -ne 0) { throw 'Windows 原生界面测试失败' }
$frame = Join-Path $trial "frame-$([guid]::NewGuid())"
Copy-Item -LiteralPath 'build\orange_winframe_tests.exe' -Destination "$trial\离线测试 环境"
& "$trial\离线测试 环境\orange_winframe_tests.exe" -platform windows $frame "$clips\海岸线 多轨.mkv" "$clips\晨光.mov" "$clips\竖屏无声.mp4"
if ($LASTEXITCODE -ne 0) { throw 'Windows 标题栏测试失败' }
```

界面测试读取主窗口的 DWM 背景类型，检查预设、队列和专业参数菜单的透明通道及窗口样式。标题栏测试使用真实的非激活窗口，检查系统窗口按钮和应用按钮的命中区域、反复切换主题、最大化及还原。连接不同缩放比例的显示器时，还会跨屏检查。测试通过 `PrintWindow` 仅保存本应用窗口的图像。上例在空输出目录参数后传入三段样片，额外检查已导入视频的队列并保存 `queue.png`。省略样片路径即可复查空队列。

手工验收可对照[界面实现说明](windows-fluent-ui-implementation.md)和[验收步骤](TESTING.md)，在 125% 缩放下启动便携目录中的 `OrangeEncoder.exe`，切换深浅色，打开菜单观察圆角和阴影。

## 6. 重建 Windows 发布源码包

本次 Windows 版对应 [v0.8.1 标签](https://github.com/ChocoOrange27/Orange-Encoder/tree/v0.8.1)。也可从[发布页](https://github.com/ChocoOrange27/Orange-Encoder/releases/tag/v0.8.1)下载 `Orange-Encoder-0.8.1-windows-x64-sources.zip`，其中 `REVISION.txt` 记录具体提交。核验下载文件时，将 PowerShell 的 `Get-FileHash -Algorithm SHA256` 结果与同页 `SHA256SUMS-windows.txt` 中对应的安装版、便携 ZIP 或源码 ZIP 条目比对。

在干净的 Git 工作区运行 `python scripts/package-sources.py` 可以归档当前提交。另加 `--upstream --sources <MSYS2 源码包目录> --ffmpeg <FFmpeg 源码包目录>` 可将 [sources.tsv](sources.tsv) 中的上游源码一并校验、归档。重建旧版 Windows v0.5.2 时，请使用该发布页的 Windows 专用源码 ZIP。原 v0.5.2 标签对应 Mac 版。

Windows 版使用 Qt Widgets 实现 Fluent 控件和菜单。在 Windows 11 22H2 及以上且启用桌面合成时，主窗口按 [DWM 自定义窗口边框](https://learn.microsoft.com/en-us/windows/win32/dwm/customframe) 的方式扩展顶部客户区，保留系统窗口按钮，并通过 [DWM 系统背景接口](https://learn.microsoft.com/en-us/windows/win32/api/dwmapi/ne-dwmapi-dwm_systembackdrop_type) 请求 Mica。其余环境保留标准标题栏。山水插画只在欢迎页显示。导入后，每个视频使用一张独立卡片，多个输出版本共用同一张卡片。Acrylic 菜单只采样应用自身的控件。关闭透明效果或启用高对比度时使用实色面板。主题过渡尊重系统动画偏好。

## macOS

Apple 芯片版的依赖、构建、签名、DMG 打包和实机测试见 [macOS 构建说明](BUILD-MACOS.md)。
