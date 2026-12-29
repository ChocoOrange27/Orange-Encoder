# 在 Windows 上用 Debian 12 打包

绿联要求在 Linux 中执行正式打包，以保留可执行权限。已有 Debian 12 环境时，可直接在准备好的应用工程目录运行 `ugcli check` 和 `ugcli pack --arch amd64 --product-series nasync --build 1`。[绿联 ugcli 使用指南](https://developer.ugnas.com/cn/doc/tools/ugcli)

下面的辅助工具供没有 WSL 的 Windows x64 主机使用。QEMU 默认使用软件模拟，分配 2 个虚拟处理器，测试使用 2 GiB 内存，正式打包使用 4 GiB 内存以容纳引擎和打包临时文件，无网卡，不挂载宿主机目录。工具和客户机文件保存在项目的 `.tools/ugos/pack`，不会打进 UPK。请在仓库根目录执行 PowerShell 命令。

## 准备一次

1. 准备 Python 3.11 或更高版本、Windows 自带的 `tar.exe` 和 QEMU。本机使用 [MSYS2 UCRT64 的 QEMU 11.2.0](https://packages.msys2.org/packages/mingw-w64-ucrt-x86_64-qemu)，将 `bin/qemu-system-x86_64.exe`、依赖的 DLL 和 `share/qemu` 放在 `.tools/ugos/pack/ucrt64` 下。已有 MSYS2 的机器可在 UCRT64 终端用 `pacman -S --needed mingw-w64-ucrt-x86_64-qemu` 安装，并在下文的 `pack-vm.py` 命令末尾加 `--ucrt64 C:\msys64\ucrt64`，路径按实际安装位置调整。
2. 初始化客户机。下面这条命令会下载缺少的工具，核对 SHA-256，再生成 `vmlinuz` 和 `initramfs.cpio`。已缓存全部下载项时可省略 `--download` 离线执行。

```powershell
py -3 -X utf8 ugos/tools/pack-prepare.py --download
```

[初始化脚本](pack-prepare.py)固定了[绿联 Linux amd64 ugcli 1.1.0.31](https://osswaf.ugnas.com/pro/ugcli/download/ugcli-v1.1.0.31-linux-amd64)和 [Debian 12 amd64 软件包](https://deb.debian.org/debian/dists/bookworm/main/binary-amd64/)的版本与摘要。脚本读取内核 `6.1.0-50-cloud-amd64`、BusyBox、Bash、GNU tar、glibc 和依赖库，构建带 Unix 权限的最小根文件系统。若 Debian 镜像已删除某个历史版本，可按脚本内的完整文件名从 [Debian Snapshot](https://snapshot.debian.org/) 取回相同版本的 `.deb`，放到 `.tools/ugos/pack` 后重新核验。

## 生成 UPK

若 Windows 已启用 Windows 虚拟机监控程序平台（WHPX），可在调用 `pack-vm.py` 时追加 `--whpx` 加快构建和测试。未启用该功能的机器使用默认的软件模拟即可。

例中假设已将应用工程放到 `.work/ugos/stage`。该目录应直接包含 `project.yaml`、`rootfs_common` 和 `rootfs_amd64`，且已放入图标、网页、编译好的 Linux 服务与转码引擎。按实际目录替换路径。对相同版本再次提交平台时递增 `--build`。

```powershell
py -3 -X utf8 ugos/tools/pack-vm.py .work/ugos/stage --build 1 --output dist/ugos --metadata
```

脚本把工程副本写到临时虚拟磁盘，赋予目录、程序和脚本 `0755` 权限，普通数据文件使用 `0644`。客户机在 `/project` 执行校验和打包。打包前用 `GODEBUG=tlskyber=0` 运行后端的 `--help`，若运行时直接崩溃就中止。打包后检查服务、FFmpeg 与 ffprobe 的可执行权限。宿主机会比对客户机输出的 SHA-256，并核对应用 ID、版本、架构、产品线及文件大小。默认只保存 `.upk`，加 `--metadata` 会同时保存绿联生成的 `.product.json`。同名文件不会被覆盖。大型引擎在软件模拟下可能需要数分钟，可用 `--timeout` 调整默认 1200 秒的运行上限。

## 运行离线测试

用 `--test 路径\test.sh` 代替打包选项可运行 Bash 测试，工作目录为 `/project`。如需样片，可使用 `--extra 样片目录` 将文件复制到客户机 `/extra`。脚本以 root 启动，并开启 `set -eo pipefail`。可用 `su app -c 'id'` 切换到 UID 1000 的测试用户。测试结果从串口回传，客户机关机后丢弃临时磁盘。

此环境可检查 Linux 依赖和软件转码。UGOS 桌面鉴权、授权文件夹挂载、应用中心生命周期和 Intel 核显仍需在授权的 NAS 上验证。无需把开发者设备授权文件复制进工程或虚拟机。
