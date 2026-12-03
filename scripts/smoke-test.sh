#!/usr/bin/env bash
# 冒烟测试：启动 GUI → 用本地 socket 走一遍插件协议 → 退出。
# 主要防"功能还在但没接上线"这类回归（比如事件过滤器漏装、IPC 分支被删）。
#
# 用法：scripts/smoke-test.sh [可执行文件路径]
#   默认用 .native-build 里最新的构建产物。
set -uo pipefail

SRC=$(cd "$(dirname "$0")/.." && pwd)
BIN=${1:-}

if [ -z "$BIN" ]; then
  BIN=$(ls -t "$SRC"/.native-build/build-*/bin/kylin-kvm 2>/dev/null | head -1)
fi
[ -x "$BIN" ] || { echo "找不到可执行文件：$BIN"; exit 2; }

BUNDLE=$(cd "$(dirname "$BIN")/.." && pwd)
LOG=$SRC/.verify/smoke.log
mkdir -p "$SRC/.verify"

echo "== 启动 $BIN"
LD_LIBRARY_PATH="$BUNDLE/lib" QT_PLUGIN_PATH="$BUNDLE/plugins" "$BIN" >"$LOG" 2>&1 &
APP_PID=$!

cleanup() {
  kill "$APP_PID" 2>/dev/null
  wait "$APP_PID" 2>/dev/null
}
trap cleanup EXIT

fail() {
  echo "!! $1"
  echo "---- 日志尾部 ----"
  tail -20 "$LOG"
  exit 1
}

# 等本地 socket 起来（最多 20 秒）
for _ in $(seq 1 40); do
  [ -S /tmp/deskflow-gui ] && break
  sleep 0.5
done
[ -S /tmp/deskflow-gui ] || fail "主程序没有监听 deskflow-gui"

sleep 1

python3 - "$SRC" <<'PY' || exit 1
import socket, sys, time

def ask(req: bytes) -> bytes:
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(3)
    s.connect("/tmp/deskflow-gui")
    s.sendall(req)
    data = s.recv(200)
    s.close()
    return data

errors = []

hello = ask(b"KVMKVM HELLO\n")
if not hello.startswith(b"OK "):
    errors.append(f"HELLO 失败：{hello!r}")

listing = ask(b"KVMKVM LIST\n")
if not listing.startswith(b"OK"):
    errors.append(f"LIST 失败：{listing!r}")

bad = ask(b"KVMKVM {\"cmd\":\"nope\"}\n")
if not bad.startswith(b"ERR"):
    errors.append(f"未知命令应返回 ERR，实际：{bad!r}")

if errors:
    print("\n".join("!! " + e for e in errors))
    sys.exit(1)

print(f"   ok  HELLO -> {hello.strip().decode()}")
print(f"   ok  LIST  -> {listing.strip().decode()}")
print("   ok  未知命令被拒绝")
PY

# 进程还活着才算过（避免启动即崩）
sleep 1
kill -0 "$APP_PID" 2>/dev/null || fail "主程序启动后退出了"

echo "== 冒烟通过"
