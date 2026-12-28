# 软件内更新与发布

Mac 从 0.6.0、Windows 从 0.6.1 开始支持软件内更新。更早版本需先手动覆盖一次。安装版可以原地升级，Windows 便携版只下载 ZIP，完整解压到新目录即可。

## Windows v0.7.1 并行下载

Windows v0.6.1 和 v0.7.0 都可以点「检查更新」直接下载 v0.7.1。此次下载沿用旧版的单路下载器。安装版点「退出并更新」，按提示覆盖原安装目录。便携版点「保存 ZIP」，完整解压到新目录。

升级到 v0.7.1 后，下载后续更新时可以在「下载并发上限」中选择 1、4、8、16 或 32 路，默认 8 路。软件会保存这一选择。关闭窗口后下载继续，取消下载会清除本次临时文件。此版本仅发布 Windows x64，Mac 的正式版仍为 v0.6.0。

签名检查通过后，选择多路下载且包大小至少为 4 MiB 时，下载器会用首段探测 HTTP Range 支持。返回有效 206 响应后再并发请求其余分段，按总大小和并发上限分配每段 256 KiB 至 2 MiB，尾段可以更短。服务器忽略首段请求时会直接接收完整响应。后续请求如果返回完整包，会舍弃未完成的分段，重新单路下载。遇到超时、连接中断或部分 5xx 错误时只重试受影响的分段，最多重试两次。限流或签名、范围、摘要异常时停止下载。仅当完整长度和按顺序计算的 SHA-256 均符合已验签的元数据时，才提交文件。

运行 `ctest --test-dir build-win -R "update_ranges|update_http" --output-on-failure` 可以离线检查回退、取消、重试、乱序写入和 32 个同时活动的 TCP 连接。联网验收可仅在测试进程设置 `ORANGE_TEST_CONNECTIONS=32` 并运行下方的 `--verify-online` 流程。程序会打印实际选择的并发上限。遇到域名解析错误或服务器限流时，增加并发无法解决连接问题。

## Windows 独立发布

在已配置 Windows 发布密钥的本机账户执行，构建环境见 [Windows 构建说明](BUILD.md)。需要 Windows x64、Python 3.11+、MSYS2 UCRT64、NSIS、Git 和已登录且对本仓库有写入权限的 GitHub CLI。测试会临时登记当前用户的安装版。请在没有现有安装和同名快捷方式的发布账户执行，脚本发现冲突会停止。

1. 先同步 `main` 和标签，确认新版本未占用。同步修改 `CMakeLists.txt`、`assets/windows.rc`、README 和 `docs/releases/v版本号-windows.md` 中文发布说明。提交后保持工作区干净。
2. 运行 `scripts\release-windows.cmd` 即可构建、测试、打包、签名、推送 main、发布并回下载验签。双击运行使用标准软件编码和原生 GUI 测试。本机同时支持 NVENC 和 Quick Sync，可用下方的完整硬件测试命令。脚本默认复用引擎，首次缺失时会从本地源码构建。
3. 安装回归自动选取 `dist` 内较旧的最高版本，或传 `--previous` 指定。v0.5.3 通过固定 SHA-256 识别，后续版本还需要相邻的 `.sig`。保留上一版安装包及签名供下次测试。

```powershell
# 正式发布，包含硬件编码回归
py -3 -X utf8 scripts/release-windows.py --publish --hardware

# 仅执行本地流程，产物写入 dist/v版本号/
py -3 -X utf8 scripts/release-windows.py

# 继续发布已经测试的本地版本，或恢复同一提交的上传
py -3 -X utf8 scripts/release-windows.py --publish --resume

# 对当前版本号对应的已发布标签重新执行联网下载和验签
py -3 -X utf8 scripts/release-windows.py --verify-online
```

构建脚本会把测试样片和回下载副本放在仓库内的临时目录，流程结束时自动清理。转码日志保留在 `.work/v版本号-tests.log`。创建草稿时直接使用 GitHub 的响应，遇到超时会先查询已有草稿，避免重复创建。

上传仅包含安装程序、便携 ZIP、两份同名签名、项目源码 ZIP 以及 `SHA256SUMS-windows.txt`。脚本核对草稿中的资产名、字节数和 GitHub 返回的 SHA-256 后才发布，拒绝覆盖其他标签和资产。发布后从打包的 Qt 环境运行联网测试，以较早版本号查询，核对两个包和本版无更新，再下载其余文件复核清单。联网测试需要 HTTP 代理时，可仅为本次命令设置 `ORANGE_TEST_PROXY=http://主机:端口`。不影响正式应用，也不会关闭证书校验。下载验证失败时先检查已经发布的版本，使用 `--verify-online` 重试。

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
