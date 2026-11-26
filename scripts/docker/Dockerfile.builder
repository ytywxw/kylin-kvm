# 构建环境：Debian bullseye（glibc 2.31，与银河麒麟 V10 SP1 一致）
# 目的：产出可在 Kylin V10 SP1 上直接运行的自包含 deb（Qt6 等全部自带）
# 基础镜像默认走 daocloud 代理（Docker Hub 直连不通），可用 --build-arg BASE_IMAGE= 覆盖
ARG BASE_IMAGE=docker.m.daocloud.io/library/debian:bullseye
FROM ${BASE_IMAGE}

ARG DEBIAN_MIRROR=http://mirrors.tuna.tsinghua.edu.cn/debian
ARG DEBIAN_SEC_MIRROR=http://mirrors.tuna.tsinghua.edu.cn/debian-security

RUN set -eux; \
    sed -i "s|http://deb.debian.org/debian|${DEBIAN_MIRROR}|g; s|http://security.debian.org/debian-security|${DEBIAN_SEC_MIRROR}|g" /etc/apt/sources.list; \
    apt-get update; \
    apt-get install -y --no-install-recommends \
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
        libxkbcommon-dev libxkbcommon-x11-dev \
        libfontconfig1-dev libfreetype6-dev zlib1g-dev \
        libdbus-1-dev libglib2.0-dev libevdev-dev libsystemd-dev libudev-dev \
        libffi-dev libpcre2-dev libmount-dev gettext \
    ; \
    rm -rf /var/lib/apt/lists/*

# bullseye 自带 cmake 3.18 / meson 0.56，达不到 Qt6、libei、libportal 的下限
RUN set -eux; \
    pip3 install --no-cache-dir -i https://mirrors.tuna.tsinghua.edu.cn/pypi/web/simple \
        cmake==3.29.6 meson==1.3.2 ninja==1.11.1.1; \
    cmake --version | head -1; meson --version

ENV GIT_TERMINAL_PROMPT=0

WORKDIR /work
