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

# 上游历史是否已嫁接：换机器 / 重新 clone 后 replace ref 不会跟着走，
# 丢了就再也 merge 不了上游，所以每次冒烟都提一句。
check_graft() {
  local root= f975885f62b8f4b31bdc4bec7d14550c0733a03a
  if git -C "$SRC" replace -l 2>/dev/null | grep -q .; then
    echo "   ok  上游历史已嫁接"
    return 0
  fi
  if git -C "$SRC" merge-base HEAD upstream/master >/dev/null 2>&1; then
    echo "   ok  与上游有共同祖先（已合并过上游，replace ref 可选）"
    return 0
  fi
  if ! git -C "$SRC" remote get-url upstream >/dev/null 2>&1; then
    echo "   !!  未配置 upstream 远端，无法同步上游"
    echo "       修复：git remote add upstream https://github.com/deskflow/deskflow.git"
  fi
  echo "   !!  未检测到 graft：当前仓库无法 merge 上游"
  echo "       修复：git replace --graft $root 80221f0f7"
  echo "       详见 docs/UPSTREAM-SYNC.md"
  return 0
}

echo "== 启动 $BIN"
LD_LIBRARY_PATH="$BUNDLE/lib" QT_PLUGIN_PATH="$BUNDLE/plugins" "$BIN" --tray >"$LOG" 2>&1 &  # 用 --tray：顺便验证静默启动也会拉起 core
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
  [ -S /tmp/kylin-kvm-gui ] && break
  sleep 0.5
done
[ -S /tmp/kylin-kvm-gui ] || fail "主程序没有监听 kylin-kvm-gui"
[ -S /tmp/deskflow-gui ] || fail "没有监听旧 socket（旧插件会失效）"

sleep 1

python3 - "$SRC" <<'PY' || exit 1
import socket, sys, time

def ask(req: bytes) -> bytes:
    s = socket.socket(socket.AF_UNIX, socket.SOCK_STREAM)
    s.settimeout(3)
    s.connect("/tmp/kylin-kvm-gui")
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

check_graft

# 静默启动后必须真的监听 24800，否则对端永远连不上
if python3 -c "import socket; socket.create_connection(('127.0.0.1', 24800), 3).close()" 2>/dev/null; then
  echo "   ok  --tray 启动后 core 在监听 24800"
else
  fail "--tray 启动后没有监听 24800（core 没起来）"
fi

# 传输层自测（headless，几秒）：uniquePath / 接入许可 / 双向 8MB 传输
if [ -x "$SRC/scripts/run-tests.sh" ]; then
  echo "== 传输层自测"
  "$SRC/scripts/run-tests.sh" >/tmp/kylin-kvm-tests.log 2>&1 || { echo "   !!  自测失败，详见 /tmp/kylin-kvm-tests.log"; tail -12 /tmp/kylin-kvm-tests.log; exit 1; }
  echo "   ok  传输层自测通过"
fi

echo "== 冒烟通过"
