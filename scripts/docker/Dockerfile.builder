# 构建环境：Debian bullseye（glibc 2.31，与银河麒麟 V10 SP1 一致）
# 目的：产出可在 Kylin V10 SP1 上直接运行的自包含 deb（Qt6 等全部自带）
#
# 背景（踩过的坑，勿随意改回）：
#  1) 基础镜像走 daocloud 代理，Docker Hub 本机不可直连
#  2) bullseye 已 EOL：debian-security 的 pool 已被清空（全 404）；
#     mirrors.tuna 的 bullseye 索引自身残缺（libc6=u14 但 libc6-dev=u11），apt 无解。
#     必须用官方归档 debian-archive：索引冻结且自洽。
#  3) 基础镜像自带的包比归档新（libc6 u14 / perl-base u5 / libudev1 u8 …）。
#     libc6-dev、perl、libglib2.0-dev 这类包会精确依赖同版本，必须先降级对齐。
#     注意：apt-cache policy 的 Candidate 会把“已安装版本”算进去，不能用来判断，
#     要用 apt-cache madison（只看仓库版本），并且降级要带 =版本号 才会真正执行。
ARG BASE_IMAGE=docker.m.daocloud.io/library/debian:bullseye
FROM ${BASE_IMAGE}

ENV DEBIAN_FRONTEND=noninteractive
ARG DEBIAN_MIRROR=http://mirrors.aliyun.com/debian-archive/debian
ARG DEBIAN_MIRROR_FALLBACK=http://archive.debian.org/debian
ARG APT_OPTS="-o Acquire::Retries=3 -o Acquire::Check-Valid-Until=false -o Dpkg::Options::=--force-confdef -o Dpkg::Options::=--force-confold"

# 1) 换源（归档站，失败回退官方归档站）
RUN set -eux; \
    printf '%s\n' "deb ${DEBIAN_MIRROR} bullseye main" > /etc/apt/sources.list; \
    rm -rf /etc/apt/sources.list.d/*; \
    if ! apt-get update ${APT_OPTS}; then \
        echo "归档镜像不可用，切换官方归档站"; \
        printf '%s\n' "deb ${DEBIAN_MIRROR_FALLBACK} bullseye main" > /etc/apt/sources.list; \
        apt-get update ${APT_OPTS}; \
    fi

# 2) 把比归档新的包整体降级到归档版本（带 =版本 精确降级）
RUN set -eux; \
    ALIGN=$(dpkg-query -W -f='${Package} ${Version}\n' 2>/dev/null \
        | while read -r p v; do \
              [ -n "$v" ] || continue; \
              av=$(apt-cache madison "$p" 2>/dev/null | head -1 | cut -d'|' -f2 | tr -d ' '); \
              [ -n "$av" ] || continue; \
              if dpkg --compare-versions "$v" gt "$av"; then echo "$p=$av"; fi; \
          done | tr '\n' ' '); \
    echo "需降级对齐的包：${ALIGN:-无}"; \
    if [ -n "$ALIGN" ]; then \
        apt-get install -y --no-install-recommends --allow-downgrades ${APT_OPTS} ${ALIGN}; \
    fi; \
    apt-get -f install -y || true

# 3) 安装编译依赖
RUN set -eux; \
    apt-get install -y --no-install-recommends --allow-downgrades ${APT_OPTS} \
        ca-certificates curl wget xz-utils \
        build-essential pkg-config file bison flex gperf perl \
        ninja-build python3 python3-pip python3-setuptools \
        dpkg-dev fakeroot patchelf \
        libgl1-mesa-dev libegl1-mesa-dev libglu1-mesa-dev \
        libx11-dev libx11-xcb-dev libxext-dev libxfixes-dev libxi-dev \
        libxrender-dev libxrandr-dev libxcursor-dev libxinerama-dev \
        libxtst-dev libxcomposite-dev libxdamage-dev libsm-dev libice-dev \
        libxcb1-dev libxcb-util-dev libxcb-cursor-dev libxcb-icccm4-dev \
        libxcb-image0-dev libxcb-keysyms1-dev libxcb-randr0-dev \
        libxcb-render0-dev libxcb-render-util0-dev libxcb-shape0-dev \
        libxcb-shm0-dev libxcb-sync-dev libxcb-xfixes0-dev \
        libxcb-xinerama0-dev libxcb-xinput-dev libxcb-xkb-dev libxcb-glx0-dev \
        libxkbcommon-dev libxkbcommon-x11-dev libxkbregistry-dev \
        libwayland-dev libwayland-bin \
        libfontconfig1-dev libfreetype6-dev zlib1g-dev libxkbfile-dev \
        libdbus-1-dev libglib2.0-dev libevdev-dev libsystemd-dev libudev-dev \
        libffi-dev libpcre2-dev libmount-dev gettext \
        libgmp-dev libmpfr-dev libmpc-dev texinfo \
    ; \
    rm -rf /var/lib/apt/lists/*

# bullseye 自带 cmake 3.18 / meson 0.56，达不到 Qt6、libei、libportal 的下限
RUN set -eux; \
    pip3 install --no-cache-dir \
        -i https://mirrors.tuna.tsinghua.edu.cn/pypi/web/simple \
        --trusted-host mirrors.tuna.tsinghua.edu.cn \
        cmake==3.29.6 meson==1.3.2 ninja==1.11.1.1 jinja2; \
    cmake --version | head -1; meson --version

ENV GIT_TERMINAL_PROMPT=0

WORKDIR /work
