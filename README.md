# Orange Encoder

轻量的本地视频转码与压缩工具。macOS 和 Windows 版均内置 FFmpeg 和 ffprobe，无需另装编解码器，可离线使用。界面使用 C++17 和 Qt 6 Widgets，默认依次处理每个输出，退出后不留托盘服务。

**Windows v0.9.1**　修复部分 TS 录制文件只显示几秒、体积估算失准和进度过早到达 99% 的问题。改进时间戳跳变时的缩略图和画质对比。[查看更新说明](docs/releases/v0.9.1-windows.md)

![Windows v0.9.0 转码中追加新任务与底部并发设置](docs/windows-parallel-append.png)

**[UGOS Pro 0.1.9.0001 预发布版](https://github.com/ChocoOrange27/Orange-Encoder/releases/tag/ugos-v0.1.9.0001)**　面向绿联 DXP4800 开发测试。支持手动画质对比、试编码校准、按视频编码命名和可选的 2 至 3 条并发转码。默认用 CPU，H.264 和 H.265 可选 Intel 核显。[安装与测试](ugos/安装与测试.md) · [构建说明](ugos/README.md)

## 已发布的安装包

| 系统 | 下载 | 安装 |
| --- | --- | --- |
| UGOS Pro 1.20.0 及以上，amd64 | [0.1.9.0001 UPK](https://github.com/ChocoOrange27/Orange-Encoder/releases/download/ugos-v0.1.9.0001/amd64_nasync_com.personal.chocoorange27.orangeencoder_0.1.9.0001.upk) | 需开发测试授权。在应用中心手动安装，升级前请等待队列空闲 |
| macOS 14.4 及以上，Apple 芯片（M 系列） | [v0.6.0 DMG](https://github.com/ChocoOrange27/Orange-Encoder/releases/download/v0.6.0/Orange-Encoder-0.6.0-macos-arm64.dmg) | 打开磁盘映像，将 Orange Encoder 拖到「应用程序」，已有旧版时选择「替换」 |
| Windows x64 | [v0.9.1 安装版](https://github.com/ChocoOrange27/Orange-Encoder/releases/download/v0.9.1/Orange-Encoder-0.9.1-windows-x64-setup.exe) · [便携版](https://github.com/ChocoOrange27/Orange-Encoder/releases/download/v0.9.1/Orange-Encoder-0.9.1-windows-x64.zip) | 运行安装程序，或完整解压 ZIP |

**Windows v0.6.1、v0.7.0、v0.7.1、v0.7.2、v0.8.0、v0.8.1 和 v0.9.0 均可直接升级到 v0.9.1。** 点击右上角「检查更新」→「下载更新」。v0.6.1 和 v0.7.0 使用单路下载，从 v0.7.1 起可选最多 32 路并行下载。安装版在完成队列任务后点击「退出并更新」，按提示即可在原目录升级，无需卸载。便携版点击「保存 ZIP」，再完整解压到新目录。v0.5.3 或更早的版本请退出后手动运行上表的安装程序。[查看 v0.9.1 说明](https://github.com/ChocoOrange27/Orange-Encoder/releases/tag/v0.9.1)

Windows 与 macOS 使用各自的密钥签署更新包。手动下载可核对 [Windows 校验清单](https://github.com/ChocoOrange27/Orange-Encoder/releases/download/v0.9.1/SHA256SUMS-windows.txt)或 [Mac 校验清单](https://github.com/ChocoOrange27/Orange-Encoder/releases/download/v0.6.0/SHA256SUMS.txt)。独立签名文件分别为 [安装版 .sig](https://github.com/ChocoOrange27/Orange-Encoder/releases/download/v0.9.1/Orange-Encoder-0.9.1-windows-x64-setup.exe.sig)、[便携版 .sig](https://github.com/ChocoOrange27/Orange-Encoder/releases/download/v0.9.1/Orange-Encoder-0.9.1-windows-x64.zip.sig) 和 [DMG .sig](https://github.com/ChocoOrange27/Orange-Encoder/releases/download/v0.6.0/Orange-Encoder-0.6.0-macos-arm64.dmg.sig)。

Windows 安装程序未使用 Authenticode 证书，系统可能提示发布者未知。Mac 版采用本地 ad hoc 签名，未经 Apple Developer ID 签名和公证。如果 macOS 首次打开时阻止启动，请先确认来源和校验值，再按 [Apple 的说明](https://support.apple.com/zh-cn/guide/mac-help/mh40616/mac)在「系统设置 → 隐私与安全性」中为此应用选择「仍要打开」。

首次启动使用深色模式。点右上角的太阳或月亮随时切换，程序会在当前用户的配置目录记住选择。切换外观不会改变转码参数或中断队列。

## 软件内更新

Windows v0.6.1 和 Mac v0.6.0 起提供软件内更新。两端独立发版，应用只查找适用于当前系统和安装方式的正式版。

在右上角点 **检查更新**，也可在弹窗勾选「启动时自动检查更新」。默认关闭，打开后每 24 小时最多自动检查一次，发现新版会在右上角提示。检查通过 GitHub 查询正式发布的安装包，不上传文件名、视频或转码参数。离线时仍可照常转码。

- 点「下载更新」后可以关闭弹窗继续工作。软件会校验发布签名和 SHA-256。安装需要再次确认，导入或转码期间不会重启。请先处理完需要保留的队列，重启后队列会清空，已导出的文件和外观偏好会保留。
- **Windows 安装版** 点「退出并更新」，安装程序会在原路径覆盖，完成后可勾选启动新版。若文件被占用，请关闭其他实例再重试。
- **Windows 便携版** 点「保存 ZIP」，完整解压到新目录。更新器不会改动旧目录或系统里的安装版。
- **Mac** 点「安装并重启」即可原地替换。只读位置或权限不足时可保存 DMG 手动替换。系统可能要求确认打开新版。

**并行下载**　从 Windows v0.7.1 起，下载更新时可在「软件更新」的「下载并发上限」中选择 1、4、8、16 或 32 路，默认 8 路。软件会记住选择，下载时显示合计速度和总进度。小文件或服务器不支持分段时会使用单路下载。实际速度取决于网络和服务器。

维护者请参阅[更新包签名与发布](docs/UPDATES.md)。

## 界面与外观

### Windows

![Windows 版启动界面](docs/welcome.png)

等待导入时，左侧显示山水插画。加入视频后，每张卡片列出原片和对应的输出版本。右栏的折叠面板会实时显示视频、音轨和编码参数的摘要。橙色竖线标记正在单独调整的版本。左右两栏可以分别滚动，输出位置和「开始转码」固定在窗口底部。

Windows 11 22H2 及以上启用桌面合成时，窗口顶部保留系统的最小化、最大化和关闭按钮，并在系统支持时使用 Mica 背景。其他环境保留标准标题栏。菜单由 Qt 在应用内绘制 Acrylic 效果。关闭 Windows 透明效果或启用高对比度时，面板使用实色。关闭系统动画可取消深浅色切换时的渐变。部分截图只包含应用控件，系统按钮和 Mica 效果可参看[主窗口实机截图](docs/windows-fluent-preview.png)。

[多版本编辑](docs/windows-queue.png) · [转码进度](docs/windows-encoding.png) · [浅色队列](docs/light.png) · [长队列滚动](docs/windows-scroll.png) · [紧凑窗口](docs/windows-compact.png) · [预设菜单（浅色）](docs/presets-light.png) · [预设菜单（深色）](docs/presets-dark.png) · [设计与实现对照](docs/windows-fluent-ui-implementation.md)

### macOS

![Orange Encoder 在 macOS 27 上的深色启动界面](docs/macos-welcome.png)

在 macOS 26 及以上，输出设置使用系统常规玻璃，底部操作栏使用更通透的玻璃。滚动长队列时，经过底栏下方的缩略图会透出柔和的色彩。拖动画质滑块时，镜片会折射下方的刻度，松手后吸附到最近一档。切换编码模式和打开菜单时也有相应的过渡。

山水背景由应用在本地绘制。菜单只采样本窗口下方的界面，无需录屏权限。启用系统「降低透明度」后悬浮面板改用实色，启用「减弱动态效果」后关闭回弹和跟随指针的面板高光。较早的 macOS 使用 Qt 绘制的玻璃效果。

[Mac 深色队列](docs/macos.png) · [Mac 浅色队列](docs/macos-light.png) · [Mac 长队列滚动](docs/macos-scroll.png)

## 快速上手

1. **Mac** 从「应用程序」启动。**Windows** 安装版默认装到当前用户的 `%LOCALAPPDATA%\Programs\Orange Encoder`，可以从开始菜单启动，在 Windows 的「已安装的应用」中卸载。便携版请完整解压后运行 `OrangeEncoder.exe`，保留 `engine`、`plugins` 和 DLL 的相对位置。GitHub 的源码压缩包需要先构建，见 [Mac](docs/BUILD-MACOS.md) 或 [Windows](docs/BUILD.md) 说明。
2. 拖入视频或文件夹，也可以按 `⌘O`（Mac）或 `Ctrl+O`（Windows）添加视频。添加文件夹用 `⇧⌘O` 或 `Ctrl+Shift+O`，只扫描当前层。Mac 还可从访达的「打开方式」菜单导入视频。选择默认的「通用分享」即可导出 MP4。
3. 在右侧拖动画质滑杆，向左缩小文件，向右保留更多细节。要限制体积时，点「目标大小」并填入**每个文件**的目标 MB 数，再点「开始转码」。
4. 默认保存到原文件夹，可在底部统一更改输出位置。导出先写入临时目录，检查编码、轨道数、位深和时长后再保存。同名输出会自动编号。
5. 完成后点「打开目录」定位生成的文件。Windows 窄窗口会将这个操作显示为文件夹图标。按 `Ctrl+W` 关闭窗口，转码过程中会先询问是否停止。

### 导入 TS 录制文件

分段录制的视频可能在每段开头重新计时。导入 MPEG-TS 时，程序会顺序读取一次视频包，核对用于体积估算、目标码率和进度的时长。这个步骤不解码整片，也不写入副本。大文件或网络磁盘可能需要多等一会儿。如果无法确认时长，可使用「按画质」转码，进度会显示已转码的时长。

如果开场画面和正片差异很大，建议点「画质对比」再选「使用此画质」校准估算。遇到时间戳跳变时，程序会尝试从文件约 30% 的位置取样，无法读取时改从开头取样。

### Windows v0.9.0 的并发转码

在窗口底部选择「并发转码」。默认关闭，每次转 1 条，也可以选同时 2 条或 3 条。程序会记住选择。运行中调高上限，等待中的任务会依次补位。调低上限时，已启动的任务会继续运行。

转码时可以继续拖入视频或文件夹，也可以点「+ 版本」给同一段视频增加输出。调整好新任务的参数和输出位置，再点「加入转码」。即使关闭并发，也可以这样追加任务。已提交的任务沿用各自的参数和目录。每个版本都有独立的进度和「取消」按钮。[查看操作示例](docs/releases/v0.9.0-windows.md)

## 挑选画质

「按画质」从左到右分为**强力压缩、节省空间、均衡、清晰、保留细节**五档。默认使用均衡。切换 H.264、H.265、VP9 和 AV1 时，软件会为每种编码器匹配该档位的参数。需要精确控制时，在「专业参数」里输入 1–51 的质量系数，数值越小通常越清晰。

### 实时估算体积

![拖动画质滑杆时实时预估各段视频的输出大小和节省比例](docs/preview.png)

拖动画质滑杆时，队列会逐项显示预计大小与节省或增大的百分比。松手后，滑杆下方仍会显示原始大小、预计大小、占原片比例和参考范围。比如 100 MB 变成 60 MB，绿色横条会占满六成，界面会显示「占原片 60%」和「节省 40%」。当输出预计比原片大，橙色部分表示增加的体积。悬停在估算数字上可查看原始大小与预计大小的比值。

整批模式只合计跟随整批设置的输出，原片按文件去重。单独设置时只计算当前版本。缺少时长、源文件大小等必要信息时会提示无法估算。直接复制、ProRes、目标大小与指定码率模式不显示画质估算。

估算会考虑源视频的码率、缩略图帧间变化、编码设置、分辨率、帧率与选择的音轨。拖动时只计算数值，不启动额外的转码进程。结果是粗略估计，画面运动、噪点和编码设备都可能让实际大小超出参考范围。上传限制严格时请使用「目标大小」并预留余量。

### 试编码和对比

导入视频后，点「画质对比」试编码约 1.4 秒。左右拖动分隔线对比原片和转码后的画面，也能直接点选其他档位重新预览。点「使用此画质」才会应用选择，取消会保留原设置。应用时会将试编码片段的视频码率用于本片的估算。样本只在当前会话内保存，改变编码器、分辨率等视频参数后不再沿用不匹配的样本。预览会使用当前编码器和分辨率，画面缩放后显示。实际整片的码率分配和画面可能不同。

整批模式以第一段仍跟随整批设置的视频作预览。点击某个版本旁的调节图标，可单独预览并调整该版本。预览不会写入输出目录，关闭窗口后会清理临时短片。

![拖动分隔线对比原片和试编码画面](docs/compare.png)

## 选用合适的格式

展开「输出设置」顶部的预设菜单，按用途选择。格式和视频编码分列显示，勾号标记已选预设。菜单展开时可以用方向键浏览，按 Enter 确认或 Esc 取消。

| 用途 | 容器 | 视频编码 | 自动音频 |
| --- | --- | --- | --- |
| 日常分享 | MP4 | H.264、H.265、AV1 | AAC |
| 交换素材 | MOV | H.264、H.265 | AAC |
| 多轨收藏 | MKV | H.264、H.265、VP9、AV1 | AAC |
| 网页发布 | WebM | VP9、AV1 | Opus |
| 剪辑素材 | MOV | ProRes 422 Proxy、LT、422、HQ、4444、4444 XQ | PCM 24 位 |

- **多版本**　整批预设只更新「跟随整批」的输出。点「＋ 版本」可为同一视频添加独立输出，例如一份 MP4 加一份 ProRes。在「单独设置」里改参数就会解除跟随。重新选择「跟随整批」可恢复同步。
- **目标大小**　按体积使用十进制 MB，扣除音频和封装的预计占用后单次编码。短片、很低的码率、内容复杂度和编码器都会影响实际大小。遇到上传硬限制，请预留余量。也可直接指定视频码率。
- **音轨与字幕**　默认保留一条首选音轨，字幕需要勾选。支持整批静音及逐条选择音轨、内封字幕。图片字幕建议使用 MKV，转为文本字幕时可能丢失样式。选「直接复制」可保留兼容的原始流。
- **视频设置与音频设置**　可以限制最大高度、改变帧率、声道、采样率和音频码率。展开「专业参数」可调整位深、YUV 像素格式、色彩矩阵、关键帧间隔和编码速度。最大高度不会放大原片。
- **编码设备**　Mac 自动模式优先用 Apple VideoToolbox 编码 H.264 和 H.265。H.265 支持 10 位 4:2:0，也可明确选择 10 位和 4:2:2。Windows 自动模式按可用性尝试 NVIDIA NVENC、Intel Quick Sync 和 AMD AMF。自动模式遇到硬件不可用时会尝试 CPU。极低目标码率、特定位深或像素格式会优先采用软件编码。手动指定的设备不自动替换。硬件初始化失败时可从结果提示查看切换情况。
- **取消与重试**　可以取消单个输出或停止整批。发生错误后，其他输出继续处理。点击「详情」查看原因并重试，已完成的文件保留。

## 已知边界

Mac 安装包仅适用于 Apple 芯片，不支持 Intel Mac。具体硬件能力取决于芯片、系统和编码参数。ProRes 使用 FFmpeg 的 `prores_ks`，请先用目标剪辑软件试导一段。4444 输出使用 YUV 4:4:4，当前不保留透明通道。色彩矩阵设置不执行 HDR 色调映射。

[Mac 构建与打包](docs/BUILD-MACOS.md) · [Windows 构建与打包](docs/BUILD.md) · [验证记录](docs/TESTING.md) · [第三方组件](docs/THIRD_PARTY.md) · [公开仓库](https://github.com/ChocoOrange27/Orange-Encoder)

Orange Encoder 自有代码采用 [GPL-3.0-only](LICENSE)。第三方组件按各自许可提供。
