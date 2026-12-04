#!/usr/bin/env bash
# 传输层自测：moc + 编一个独立可执行文件，headless 跑。
# 覆盖 uniquePath、服务端接入许可、客户端异步发送（8MB）。
set -euo pipefail

SRC=$(cd "$(dirname "$0")/.." && pwd)
QT=${QT_PREFIX:-$SRC/.native-build/prefix/qt6}
OUT=$SRC/.verify/tests
mkdir -p "$OUT"

MOC=$QT/libexec/moc
[ -x "$MOC" ] || MOC=$QT/bin/moc
[ -x "$MOC" ] || { echo "找不到 moc（找过 $QT/libexec 和 $QT/bin）"; exit 2; }

echo "== moc"
for h in FileTransferServer FileTransferClient; do
  "$MOC" "$SRC/src/lib/gui/transfer/$h.h" -o "$OUT/moc_$h.cpp"
done

echo "== 编译"
g++ -std=c++17 -fPIC -O1 \
  "$SRC/tests/transfer_selftest.cpp" \
  "$SRC/src/lib/gui/transfer/FileTransferServer.cpp" \
  "$SRC/src/lib/gui/transfer/FileTransferClient.cpp" \
  "$OUT/moc_FileTransferServer.cpp" \
  "$OUT/moc_FileTransferClient.cpp" \
  -I "$SRC/src/lib/gui" -I "$SRC/src/lib" \
  -I "$QT/include" -I "$QT/include/QtCore" -I "$QT/include/QtNetwork" \
  -L "$QT/lib" -lQt6Network -lQt6Core -pthread \
  -o "$OUT/transfer_selftest"

echo "== 运行"
LD_LIBRARY_PATH="$QT/lib" "$OUT/transfer_selftest"
