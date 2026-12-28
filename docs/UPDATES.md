# 软件内更新与发布

Mac 从 0.6.0、Windows 从 0.6.1 开始支持软件内更新。更早版本需先手动覆盖一次。安装版可以原地升级，Windows 便携版只下载 ZIP，完整解压到新目录即可。

## 升级到 Windows v0.8.1

Windows v0.6.1、v0.7.0、v0.7.1、v0.7.2 和 v0.8.0 均可直接升级到 [v0.8.1](releases/v0.8.1-windows.md)。点击右上角「检查更新」，确认版本和包类型后点「下载更新」。v0.6.1 和 v0.7.0 使用单路下载，v0.7.1、v0.7.2 和 v0.8.0 支持并行下载。

- **安装版**　下载期间可以继续转码。等队列完成后点「退出并更新」，按提示覆盖原安装目录。退出时会清空当前队列。
- **便携版**　点「保存 ZIP」，将压缩包完整解压到新目录，运行其中的 `OrangeEncoder.exe`。原目录会保留。
- **Windows v0.5.3 及更早版本**　请从[发布页](https://github.com/ChocoOrange27/Orange-Encoder/releases/tag/v0.8.1)手动下载安装程序或便携 ZIP。安装版退出旧程序后运行新版安装程序，保留原安装目录即可。

从 v0.7.1 起，开始下载前可在「下载并发上限」中选择 1、4、8、16 或 32 路，默认 8 路。软件会保存这一选择。关闭更新对话框后下载继续，点击标题栏的「正在下载」或「更新已就绪」可再次打开对话框。取消下载会清除本次临时文件。本次仅发布 Windows x64，Mac 的正式版仍为 v0.6.0。

签名检查通过后，选择多路下载且包大小至少为 4 MiB 时，下载器会用首段探测 HTTP Range 支持。返回有效 206 响应后再并发请求其余分段，按总大小和并发上限分配每段 256 KiB 至 2 MiB，尾段可以更短。服务器忽略首段请求时会直接接收完整响应。后续请求如果返回完整包，会舍弃未完成的分段，重新单路下载。遇到超时、连接中断或部分 5xx 错误时只重试受影响的分段，最多重试两次。限流或签名、范围、摘要异常时停止下载。仅当完整长度和按顺序计算的 SHA-256 均符合已验签的元数据时，才提交文件。

运行 `ctest --test-dir build-win -R "update_ranges|update_http" --output-on-failure` 可以离线检查回退、取消、重试、乱序写入和 32 个同时活动的 TCP 连接。联网验收可仅在测试进程设置 `ORANGE_TEST_CONNECTIONS=32` 并运行下方的 `--verify-online` 流程。程序会打印实际选择的并发上限。遇到域名解析错误或服务器限流时，增加并发无法解决连接问题。

## Windows 独立发布

在已配置 Windows 发布密钥的本机账户执行，构建环境见 [Windows 构建说明](BUILD.md)。需要 Windows x64、Python 3.11+、MSYS2 UCRT64、NSIS、Git 和已登录且对本仓库有写入权限的 GitHub CLI。

1. 先同步 `main` 和标签，确认新版本未占用。同步修改 `CMakeLists.txt`、`assets/windows.rc`、README 和 `docs/releases/v版本号-windows.md` 中文发布说明。提交后保持工作区干净。
2. 运行 `scripts\release-windows.cmd` 即可构建、测试、打包、签名、推送 main 并发布。默认流程只测试新版本，包含离线测试、软件编码、原生窗口与标题栏、安装程序和便携 ZIP 的签名校验，以及便携版更新测试。脚本默认复用引擎，首次缺失时会从本地源码构建。需要同时测试 NVENC 和 Quick Sync 时加 `--hardware`。
3. 如需测试旧版覆盖安装，新构建时加 `--test-upgrade` 自动选取 `dist` 中版本号最高的旧安装包，或单独传 `--previous PATH` 指定旧安装包。v0.5.3 通过固定 SHA-256 识别，后续版本还需要相邻的 `.sig`。这项测试会临时登记当前用户的安装版，请使用没有现有安装和同名快捷方式的测试账户。该选项不能与 `--resume` 或 `--verify-online` 同用。

```powershell
# 正式发布，包含硬件编码回归
py -3 -X utf8 scripts/release-windows.py --publish --hardware

# 仅执行本地流程，产物写入 dist/v版本号/
py -3 -X utf8 scripts/release-windows.py

# 可选，在新构建时额外测试旧版覆盖安装
py -3 -X utf8 scripts/release-windows.py --test-upgrade

# 继续发布已经测试的本地版本，或恢复同一提交的上传
py -3 -X utf8 scripts/release-windows.py --publish --resume

# 可选，单独下载当前版本已发布的全部附件并验签
py -3 -X utf8 scripts/release-windows.py --verify-online
```

构建脚本会把测试样片和回下载副本放在仓库内的临时目录，流程结束时自动清理。转码日志保留在 `.work/v版本号-tests.log`。创建草稿时直接使用 GitHub 的响应，遇到超时会先查询已有草稿，避免重复创建。

上传仅包含安装程序、便携 ZIP、两份同名签名、项目源码 ZIP 以及 `SHA256SUMS-windows.txt`。发布前后均核对六个附件的文件名、字节数和 GitHub 返回的 SHA-256。发布后还会确认标签指向本次提交，且 GitHub 已将其列为最新正式版。默认流程不会重新下载全部附件。

如需完整下载验证，在保留本地构建产物的情况下单独运行 `--verify-online`。脚本从打包的 Qt 环境查询并下载安装版和便携版，下载其余附件，核对校验清单并验签。联网测试需要 HTTP 代理时，可仅为本次命令设置 `ORANGE_TEST_PROXY=http://主机:端口`。这不会影响正式应用或关闭证书校验。

## Mac 独立发布

按 [Mac 构建说明](BUILD-MACOS.md) 生成最终 DMG，在保存 Mac 私钥的机器上用 Python 3.9+ 和命令行 OpenSSL 签名。

```sh
python3 scripts/sign-update.py dist/v0.6.0/Orange-Encoder-0.6.0-macos-arm64.dmg
build/orange_signature_tests dist/v0.6.0/Orange-Encoder-0.6.0-macos-arm64.dmg
```

创建对应标签的 GitHub Release 草稿，上传 DMG、同名加 `.sig` 的签名和 `SHA256SUMS.txt`，核对文件后发布。已签名的包不能改名。Mac 和 Windows 可以分别使用不同版本号，保留对方的正式版。

## 密钥与验证

- Windows 专属密钥 `OrangeEncoder.Windows.Update.v1` 由当前用户的 Microsoft Software Key Storage Provider 保存，限制为只签名且不可导出。脚本通过 CNG 调用，仓库中只保留公钥 `assets/update-public-key-windows.h` 和一个固定测试签名。运行 `py -3 scripts/sign-update.py --check-key` 检查本机密钥。另行签名可传入最终安装程序和 ZIP 的路径。无需 Mac 私钥或 OpenSSL。请保护好此账户和计算机，妥善保留受保护的系统备份。换机或重装前应在旧密钥可用时完成签名密钥迁移方案。
- Mac 发布私钥默认位于签名机器的 `~/.config/orange-encoder/update-private-key.pem`。请加密备份并限制访问。勿将它放入仓库、安装包或发布附件。使用其他安全路径时给脚本传 `--key /path/to/key.pem`。构建和验证只需要仓库内的公钥。
- `--init` 仅用于首次建钥，会创建私钥、公钥头文件和测试签名。已有公钥时脚本会拒绝初始化。Windows 发布账户切勿重新初始化。若丢失私钥，已安装的版本无法验证由新密钥签发的包，用户需要手动覆盖安装含新公钥的版本。
- 更新器通过 HTTPS 查询项目最近 100 条发布记录，按数值比较版本，只选当前平台、包类型对应的正式版。下载地址根据固定仓库、标签和文件名构造。签名采用 RSA-3072、PKCS#1 v1.5 和 SHA-256，签名内容为一行 ASCII 文本，依次为小写 SHA-256 十六进制值、两个空格、完整文件名和 LF。签名为 384 字节二进制文件。
- 更新器先验证 GitHub 记录中的 SHA-256 和包名对应的发布签名，再流式下载、核对长度和实际 SHA-256。缺少签名、摘要或校验失败时不会执行安装包。发布签名独立于 macOS Developer ID、公证和 Windows Authenticode，仍会保留系统安全检查。

## 验收与恢复

```sh
ctest --test-dir build --output-on-failure
# 可选联网查询，只读 Mac 发布信息，不下载更新
build/orange_update_tests --live
# 两个真实的 Mac 发布包。仅在临时目录替换，模拟启动调度失败
build/orange_macupdate_tests dist/v0.5.2/Orange-Encoder-0.5.2-macos-arm64.dmg 0.5.2 dist/v0.6.0/Orange-Encoder-0.6.0-macos-arm64.dmg 0.6.0
```

Mac 在原应用同级的临时目录准备新应用，验证程序标识、版本、最低系统、引擎和代码签名后原子交换。若启动重启辅助进程失败，会尝试换回原版。成功安排重启后旧版移到废纸篓，移动失败时保留在同级隐藏的 `.orange-update-*` 目录。系统在后续启动时拒绝打开新版不会触发自动回退，需要时可从上述位置恢复旧版。Windows 安装程序的检查步骤见 [覆盖更新验收](BUILD.md#检查覆盖更新)。
