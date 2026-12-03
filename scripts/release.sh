#!/usr/bin/env bash
# 发版：develop → main → 打 tag → 打包 →（可选）推送
#
# 用法：
#   scripts/release.sh --dry-run        # 只打印将要做什么
#   KYLIN_REV=2 scripts/release.sh      # 正式发 1.27.0+kylin2
#   KYLIN_REV=2 scripts/release.sh --push   # 顺便推 origin
#
# 约定（见 docs/GIT-WORKFLOW.md）：
#   - 本地修订号只影响 deb 版本后缀，不动上游版本号；
#   - tag 用连字符：v1.27.0-kylin2（带 + 会让 CMake 的 git describe 解析错位）。
set -euo pipefail

SRC=$(cd "$(dirname "$0")/.." && pwd)
cd "$SRC"

DRY_RUN=0
PUSH=0
for arg in "$@"; do
  case "$arg" in
    --dry-run) DRY_RUN=1 ;;
    --push) PUSH=1 ;;
    *) echo "未知参数：$arg"; exit 2 ;;
  esac
done

say() { printf '\033[1;36m==> %s\033[0m\n' "$*"; }
die() { printf '\033[1;31m    !! %s\033[0m\n' "$*" >&2; exit 1; }
run() {
  if [ "$DRY_RUN" = 1 ]; then
    printf '    [dry-run] %s\n' "$*"
  else
    eval "$@"
  fi
}

# ---------- 1. 版本号 ----------
ver() { sed -n "s/^set(DESKFLOW_VERSION_$1 \([0-9]*\)).*/\1/p" CMakeLists.txt | head -1; }
VERSION="$(ver MAJOR).$(ver MINOR).$(ver PATCH)"
KYLIN_REV="${KYLIN_REV:-$(sed -n 's/^set(KYLIN_REV \([0-9]*\).*/\1/p' CMakeLists.txt | head -1)}"
KYLIN_REV="${KYLIN_REV:-1}"
TAG="v${VERSION}-kylin${KYLIN_REV}"
DEB="dist-native/kylin-kvm_${VERSION}+kylin${KYLIN_REV}_amd64.deb"

say "发版 $VERSION+kylin$KYLIN_REV（tag: $TAG）"

# ---------- 2. 前置检查 ----------
[ "$(git rev-parse --abbrev-ref HEAD)" = "develop" ] || die "当前不在 develop 分支"
[ -z "$(git status --porcelain)" ] || die "工作区不干净，先提交或 stash"
git rev-parse -q --verify "refs/tags/$TAG" >/dev/null && die "tag $TAG 已存在"
[ "$(git rev-list --count main..develop)" -gt 0 ] || die "develop 没有新提交，不需要发版"

if [ -x scripts/smoke-test.sh ]; then
  say "冒烟 + 传输自测"
  run scripts/smoke-test.sh
fi

# ---------- 3. 合并到 main 并打 tag ----------
say "合并 develop → main"
run git switch main
run "git merge --no-ff develop -m 'release: $VERSION+kylin$KYLIN_REV'"
run "git tag -a $TAG -m '麒麟跨屏键鼠 $VERSION+kylin$KYLIN_REV'"
run git switch develop

# ---------- 4. 打包 ----------
say "打包"
run "KYLIN_REV=$KYLIN_REV bash scripts/build-native.sh"

if [ "$DRY_RUN" = 0 ]; then
  [ -f "$DEB" ] || die "没有找到产物：$DEB"
  ls -lh "$DEB" | awk '{print "    产物:", $9, "("$5")"}'
fi

# ---------- 5. 推送 ----------
if [ "$PUSH" = 1 ]; then
  say "推送到 origin（token 放环境变量 GH_PAT）"
  [ -n "${GH_PAT:-}" ] || die "没有设置 GH_PAT"
  run "GIT_TERMINAL_PROMPT=0 git -c credential.helper='!f() { echo username=x-access-token; echo password=\$GH_PAT; }; f' push origin main:main $TAG:refs/tags/$TAG"
fi

say "完成：$VERSION+kylin$KYLIN_REV（记得回 develop 继续开发）"
