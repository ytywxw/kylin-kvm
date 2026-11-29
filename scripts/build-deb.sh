#!/usr/bin/env bash
# Deskflow deb 构建入口（需在真实终端执行，docker 需要 root 权限）
#
# 用法：
#   sudo bash scripts/build-deb.sh            # 构建 amd64 deb
#   sudo bash scripts/build-deb.sh --fresh    # 清掉缓存从零构建
#
# 产物：dist/kylin-kvm_<版本>_amd64.deb
#       dist/deskflow-<版本>-portable-x86_64.tar.gz （免安装，便于先试）
set -euo pipefail

REPO="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
IMAGE="deskflow-deb-builder:bullseye-v5"
CACHE="$REPO/.build-cache"
DIST="$REPO/dist"
QT_VERSION="${QT_VERSION:-6.7.3}"
# Docker Hub 在本机网络不可直连，默认用 daocloud 代理
BASE_IMAGE="${BASE_IMAGE:-docker.m.daocloud.io/library/debian:bullseye}"

FRESH=0
for a in "$@"; do
  case "$a" in
    --fresh) FRESH=1 ;;
    -h|--help) sed -n '2,12p' "$0"; exit 0 ;;
    *) echo "未知参数: $a" >&2; exit 2 ;;
  esac
done
say() { printf '\n\033[1;36m==> %s\033[0m\n' "$*"; }
die() { printf '\033[1;31m!!  %s\033[0m\n' "$*" >&2; exit 1; }

if [ "$FRESH" -eq 1 ]; then say "清理构建缓存"; rm -rf "$CACHE"; fi
mkdir -p "$CACHE" "$DIST"

# 全程日志：失败后可直接查看 .build-cache/build.log
LOG="$CACHE/build.log"
{ printf '\n===== %s =====\n' "$(date '+%F %T')"; } >> "$LOG"
exec > >(tee -a "$LOG") 2>&1

command -v docker >/dev/null 2>&1 || die "未找到 docker，请先安装"
docker info >/dev/null 2>&1 || die "无法连接 docker 守护进程，请用 root 或 sudo 运行本脚本"

say "日志文件：$LOG"

if ! docker image inspect "$IMAGE" >/dev/null 2>&1; then
  say "构建编译环境镜像 $IMAGE（首次约 3-5 分钟）"
  docker build --network host --platform linux/amd64 \
      --build-arg BASE_IMAGE="$BASE_IMAGE" \
      -t "$IMAGE" \
      -f "$REPO/scripts/docker/Dockerfile.builder" "$REPO/scripts/docker" \
    || die "镜像构建失败（完整日志：$LOG）"
fi

TTY_OPT=""
if [ -t 1 ]; then TTY_OPT="-t"; fi

say "开始编译（首次约 40-70 分钟，主要耗在 Qt6；后续重跑会复用缓存）"
docker run --rm -i $TTY_OPT --network host --platform linux/amd64 \
    -v "$REPO":/src:ro \
    -v "$CACHE":/cache \
    -v "$DIST":/dist \
    -e HOST_UID="$(id -u)" -e HOST_GID="$(id -g)" \
    -e QT_VERSION="$QT_VERSION" \
    "$IMAGE" /src/scripts/docker/build-inside.sh \
  || die "编译容器执行失败（日志：$LOG）"

say "完成"
ls -lh "$DIST" 2>/dev/null | sed 's/^/    /'
cat <<EOF

安装：
    sudo dpkg -i $DIST/kylin-kvm_*_amd64.deb
    sudo apt-get -f install      # 若有依赖缺失会自动补齐
启动：
    deskflow                      # 或在开始菜单搜索 Deskflow

免安装先试用（推荐，不污染系统）：
    rm -rf /tmp/df && mkdir -p /tmp/df
    tar -xzf $DIST/kylin-kvm-*-portable-x86_64.tar.gz -C /tmp/df
    LD_LIBRARY_PATH=/tmp/df/deskflow/lib QT_PLUGIN_PATH=/tmp/df/deskflow/plugins \\
        /tmp/df/deskflow/bin/deskflow
EOF
