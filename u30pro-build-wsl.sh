#!/usr/bin/env bash
# F50 Pro (MU3356) OpenWrt 固件构建脚本 —— 在 WSL2 的 Ubuntu 24.04 里运行
#
# 前置：
#   Windows 里执行（管理员 PowerShell）：
#     wsl --install -d Ubuntu-24.04
#     wsl --set-default-version 2
#   然后重启，打开 Ubuntu 完成初始用户名/密码设置。
#
# 用法：
#   把本文件放到 WSL 里，例如 /mnt/c/Users/<你>/u30pro-build.sh
#   chmod +x u30pro-build.sh && ./u30pro-build.sh
#
# 磁盘需求：约 30-40 GB（WSL 虚拟磁盘会自动增长）
# 时间：首次 40-90 分钟（看 CPU 核数），之后增量重编 5-15 分钟

set -euo pipefail

echo "=== 1/6 检查环境 ==="
uname -m
if [ "$(uname -m)" != "x86_64" ]; then
    echo "❌ 需要 x86_64 的 WSL2！ARM 设备上的 WSL 不行。"
    exit 1
fi
nproc
free -g | head -2

echo "=== 2/6 安装依赖（约 3-5 分钟）==="
sudo apt-get update
sudo apt-get install -y \
    git python3 build-essential clang llvm lld cmake ninja-build \
    pkg-config bc bison flex libelf-dev libssl-dev libncurses-dev rsync cpio dwarves \
    xz-utils zstd lz4 patch curl ca-certificates openssl file kmod \
    docker.io qemu-user-static binfmt-support \
    g++-aarch64-linux-gnu binutils-aarch64-linux-gnu

sudo update-binfmts --enable qemu-aarch64 || true
sudo update-binfmts --enable qemu-aarch64-static 2>/dev/null || true

# 构建脚本要求这些工具存在
for t in pahole aarch64-linux-gnu-g++ aarch64-linux-gnu-strip docker; do
    command -v "$t" >/dev/null || { echo "❌ 缺少 $t"; exit 1; }
done

echo "=== 3/6 启动 docker ==="
# WSL2 + Ubuntu 24.04 默认有 systemd
if ! sudo systemctl start docker 2>/dev/null; then
    sudo service docker start 2>/dev/null || sudo dockerd >/tmp/dockerd.log 2>&1 &
    sleep 5
fi
sudo docker info --format '{{.ServerVersion}} / {{.Architecture}}'

echo "=== 4/6 获取源码（我们的 fork，含全部修复）==="
cd ~
if [ -d u30pro_openwrt ]; then
    cd u30pro_openwrt
    git fetch origin
    git checkout f50pro-build
    git pull --ff-only || true
else
    git clone --recurse-submodules -b f50pro-build \
        https://github.com/packet-ferry/u30pro_openwrt.git
    cd u30pro_openwrt
fi
git submodule update --init --recursive

echo "=== 5/6 修复已知问题 ==="
# 上游把 root/usr 下的脚本以 100644 提交，测试直接从源码树执行它们
find openwrt -type f \( -path '*/root/usr/libexec/*' \
    -o -path '*/root/usr/bin/*' -o -path '*/root/etc/init.d/*' \) \
    -exec chmod +x {} +
chmod +x openwrt/luci-app-mu300/root/usr/libexec/unisoc-modem/ttl-engine

# 工作区必须用短路径：u30pro_ui.c 里 feed_load() 用固定 96 字节缓冲拼 "%s/feed.kv"
WORKSPACE="$HOME/u30b"
mkdir -p "$WORKSPACE"
echo "工作区: $WORKSPACE（长度 ${#WORKSPACE}）"

JOBS=$(nproc)

echo "=== 6/6 开始构建（jobs=$JOBS）==="
echo "--- 第一步：bootstrap（下载 + 准备输入，约 10-30 分钟）---"
sudo python3 tools/build-release.py bootstrap \
    --profiles f50pro-6.12 \
    --workspace "$WORKSPACE" \
    --jobs "$JOBS" \
    --label local

echo "--- 第二步：编译固件（约 30-60 分钟）---"
sudo python3 tools/build-release.py build \
    --profiles f50pro-6.12 \
    --workspace "$WORKSPACE" \
    --jobs "$JOBS" \
    --label local

echo
echo "=========================================="
echo "✅ 完成！产物在：$(pwd)/release/"
ls -lh release/ 2>/dev/null || true
echo "=========================================="
echo "把 release/ 里的 ZIP 拷回 Windows，解压后运行 OpenWrt-Installer.exe"
