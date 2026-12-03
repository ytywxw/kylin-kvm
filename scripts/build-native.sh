#!/usr/bin/env bash
# 在宿主机复用 .build-cache/prefix 里的 Qt6/GCC12/OpenSSL/libei/libportal，
# 编译当前源码并打出自包含 amd64 deb；不依赖 Docker、不改动系统目录。
set -euo pipefail

SRC=/home/kylin/WorkBuddy/deskflow
WORK=$SRC/.native-build
VENV=/home/kylin/.workbuddy/binaries/python/envs/default
PREFIX=$WORK/prefix
SYSROOT=$WORK/sysroot
TS=${RESUME_TS:-$(date +%s)}
BUILD=$WORK/build-$TS
STAGE=$WORK/stage-$TS
SRCCOPY=$WORK/src-$TS
DIST=${DIST_OUT:-$SRC/dist-native}
LOG=$WORK/build.log

# 沙箱/嵌入式的 /tmp 常常只有 10M，dpkg-deb 压缩时会写临时文件到 $TMPDIR，
# 不重定向就会以「设备上没有空间」失败
export TMPDIR=$WORK/tmp
mkdir -p "$TMPDIR"

export PATH="$VENV/bin:$SYSROOT/usr/bin:$PREFIX/qt6/bin:$PREFIX/gcc12/bin:$PATH"
export LD_LIBRARY_PATH="$PREFIX/gcc12/lib64:$PREFIX/gcc12/lib:$PREFIX/lib:$PREFIX/lib/x86_64-linux-gnu:${LD_LIBRARY_PATH:-}"
export PKG_CONFIG_PATH="$SYSROOT/usr/lib/x86_64-linux-gnu/pkgconfig:$SYSROOT/usr/share/pkgconfig:$PREFIX/lib/pkgconfig:$PREFIX/lib/x86_64-linux-gnu/pkgconfig:$PREFIX/lib64/pkgconfig"

wipe() { "$VENV/bin/python" -c 'import shutil,sys; shutil.rmtree(sys.argv[1], ignore_errors=True)' "$1"; }
say() { printf '\n\033[1;36m==> %s\033[0m\n' "$*" | tee -a "$LOG"; }
ok()  { printf '\033[1;32m    ok  %s\033[0m\n' "$*" | tee -a "$LOG"; }
die() { printf '\033[1;31m    !!  %s\033[0m\n' "$*" >&2 | tee -a "$LOG"; exit 1; }

mkdir -p "$WORK" "$DIST"
: > "$LOG"

if [ -z "${RESUME_TS:-}" ]; then
  say "复制源码到可写目录"
  mkdir -p "$SRCCOPY"
  tar -C "$SRC" --exclude=./.git --exclude=./.build-cache --exclude=./.native-build \
      --exclude=./dist --exclude=./dist-native --exclude=./.verify -cf - . | tar -C "$SRCCOPY" -xmf -
else
  say "续编已有构建目录 $BUILD"
fi

# Qt6 SVG 模块：界面里所有图标都是 .svg，缺这个模块会没有托盘图标、按钮也变空白。
# qtbase 源码包里不含 svg，需要单独补一个模块进 prefix（幂等，已装则跳过）。
ensure_qtsvg() {
  [ -f "$PREFIX/qt6/lib/libQt6Svg.so.6" ] && return 0
  say "补装 Qt6 SVG 模块"
  local tbz=$WORK/qtsvg-6.7.3.tar.xz src=$WORK/qtsvg-src
  if [ ! -d "$src" ]; then
    [ -s "$tbz" ] || curl -fL --retry 3 --connect-timeout 20 -o "$tbz" \
      https://download.qt.io/archive/qt/6.7/6.7.3/submodules/qtsvg-everywhere-src-6.7.3.tar.xz \
      || die "qtsvg 下载失败"
    mkdir -p "$src"
    tar -C "$src" --strip-components=1 -xmf "$tbz" || die "qtsvg 解包失败"
  fi
  # Qt6Gui 的 config 会 find_package(OpenGL)，这里的开发文件都在本地 sysroot 里
  "$VENV/bin/cmake" -S "$src" -B "$WORK/qtsvg-build" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_INSTALL_PREFIX="$PREFIX/qt6" \
    -DCMAKE_PREFIX_PATH="$PREFIX/qt6;$SYSROOT/usr" \
    -DCMAKE_INCLUDE_PATH="$SYSROOT/usr/include" \
    -DCMAKE_LIBRARY_PATH="$SYSROOT/usr/lib/x86_64-linux-gnu" \
    -DCMAKE_C_FLAGS="-I$SYSROOT/usr/include" \
    -DCMAKE_CXX_FLAGS="-I$SYSROOT/usr/include" \
    -DOPENGL_opengl_LIBRARY="$SYSROOT/usr/lib/x86_64-linux-gnu/libGL.so" \
    -DOPENGL_glx_LIBRARY="$SYSROOT/usr/lib/x86_64-linux-gnu/libGLX.so" \
    -DOPENGL_gl_LIBRARY="$SYSROOT/usr/lib/x86_64-linux-gnu/libGL.so" \
    -DOPENGL_INCLUDE_DIR="$SYSROOT/usr/include" \
    -DQT_BUILD_TESTS=OFF -DQT_BUILD_EXAMPLES=OFF \
    >"$WORK/qtsvg-configure.log" 2>&1 || { tail -30 "$WORK/qtsvg-configure.log"; die "qtsvg 配置失败"; }
  "$VENV/bin/cmake" --build "$WORK/qtsvg-build" -j"$(nproc)" >"$WORK/qtsvg-build.log" 2>&1 \
    || { tail -30 "$WORK/qtsvg-build.log"; die "qtsvg 编译失败"; }
  "$VENV/bin/cmake" --install "$WORK/qtsvg-build" >"$WORK/qtsvg-install.log" 2>&1 \
    || { tail -20 "$WORK/qtsvg-install.log"; die "qtsvg 安装失败"; }
  ok "Qt6Svg + qsvg 插件已就位"
}

ensure_qtsvg

DESKFLOW_VERSION="$(sed -n 's/^set(DESKFLOW_VERSION_MAJOR \([0-9]*\)).*/\1/p' "$SRCCOPY/CMakeLists.txt" | head -1).$(sed -n 's/^set(DESKFLOW_VERSION_MINOR \([0-9]*\)).*/\1/p' "$SRCCOPY/CMakeLists.txt" | head -1).$(sed -n 's/^set(DESKFLOW_VERSION_PATCH \([0-9]*\)).*/\1/p' "$SRCCOPY/CMakeLists.txt" | head -1)"
# deb 版本 = 上游版本 + 本地修订（1.27.0+kylin1），排序上
# 1.27.0 < 1.27.0+kylin1 < 1.27.1，跟随上游的同时区分本地构建
KYLIN_REV="${KYLIN_REV:-$(sed -n 's/^set(KYLIN_REV \([0-9]*\).*/\1/p' "$SRCCOPY/CMakeLists.txt" | head -1)}"
KYLIN_REV="${KYLIN_REV:-1}"
DEB_VERSION="${DESKFLOW_VERSION}+kylin${KYLIN_REV}"

say "编译 Deskflow $DESKFLOW_VERSION（本地修订 +kylin${KYLIN_REV}）"

LINK_DIRS="-L$SYSROOT/usr/lib/x86_64-linux-gnu -Wl,-rpath-link,$PREFIX/lib/x86_64-linux-gnu -Wl,-rpath-link,$PREFIX/lib -Wl,-rpath-link,$PREFIX/gcc12/lib64 -Wl,-rpath-link,$PREFIX/qt6/lib -Wl,-rpath-link,$SYSROOT/usr/lib/x86_64-linux-gnu"

if [ -z "${RESUME_TS:-}" ]; then
  "$VENV/bin/cmake" -S "$SRCCOPY" -B "$BUILD" -G Ninja \
    -DCMAKE_BUILD_TYPE=Release \
    -DCMAKE_C_FLAGS="-I$SYSROOT/usr/include" \
    -DCMAKE_CXX_FLAGS="-I$SYSROOT/usr/include" \
    -DCMAKE_C_COMPILER="$PREFIX/gcc12/bin/gcc" \
    -DCMAKE_CXX_COMPILER="$PREFIX/gcc12/bin/g++" \
    -DCMAKE_INSTALL_PREFIX=/opt/kylin-kvm \
    -DCMAKE_PREFIX_PATH="$PREFIX/qt6;$PREFIX;$SYSROOT/usr" \
    -DCMAKE_INCLUDE_PATH="$SYSROOT/usr/include" \
    -DCMAKE_LIBRARY_PATH="$SYSROOT/usr/lib/x86_64-linux-gnu" \
    -DOPENSSL_ROOT_DIR="$PREFIX" \
    -DBUILD_INSTALLER=ON -DENABLE_WAYLAND=ON \
    -DCMAKE_INSTALL_RPATH=/opt/kylin-kvm/lib \
    -DCMAKE_BUILD_WITH_INSTALL_RPATH=ON \
    -DCMAKE_EXE_LINKER_FLAGS="$LINK_DIRS" \
    -DCMAKE_SHARED_LINKER_FLAGS="$LINK_DIRS" \
    >"$WORK/configure.log" 2>&1 \
    || { tail -60 "$WORK/configure.log"; die "CMake 配置失败"; }
fi

# CMake cache 会记住上次的 KYLIN_REV（RESUME_TS 复用构建目录时尤其明显），
# 这里每次强制刷新，保证程序内显示的版本与 deb 版本一致。
"$VENV/bin/cmake" -S "$SRCCOPY" -B "$BUILD" -DKYLIN_REV="$KYLIN_REV" >"$WORK/reconfigure.log" 2>&1 \
  || { tail -20 "$WORK/reconfigure.log"; die "重新配置失败（KYLIN_REV）"; }

"$VENV/bin/cmake" --build "$BUILD" -j"$(nproc)" >"$WORK/compile.log" 2>&1 \
  || { tail -60 "$WORK/compile.log"; die "编译失败"; }
ok "编译完成"

DESTDIR="$STAGE" "$VENV/bin/cmake" --install "$BUILD" >"$WORK/install.log" 2>&1 \
  || { tail -40 "$WORK/install.log"; die "安装到暂存目录失败"; }

# ---------------------------------------------------------------- 打包
say "组装自包含运行目录"
ROOT=$WORK/deb-root-$TS-$(date +%s%N)
APP=$ROOT/opt/kylin-kvm
mkdir -p "$ROOT"
cp -a --no-preserve=ownership,timestamps "$STAGE/opt" "$ROOT/"
[ -d "$STAGE/usr" ] && cp -a --no-preserve=ownership,timestamps "$STAGE/usr" "$ROOT/"
mkdir -p "$APP/lib" "$APP/plugins" "$APP/translations" "$ROOT/usr/bin"

for sub in applications icons metainfo; do
  if [ -d "$APP/share/$sub" ]; then
    mkdir -p "$ROOT/usr/share"
    mv "$APP/share/$sub" "$ROOT/usr/share/"
  fi
done

# 登录后自动启动（收在托盘里，不影响桌面）
mkdir -p "$ROOT/etc/xdg/autostart"
cat > "$ROOT/etc/xdg/autostart/kylin-kvm.desktop" <<'AUTOSTART'
[Desktop Entry]
Type=Application
Name=麒麟跨屏键鼠
Name[zh_CN]=麒麟跨屏键鼠
Comment=Start Kylin KVM at login
Comment[zh_CN]=登录后自动启动麒麟跨屏键鼠
Exec=kylin-kvm --tray
Icon=kylin-kvm
Terminal=false
NoDisplay=true
X-GNOME-Autostart-enabled=true
AUTOSTART

say "编译 peony 右键菜单插件"
# 插件是 Qt5 的（peony 本身就是 Qt5），和主程序的 Qt6 互不影响。
# peony 的头文件已内置在 src/plugins/peony-menu/include，不需要 libpeony-dev；
# 需要的是 qtbase5-dev（moc + Qt5 头文件）。系统没装时，用 $WORK/qt5dev 里解包的那份。
PLUGIN_DIR=$ROOT/usr/lib/x86_64-linux-gnu/peony-extensions
QT5_SYS=/usr/include/x86_64-linux-gnu/qt5
QT5_LOCAL=$WORK/qt5dev/root/usr/include/x86_64-linux-gnu/qt5
QT5_INC=""
MOC_BIN=""
QT5_LIBS=""

if [ -d "$QT5_SYS/QtWidgets" ]; then
  QT5_INC=$QT5_SYS
  MOC_BIN=$(command -v moc || true)
  [ -z "$MOC_BIN" ] && [ -x /usr/lib/qt5/bin/moc ] && MOC_BIN=/usr/lib/qt5/bin/moc
  QT5_LIBS="-lQt5Widgets -lQt5Gui -lQt5Network -lQt5Core"
elif [ -d "$QT5_LOCAL/QtWidgets" ]; then
  QT5_INC=$QT5_LOCAL
  MOC_BIN=$WORK/qt5dev/root/usr/lib/qt5/bin/moc
  # dev 包里的 .so 只是指向 5.12.x 的符号链接，目标在系统里，这里另建一层链接
  mkdir -p "$WORK/qt5libs"
  for l in Qt5Core Qt5Gui Qt5Widgets Qt5Network; do
    [ -e "$WORK/qt5libs/lib$l.so" ] || ln -sf "/lib/x86_64-linux-gnu/lib$l.so.5" "$WORK/qt5libs/lib$l.so"
  done
  QT5_LIBS="-L$WORK/qt5libs -lQt5Widgets -lQt5Gui -lQt5Network -lQt5Core"
fi

PLUGIN_BUILT=0
if [ -n "$QT5_INC" ] && [ -n "$MOC_BIN" ] && [ -x "$MOC_BIN" ]; then
  mkdir -p "$WORK/plugin" "$PLUGIN_DIR"
  "$MOC_BIN" -I "$SRCCOPY/src/plugins/peony-menu/include" -I "$SRCCOPY/src/plugins/peony-menu" \
    "$SRCCOPY/src/plugins/peony-menu/kylin_kvm_menu_plugin.cpp" -o "$WORK/plugin/kylin_kvm_menu_plugin.moc"
  g++ -std=c++17 -fPIC -shared -o "$PLUGIN_DIR/libkylin-kvm-menu-plugin.so" \
    "$SRCCOPY/src/plugins/peony-menu/kylin_kvm_menu_plugin.cpp" \
    -I "$SRCCOPY/src/plugins/peony-menu/include" -I "$WORK/plugin" \
    -I "$QT5_INC" -I "$QT5_INC/QtCore" -I "$QT5_INC/QtGui" \
    -I "$QT5_INC/QtWidgets" -I "$QT5_INC/QtNetwork" \
    $QT5_LIBS || die "peony 插件编译失败"
  PLUGIN_BUILT=1
  ok "peony 菜单插件已编译"
else
  printf '    跳过（缺少 Qt5 头文件 / moc）\n'
fi

copy_libs() {
  local g d f
  for g in "$@"; do
    for d in "$PREFIX/lib" "$PREFIX/lib64" "$PREFIX/lib/x86_64-linux-gnu" "$SYSROOT/usr/lib/x86_64-linux-gnu"; do
      [ -d "$d" ] || continue
      for f in "$d"/$g; do
        [ -e "$f" ] && cp -a --no-preserve=ownership,timestamps "$f" "$APP/lib/" 2>/dev/null || true
      done
    done
  done
}

cp -a --no-preserve=ownership,timestamps "$PREFIX"/qt6/lib/libQt6*.so.6* "$APP/lib/" 2>/dev/null || true
copy_libs 'libssl.so.3*' 'libcrypto.so.3*'
copy_libs 'libei.so.1*' 'libportal.so.1*'
copy_libs 'libglib-2.0.so.0*' 'libgobject-2.0.so.0*' 'libgio-2.0.so.0*' 'libgmodule-2.0.so.0*'
copy_libs 'libstdc++.so.6*' 'libgcc_s.so.1'
cp -a --no-preserve=ownership,timestamps "$PREFIX/gcc12/lib64"/libstdc++.so.6* "$APP/lib/" 2>/dev/null || true
cp -a --no-preserve=ownership,timestamps "$PREFIX/gcc12/lib64"/libgcc_s.so.1   "$APP/lib/" 2>/dev/null || true
# Kylin 只有 xkbcommon 0.10 且无 xkbregistry，必须自带 1.x 三件套 + wayland-client
copy_libs 'libxkbcommon.so.0*' 'libxkbcommon-x11.so.0*' 'libxkbregistry.so.0*' 'libwayland-client.so.0*'

for p in platforms imageformats tls xcbglintegrations platforminputcontexts iconengines platformthemes; do
  [ -d "$PREFIX/qt6/plugins/$p" ] && cp -a --no-preserve=ownership,timestamps "$PREFIX/qt6/plugins/$p" "$APP/plugins/"
done
cp -a --no-preserve=ownership,timestamps "$PREFIX"/qt6/translations/qtbase_*.qm "$APP/translations/" 2>/dev/null || true

cat > "$APP/bin/qt.conf" <<'EOF'
[Paths]
Prefix=..
Plugins=plugins
Libraries=lib
Translations=translations
EOF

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

say "校验运行库是否齐全"
missing="$(
  set +o pipefail
  for f in "$APP"/bin/*; do
    [ -f "$f" ] && [ -x "$f" ] && LD_LIBRARY_PATH="$APP/lib" ldd "$f" 2>/dev/null || true
  done | grep 'not found' | sed 's/^\s*//'
)" || true
[ -n "$missing" ] && { printf '%s\n' "$missing"; die "有依赖库未能解析"; }
ok "运行库齐全"

say "计算 deb 运行依赖（只取直接 DT_NEEDED）"
deps="$(
  set +o pipefail
  {
    for f in "$APP"/bin/* "$APP"/lib/*.so* "$APP"/plugins/*/*.so; do
      [ -f "$f" ] && LC_ALL=C readelf -d "$f" 2>/dev/null | sed -n 's/.*NEEDED.*\[\(.*\)\]/\1/p'
    done
  } | sort -u | while read -r n; do
      [ -e "$APP/lib/$n" ] && continue
      p=$(ldconfig -p 2>/dev/null | awk -v s="$n" '$1==s {print $NF; exit}')
      [ -z "$p" ] && continue
      dpkg -S "$(readlink -f "$p")" 2>/dev/null | cut -d: -f1
    done | sort -u | grep -vx 'libc6' | tr '\n' ',' | sed 's/,$//'
)" || true
[ -z "$deps" ] && die "依赖计算失败"
depends="libc6 (>= 2.31), $deps"
if [ "${PLUGIN_BUILT:-0}" = "1" ]; then
  depends="$depends, libqt5core5a, libqt5gui5, libqt5widgets5, libqt5network5"
fi

mkdir -p "$ROOT/DEBIAN"
size="$(du -sk "$ROOT" | cut -f1)"
cat > "$ROOT/DEBIAN/control" <<EOF
Package: kylin-kvm
Version: $DEB_VERSION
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

# 构建前缀里的库/插件是 root umask 077 装的（600/700），cp -a 会原样带进 deb。
# 装到目标机后普通用户读不到库，启动即报 cannot open shared object file。
say "归一化文件权限"
find "$ROOT" -type d -exec chmod 755 {} +
find "$ROOT" -type f -perm -u+x -exec chmod 755 {} +
find "$ROOT" -type f ! -perm -u+x -exec chmod 644 {} +
unreadable="$(find "$ROOT" \( -type d ! -perm -o+rx -o -type f ! -perm -o+r \) -print 2>/dev/null || true)"
if [ -n "$unreadable" ]; then
  printf '%s\n' "$unreadable"
  die "以上路径普通用户不可读，装完必然启动失败"
fi
ok "权限已归一化（目录 755 / 可执行 755 / 其余 644）"

# 校验：二进制里内嵌的 kPackageVersion 必须与 deb 版本一致
if ! strings "$BUILD/bin/kylin-kvm" 2>/dev/null | grep -qx "${DEB_VERSION}"; then
  die "版本不一致：程序内应该是 ${DEB_VERSION}（检查 KYLIN_REV 是否被缓存）"
fi

say "生成 deb"
deb="$DIST/kylin-kvm_${DEB_VERSION}_amd64.deb"
dpkg-deb --root-owner-group -Zxz --build "$ROOT" "$deb" >/dev/null || die "dpkg-deb 打包失败"
ok "deb -> $deb"

tar -C "$ROOT/opt" -czf "$DIST/kylin-kvm-${DEB_VERSION}-portable-x86_64.tar.gz" kylin-kvm
ok "便携包 -> $DIST/kylin-kvm-${DEB_VERSION}-portable-x86_64.tar.gz"
printf '%s\n' "$depends" > "$DIST/kylin-kvm-${DEB_VERSION}-depends.txt"

say "全部完成"
ls -lh "$DIST"
