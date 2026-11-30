#!/usr/bin/env bash
# 在 Debian bullseye 容器内执行：
#   编译 OpenSSL3 / glib / Qt6.7 / Deskflow（Wayland 后端默认关闭，需 libei+libportal）
#   打出自包含 deb（Qt6 等运行库全部随包，适配 glibc 2.31 的银河麒麟 V10 SP1）。
set -euo pipefail

QT_VERSION="${QT_VERSION:-6.7.3}"
OPENSSL_VERSION="${OPENSSL_VERSION:-3.0.15}"
LIBEI_VERSION="${LIBEI_VERSION:-1.5.0}"
LIBPORTAL_VERSION="${LIBPORTAL_VERSION:-0.9.1}"
# Wayland 后端开关：默认 ON —— 一个包同时覆盖 V10(X11) 与 V11(Wayland)
# 仅当确定只部署 V10 时才设 WAYLAND=OFF（省 2 个依赖、deb 小约 2MB）
WAYLAND="${WAYLAND:-ON}"
GLIB_VERSION="${GLIB_VERSION:-2.72.4}"
GCC_VERSION="${GCC_VERSION:-12.4.0}"

PREFIX=/cache/prefix
DL=/cache/dl
STAMPS=$PREFIX/.stamps
WORK=/work
DIST=/dist
SRC=/src
LOG=/cache/logs

mkdir -p "$PREFIX" "$DL" "$STAMPS" "$WORK" "$DIST" "$LOG"

export PKG_CONFIG_PATH="$PREFIX/lib/pkgconfig:$PREFIX/lib/x86_64-linux-gnu/pkgconfig:${PKG_CONFIG_PATH:-}"
export CMAKE_PREFIX_PATH="$PREFIX/qt6:$PREFIX"
JOBS="$(nproc)"

say() { printf '\n\033[1;36m==> %s\033[0m\n' "$*"; }
ok()  { printf '\033[1;32m    ok  %s\033[0m\n' "$*"; }
die() { printf '\033[1;31m    !!  %s\033[0m\n' "$*" >&2; exit 1; }

fetch() { # fetch <url> <outfile>
  local url="$1" out="$2"
  if [ -s "$DL/$out" ]; then ok "已缓存 $out"; return 0; fi
  say "下载 $out"
  curl -fL --retry 3 --retry-delay 2 --connect-timeout 20 -o "$DL/$out.part" "$url" \
    || die "下载失败: $url"
  mv "$DL/$out.part" "$DL/$out"
}

# Qt 新版本在 official_releases，旧版本会挪到 archive，两个位置都试
fetch_qt() { # fetch_qt <文件名>
  local f="$1" series="${QT_VERSION%.*}" u
  if [ -s "$DL/$f" ]; then ok "已缓存 $f"; return 0; fi
  for u in \
      "https://download.qt.io/archive/qt/$series/$QT_VERSION/submodules/$f" \
      "https://download.qt.io/official_releases/qt/$series/$QT_VERSION/submodules/$f"; do
    say "下载 $f"
    if curl -fL --retry 3 --retry-delay 2 --connect-timeout 20 -o "$DL/$f.part" "$u"; then
      mv "$DL/$f.part" "$DL/$f"; return 0
    fi
  done
  die "Qt 源码包下载失败: $f"
}

stamped() { [ -f "$STAMPS/$1" ]; }
stamp()   { date +%s > "$STAMPS/$1"; }

# ---------------------------------------------------------------- OpenSSL 3
build_openssl() {
  if stamped openssl; then ok "OpenSSL 已就绪"; return; fi
  say "构建 OpenSSL $OPENSSL_VERSION"
  fetch "https://codeload.github.com/openssl/openssl/tar.gz/refs/tags/openssl-$OPENSSL_VERSION" \
        "openssl-$OPENSSL_VERSION.tar.gz"
  rm -rf "$WORK/openssl-src" "$WORK/openssl-build"
  mkdir -p "$WORK/openssl-src" "$WORK/openssl-build"
  tar -xzf "$DL/openssl-$OPENSSL_VERSION.tar.gz" -C "$WORK/openssl-src" --strip-components=1
  cd "$WORK/openssl-build"
  "$WORK/openssl-src/config" --prefix="$PREFIX" --openssldir="$PREFIX/ssl" \
      shared no-tests no-legacy >"$LOG/openssl.log" 2>&1 \
    || { tail -20 "$LOG/openssl.log"; die "OpenSSL 配置失败"; }
  make -j"$JOBS"       >>"$LOG/openssl.log" 2>&1 || die "OpenSSL 编译失败"
  make install_sw install_ssldirs >>"$LOG/openssl.log" 2>&1 || die "OpenSSL 安装失败"
  stamp openssl; ok "OpenSSL 完成"
}

# ---------------------------------------------------------------- libei
build_libei() {
  if stamped libei; then ok "libei 已就绪"; return; fi
  say "构建 libei $LIBEI_VERSION"
  # libei 的 proto 代码生成需要 python jinja2
  if ! python3 -c "import jinja2" >/dev/null 2>&1; then
    say "安装 libei 依赖的 python 模块 jinja2"
    pip3 install --no-cache-dir \
        -i https://mirrors.tuna.tsinghua.edu.cn/pypi/web/simple \
        --trusted-host mirrors.tuna.tsinghua.edu.cn jinja2 >>"$LOG/libei.log" 2>&1 \
      || die "jinja2 安装失败，见 $LOG/libei.log"
  fi
  fetch "https://gitlab.freedesktop.org/libinput/libei/-/archive/$LIBEI_VERSION/libei-$LIBEI_VERSION.tar.gz" \
        "libei-$LIBEI_VERSION.tar.gz"
  rm -rf "$WORK/libei-src" "$WORK/libei-build"
  mkdir -p "$WORK/libei-src"
  tar -xzf "$DL/libei-$LIBEI_VERSION.tar.gz" -C "$WORK/libei-src" --strip-components=1
  meson setup "$WORK/libei-build" "$WORK/libei-src" \
      --prefix="$PREFIX" --buildtype=release \
      --wrap-mode=nodownload -Dtests=disabled >"$LOG/libei.log" 2>&1 \
    || { tail -30 "$LOG/libei.log"; die "libei 配置失败"; }
  ninja -C "$WORK/libei-build" -j"$JOBS" >>"$LOG/libei.log" 2>&1 || die "libei 编译失败"
  ninja -C "$WORK/libei-build" install   >>"$LOG/libei.log" 2>&1 || die "libei 安装失败"
  stamp libei; ok "libei 完成"
}

# ---------------------------------------------------------------- glib（libportal 要求 glib >= 2.72）
build_glib() {
  if stamped glib; then ok "glib 已就绪"; return; fi
  say "构建 glib $GLIB_VERSION（bullseye 自带 2.66 太旧）"
  fetch "https://download.gnome.org/sources/glib/${GLIB_VERSION%.*}/glib-$GLIB_VERSION.tar.xz" \
        "glib-$GLIB_VERSION.tar.xz"
  rm -rf "$WORK/glib-src" "$WORK/glib-build"
  mkdir -p "$WORK/glib-src"
  tar -xf "$DL/glib-$GLIB_VERSION.tar.xz" -C "$WORK/glib-src" --strip-components=1
  meson setup "$WORK/glib-build" "$WORK/glib-src" \
      --prefix="$PREFIX" --buildtype=release --wrap-mode=nodownload \
      -Dtests=false -Dselinux=disabled -Dman=false -Dgtk_doc=false \
      >"$LOG/glib.log" 2>&1 \
    || { tail -30 "$LOG/glib.log"; die "glib 配置失败"; }
  ninja -C "$WORK/glib-build" -j"$JOBS" >>"$LOG/glib.log" 2>&1 || die "glib 编译失败"
  ninja -C "$WORK/glib-build" install   >>"$LOG/glib.log" 2>&1 || die "glib 安装失败"
  stamp glib; ok "glib 完成"
}

# ---------------------------------------------------------------- libportal
build_libportal() {
  if stamped libportal; then ok "libportal 已就绪"; return; fi
  say "构建 libportal $LIBPORTAL_VERSION"
  fetch "https://codeload.github.com/flatpak/libportal/tar.gz/refs/tags/$LIBPORTAL_VERSION" \
        "libportal-$LIBPORTAL_VERSION.tar.gz"
  rm -rf "$WORK/libportal-src" "$WORK/libportal-build"
  mkdir -p "$WORK/libportal-src"
  tar -xzf "$DL/libportal-$LIBPORTAL_VERSION.tar.gz" -C "$WORK/libportal-src" --strip-components=1
  meson setup "$WORK/libportal-build" "$WORK/libportal-src" \
      --prefix="$PREFIX" --buildtype=release --wrap-mode=nodownload \
      -Dintrospection=false -Dvapi=false -Ddocs=false -Dtests=false \
      >"$LOG/libportal.log" 2>&1 \
    || { tail -30 "$LOG/libportal.log"; die "libportal 配置失败"; }
  ninja -C "$WORK/libportal-build" -j"$JOBS" >>"$LOG/libportal.log" 2>&1 || die "libportal 编译失败"
  ninja -C "$WORK/libportal-build" install   >>"$LOG/libportal.log" 2>&1 || die "libportal 安装失败"
  stamp libportal; ok "libportal 完成"
}

# ---------------------------------------------------------------- Qt qtbase
build_qtbase() {
  if stamped qtbase; then ok "Qt qtbase 已就绪"; return; fi
  say "构建 Qt $QT_VERSION / qtbase（最慢的一步，通常 20-40 分钟）"
  fetch_qt "qtbase-everywhere-src-$QT_VERSION.tar.xz"
  rm -rf "$WORK/qtbase-src" "$WORK/qtbase-build"
  mkdir -p "$WORK/qtbase-src" "$WORK/qtbase-build"
  tar -xf "$DL/qtbase-everywhere-src-$QT_VERSION.tar.xz" -C "$WORK/qtbase-src" --strip-components=1
  cd "$WORK/qtbase-build"
  "$WORK/qtbase-src/configure" \
      -prefix "$PREFIX/qt6" \
      -release -opensource -confirm-license \
      -nomake examples -nomake tests \
      -no-feature-icu -no-feature-sql -no-feature-testlib -no-feature-vulkan \
      -openssl-runtime -I "$PREFIX/include" -L "$PREFIX/lib" \
      >"$LOG/qtbase-configure.log" 2>&1 \
    || { tail -40 "$LOG/qtbase-configure.log"; die "Qt 配置失败"; }
  ninja -j"$JOBS" >>"$LOG/qtbase.log" 2>&1 || { tail -40 "$LOG/qtbase.log"; die "Qt 编译失败"; }
  ninja install   >>"$LOG/qtbase.log" 2>&1 || die "Qt 安装失败"
  stamp qtbase; ok "Qt qtbase 完成"
}

# ---------------------------------------------------------------- Qt qttools（只要 lupdate/lrelease）
build_qttools() {
  if stamped qttools; then ok "qttools 已就绪"; return; fi
  say "构建 Qt $QT_VERSION / qttools（仅 linguist 工具）"
  fetch_qt "qttools-everywhere-src-$QT_VERSION.tar.xz"
  rm -rf "$WORK/qttools-src" "$WORK/qttools-build"
  mkdir -p "$WORK/qttools-src"
  tar -xf "$DL/qttools-everywhere-src-$QT_VERSION.tar.xz" -C "$WORK/qttools-src" --strip-components=1

  # qttools/src/CMakeLists.txt 用 QT_FEATURE_<name> 决定子目录，这里只保留 linguist
  cmake -S "$WORK/qttools-src" -B "$WORK/qttools-build" -G Ninja \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_INSTALL_PREFIX="$PREFIX/qt6" \
      -DCMAKE_PREFIX_PATH="$PREFIX/qt6" \
      -DFEATURE_assistant=OFF -DFEATURE_designer=OFF -DFEATURE_qdoc=OFF \
      -DFEATURE_qtattributionsscanner=OFF -DFEATURE_distancefieldgenerator=OFF \
      -DFEATURE_pixeltool=OFF -DFEATURE_qtplugininfo=OFF -DFEATURE_qtdiag=OFF \
      >"$LOG/qttools-configure.log" 2>&1 \
    || { tail -30 "$LOG/qttools-configure.log"; die "qttools 配置失败"; }

  if ! ninja -C "$WORK/qttools-build" -t targets 2>/dev/null | grep -q '^lupdate:'; then
    die "qttools 未生成 lupdate 目标，见 $LOG/qttools-configure.log"
  fi

  ninja -C "$WORK/qttools-build" -j"$JOBS" lupdate lrelease >>"$LOG/qttools.log" 2>&1 \
    || { tail -30 "$LOG/qttools.log"; die "qttools 编译失败"; }
  ninja -C "$WORK/qttools-build" install >>"$LOG/qttools.log" 2>&1 || true
  if [ ! -x "$PREFIX/qt6/bin/lrelease" ]; then die "未生成 lrelease，translations 无法构建"; fi
  stamp qttools; ok "qttools 完成"
}

# ---------------------------------------------------------------- GCC 11
# Deskflow 需要 C++20 的 `using enum`（GCC 11+）和数组版 make_shared（GCC 12+）。
# bullseye 只有 GCC 10、backports 也没有，只能自己编一个（一次性，约 30-50 分钟）。
build_gcc12() {
  if stamped gcc12; then ok "GCC 12 已就绪"; return; fi
  say "构建 GCC $GCC_VERSION（Deskflow 需要 C++20 using enum + 数组版 make_shared，GCC 12 起支持）"
  fetch "https://mirrors.tuna.tsinghua.edu.cn/gnu/gcc/gcc-$GCC_VERSION/gcc-$GCC_VERSION.tar.xz" \
        "gcc-$GCC_VERSION.tar.xz"
  rm -rf "$WORK/gcc-src" "$WORK/gcc-build"
  mkdir -p "$WORK/gcc-src" "$WORK/gcc-build"
  tar -xf "$DL/gcc-$GCC_VERSION.tar.xz" -C "$WORK/gcc-src" --strip-components=1
  cd "$WORK/gcc-build"
  "$WORK/gcc-src/configure" --prefix="$PREFIX/gcc12" \
      --enable-languages=c,c++ \
      --disable-multilib --disable-bootstrap \
      --disable-libsanitizer --disable-libssp --disable-werror \
      --with-system-zlib \
      >"$LOG/gcc12.log" 2>&1 \
    || { tail -30 "$LOG/gcc12.log"; die "GCC 配置失败"; }
  make -j"$JOBS"       >>"$LOG/gcc12.log" 2>&1 || { tail -30 "$LOG/gcc12.log"; die "GCC 编译失败"; }
  make install-strip   >>"$LOG/gcc12.log" 2>&1 || make install >>"$LOG/gcc12.log" 2>&1 || die "GCC 安装失败"
  [ -x "$PREFIX/gcc12/bin/g++" ] || die "GCC 12 未生成 g++"
  "$PREFIX/gcc12/bin/g++" --version | head -1 || true
  stamp gcc12; ok "GCC 12 完成"
}

# ---------------------------------------------------------------- Deskflow 本体
ver_field() { sed -n "s/^set(DESKFLOW_VERSION_$1 \([0-9]*\)).*/\1/p" "$SRC/CMakeLists.txt" | head -1; }
DESKFLOW_VERSION="$(ver_field MAJOR).$(ver_field MINOR).$(ver_field PATCH)"

build_deskflow() {
  say "准备可写源码副本（lupdate 需要回写 .ts，/src 是只读挂载）"
  rm -rf "$WORK/src" "$WORK/kylin-kvm-build" "$WORK/stage"
  mkdir -p "$WORK/src"
  tar -C "$SRC" --exclude=./.git --exclude=./.build-cache --exclude=./dist -cf - . \
    | tar -C "$WORK/src" -xf - || die "复制源码失败"

  say "配置 Deskflow $DESKFLOW_VERSION"
  export LD_LIBRARY_PATH="$PREFIX/gcc12/lib64:$PREFIX/gcc12/lib:${LD_LIBRARY_PATH:-}"
  cmake -S "$WORK/src" -B "$WORK/kylin-kvm-build" -G Ninja \
      -DCMAKE_BUILD_TYPE=Release \
      -DCMAKE_C_COMPILER="$PREFIX/gcc12/bin/gcc" \
      -DCMAKE_CXX_COMPILER="$PREFIX/gcc12/bin/g++" \
      -DCMAKE_INSTALL_PREFIX=/opt/kylin-kvm \
      -DCMAKE_PREFIX_PATH="$PREFIX/qt6;$PREFIX" \
      -DOPENSSL_ROOT_DIR="$PREFIX" \
      -DBUILD_INSTALLER=ON -DENABLE_WAYLAND="$WAYLAND" \
      -DCMAKE_INSTALL_RPATH=/opt/kylin-kvm/lib \
      -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON \
      -DCMAKE_EXE_LINKER_FLAGS="-Wl,-rpath-link,$PREFIX/lib/x86_64-linux-gnu -Wl,-rpath-link,$PREFIX/lib -Wl,-rpath-link,$PREFIX/lib64 -Wl,-rpath-link,$PREFIX/qt6/lib" \
      -DCMAKE_SHARED_LINKER_FLAGS="-Wl,-rpath-link,$PREFIX/lib/x86_64-linux-gnu -Wl,-rpath-link,$PREFIX/lib -Wl,-rpath-link,$PREFIX/lib64 -Wl,-rpath-link,$PREFIX/qt6/lib" \
      >"$LOG/deskflow-configure.log" 2>&1 \
    || { tail -50 "$LOG/deskflow-configure.log"; die "Deskflow 配置失败"; }
  say "编译 Deskflow（约 5-10 分钟）"
  cmake --build "$WORK/kylin-kvm-build" -j"$JOBS" >"$LOG/deskflow-build.log" 2>&1 \
    || { tail -50 "$LOG/deskflow-build.log"; die "Deskflow 编译失败"; }
  DESTDIR="$WORK/stage" cmake --install "$WORK/kylin-kvm-build" >>"$LOG/deskflow-build.log" 2>&1 \
    || die "Deskflow 安装到暂存目录失败"
  ok "Deskflow 构建完成"
}

# ---------------------------------------------------------------- 打包
package_deb() {
  say "组装自包含运行目录"
  local ROOT="$WORK/deb-root" APP
  rm -rf "$ROOT"; mkdir -p "$ROOT"
  cp -a "$WORK/stage/opt" "$ROOT/"
  if [ -d "$WORK/stage/usr" ]; then cp -a "$WORK/stage/usr" "$ROOT/"; fi

  APP="$ROOT/opt/kylin-kvm"
  mkdir -p "$APP/lib" "$APP/plugins" "$APP/translations" "$ROOT/usr/bin"

  # 桌面项/图标/metainfo 必须在 /usr/share 下才会出现在应用菜单
  local sub
  for sub in applications icons metainfo; do
    if [ -d "$APP/share/$sub" ]; then
      mkdir -p "$ROOT/usr/share"
      mv "$APP/share/$sub" "$ROOT/usr/share/"
    fi
  done

  # 依赖库在 prefix 下有三处可能：lib/、lib64/（OpenSSL）、lib/x86_64-linux-gnu/（meson）
  copy_libs() {
    local g d f
    for g in "$@"; do
      for d in "$PREFIX/lib" "$PREFIX/lib64" "$PREFIX/lib/x86_64-linux-gnu"; do
        if [ -d "$d" ]; then
          for f in "$d"/$g; do
            if [ -e "$f" ]; then cp -a "$f" "$APP/lib/" 2>/dev/null || true; fi
          done
        fi
      done
    done
  }

  # Qt 运行库
  cp -a "$PREFIX"/qt6/lib/libQt6*.so.6* "$APP/lib/" 2>/dev/null || true
  # OpenSSL 3：Qt 以 -openssl-runtime 方式在运行时 dlopen
  copy_libs 'libssl.so.3*' 'libcrypto.so.3*'
  # libei / libportal
  if [ "$WAYLAND" = "ON" ]; then copy_libs 'libei.so.1*' 'libportal.so.1*'; fi
  # glib（Kylin 只有 2.64，libportal 0.9.1 要 2.72）
  copy_libs 'libglib-2.0.so.0*' 'libgobject-2.0.so.0*' 'libgio-2.0.so.0*' 'libgmodule-2.0.so.0*'
  # GCC 11 运行时库（Kylin 自带 libstdc++ 来自 GCC 9，缺 GLIBCXX_3.4.29）
  copy_libs 'libstdc++.so.6*' 'libgcc_s.so.1'
  cp -a "$PREFIX/gcc12/lib64"/libstdc++.so.6* "$APP/lib/" 2>/dev/null || true
  cp -a "$PREFIX/gcc12/lib64"/libgcc_s.so.1   "$APP/lib/" 2>/dev/null || true
  # Kylin 只有 xkbcommon 0.10 且无 xkbregistry，必须自带 1.x 三件套
  cp -a /usr/lib/x86_64-linux-gnu/libxkbcommon.so.0*      "$APP/lib/" 2>/dev/null || true
  cp -a /usr/lib/x86_64-linux-gnu/libxkbcommon-x11.so.0*  "$APP/lib/" 2>/dev/null || true
  cp -a /usr/lib/x86_64-linux-gnu/libxkbregistry.so.0*    "$APP/lib/" 2>/dev/null || true

  # Qt 插件
  local p
  for p in platforms imageformats tls xcbglintegrations platforminputcontexts iconengines platformthemes; do
    if [ -d "$PREFIX/qt6/plugins/$p" ]; then cp -a "$PREFIX/qt6/plugins/$p" "$APP/plugins/"; fi
  done

  # Qt 自带中文翻译（qtbase_zh_CN.qm 等）
  cp -a "$PREFIX"/qt6/translations/qtbase_*.qm "$APP/translations/" 2>/dev/null || true

  cat > "$APP/bin/qt.conf" <<'EOF'
[Paths]
Prefix=..
Plugins=plugins
Libraries=lib
Translations=translations
EOF

  # 启动包装脚本：注入库路径，彻底不依赖系统 Qt
  local t
  for t in kylin-kvm kylin-kvm-core; do
    [ -x "$APP/bin/$t" ] || continue
    cat > "$ROOT/usr/bin/$t" <<EOF
#!/bin/sh
export LD_LIBRARY_PATH=/opt/kylin-kvm/lib\${LD_LIBRARY_PATH:+:\$LD_LIBRARY_PATH}
export QT_PLUGIN_PATH=/opt/kylin-kvm/plugins
exec /opt/kylin-kvm/bin/$t "\$@"
EOF
    chmod 755 "$ROOT/usr/bin/$t"
  done

  # ------------------------------------------------ 依赖计算
  say "校验运行库是否齐全"
  local missing
  missing="$(
    set +o pipefail
    for f in "$APP"/bin/*; do
      if [ -f "$f" ] && [ -x "$f" ]; then LD_LIBRARY_PATH="$APP/lib" ldd "$f" 2>/dev/null || true; fi
    done | grep 'not found' | sed 's/^\s*//'
  )" || true
  if [ -n "$missing" ]; then
    printf '%s\n' "$missing"
    die "有依赖库未能解析（见上），需补入 $APP/lib"
  fi
  ok "运行库齐全"

  say "计算 deb 运行依赖（只取直接 DT_NEEDED）"
  local deps
  deps="$(
    set +o pipefail
    {
      for f in "$APP"/bin/* "$APP"/lib/*.so* "$APP"/plugins/*/*.so; do
        if [ -f "$f" ]; then
          LC_ALL=C readelf -d "$f" 2>/dev/null | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p'
        fi
      done
    } | sort -u | while read -r n; do
        if [ -e "$APP/lib/$n" ]; then continue; fi
        p=$(ldconfig -p 2>/dev/null | awk -v s="$n" '$1==s {print $NF; exit}')
        if [ -z "$p" ]; then continue; fi
        dpkg -S "$(readlink -f "$p")" 2>/dev/null | cut -d: -f1
      done | sort -u | grep -vx 'libc6' | tr '\n' ',' | sed 's/,$//'
  )" || true
  if [ -z "$deps" ]; then die "依赖计算失败"; fi
  local depends="libc6 (>= 2.31), $deps"

  # 包名 kylin-kvm：Kylin 自带的 kylin-connectivity 声明了 Replaces/Breaks: deskflow，
  # 使用新名字既避开冲突，也便于从旧的 deskflow-local 平滑升级
  mkdir -p "$ROOT/DEBIAN"
  local size; size="$(du -sk "$ROOT" | cut -f1)"
  cat > "$ROOT/DEBIAN/control" <<EOF
Package: kylin-kvm
Version: $DESKFLOW_VERSION
Section: utils
Priority: optional
Architecture: amd64
Maintainer: local build <local@localhost>
Installed-Size: $size
Depends: $depends
Recommends: xkb-data
Replaces: deskflow-local
Description: Keyboard and mouse sharing utility (self-contained build)
 Deskflow lets you share one keyboard and mouse across multiple computers.
 This build bundles Qt 6 and its runtime dependencies so it can run on
 glibc 2.31 based distributions such as Kylin V10 SP1.
EOF

  cat > "$ROOT/DEBIAN/postinst" <<'EOF'
#!/bin/sh
set -e
if command -v update-desktop-database >/dev/null 2>&1; then
  update-desktop-database -q /usr/share/applications || true
fi
if command -v gtk-update-icon-cache >/dev/null 2>&1; then
  gtk-update-icon-cache -q -t -f /usr/share/icons/hicolor || true
fi
exit 0
EOF
  chmod 755 "$ROOT/DEBIAN/postinst"

  # 归一化权限：容器内以 root 构建，prefix 里的库/插件常是 600/700。
  # 原样打进 deb 后普通用户读不到库，启动即报 cannot open shared object file。
  say "归一化文件权限"
  find "$ROOT" -type d -exec chmod 755 {} +
  find "$ROOT" -type f -perm -u+x -exec chmod 755 {} +
  find "$ROOT" -type f ! -perm -u+x -exec chmod 644 {} +
  local unreadable
  unreadable="$(find "$ROOT" \( -type d ! -perm -o+rx -o -type f ! -perm -o+r \) -print 2>/dev/null || true)"
  if [ -n "$unreadable" ]; then
    printf '%s\n' "$unreadable"
    die "以上路径普通用户不可读，装完必然启动失败"
  fi
  ok "权限已归一化（目录 755 / 可执行 755 / 其余 644）"

  say "生成 deb"
  local deb="$DIST/kylin-kvm_${DESKFLOW_VERSION}_amd64.deb"
  dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$deb" >/dev/null || die "dpkg-deb 打包失败"
  ok "deb -> $deb ($(du -h "$deb" | cut -f1))"

  # 便携包：不安装也能在宿主机上冒烟测试
  tar -C "$ROOT/opt" -czf "$DIST/kylin-kvm-${DESKFLOW_VERSION}-portable-x86_64.tar.gz" kylin-kvm
  ok "便携包 -> $DIST/kylin-kvm-${DESKFLOW_VERSION}-portable-x86_64.tar.gz"

  printf '%s\n' "$depends" > "$DIST/kylin-kvm-${DESKFLOW_VERSION}-depends.txt"

  if [ -n "${HOST_UID:-}" ] && [ -n "${HOST_GID:-}" ]; then
    chown -R "$HOST_UID:$HOST_GID" "$DIST" 2>/dev/null || true
    chown -R "$HOST_UID:$HOST_GID" /cache 2>/dev/null || true
  fi
}

build_openssl
if [ "$WAYLAND" = "ON" ]; then build_libei; fi
build_glib
if [ "$WAYLAND" = "ON" ]; then build_libportal; fi
build_qtbase
build_qttools
build_gcc12
build_deskflow
package_deb

say "全部完成"
ls -lh "$DIST" | sed 's/^/    /'
