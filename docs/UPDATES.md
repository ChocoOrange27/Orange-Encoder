# 软件内更新与发布

0.6.0 是第一版带更新器的 Orange Encoder。更早版本需要手动覆盖一次。Mac 安装包和 Windows 安装程序均可直接覆盖原版，无需卸载。Windows 便携版只下载 ZIP，完整解压到新目录即可。

## 发布步骤

1. 同步修改 `CMakeLists.txt`、`assets/windows.rc` 的版本号，使用三段数字，例如 `0.6.0`。按 [Mac 构建说明](BUILD-MACOS.md) 或 [Windows 构建说明](BUILD.md) 生成最终文件。平台可以分开发版。
2. 在保管更新私钥的机器上核对构建来源与校验值，确保后续不再修改安装包。需要 Python 3.9 及以上和命令行 OpenSSL。对本次要发布的文件逐一签名，可以把多个路径放在同一条命令里。

```sh
python3 scripts/sign-update.py dist/v0.6.0/Orange-Encoder-0.6.0-macos-arm64.dmg
python3 scripts/sign-update.py dist/Orange-Encoder-0.6.0-windows-x64-setup.exe dist/Orange-Encoder-0.6.0-windows-x64.zip
```

3. 用带项目公钥的测试程序验签，例如 `build/orange_signature_tests dist/v0.6.0/Orange-Encoder-0.6.0-macos-arm64.dmg`。签名脚本拒绝覆盖旧签名，重新打包时使用新目录。
4. 创建标签对应的 GitHub Release 草稿，例如 `v0.6.0`。每个安装包旁上传同名加 `.sig` 的文件，以及供用户手动核对的校验清单。核对文件后发布为正式版。已签名的包不能改名，签名也不能在同一版本的不同平台包之间复用。
5. 在上一版带更新器的测试副本中检查更新，确认版本、平台、体积、取消和重试。安装后核对版本、主题和引擎，检查已导出的视频仍在原处。测试用 Windows 安装目录和 Mac 应用目录要可写。

## 密钥与验证

- 发布私钥默认位于签名机器的 `~/.config/orange-encoder/update-private-key.pem`。请加密备份并限制访问。勿将它放入仓库、安装包或发布附件。使用其他安全路径时给脚本传 `--key /path/to/key.pem`。构建和验证只需要仓库内的公钥。
- `--init` 仅用于首次建钥，会创建私钥、公钥头文件和测试签名。已有公钥时脚本会拒绝初始化。换电脑请恢复原私钥。若丢失私钥，已安装的版本无法验证由新密钥签发的包，用户需要手动覆盖安装含新公钥的版本。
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
