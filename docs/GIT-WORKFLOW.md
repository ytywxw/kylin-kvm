# 分支与发布流程

## 分支

| 分支 | 用途 | 规则 |
|---|---|---|
| `main` | 发布线 | 只从 `develop` 合并；只在 `main` 上打版本 tag |
| `develop` | 日常开发 | 所有功能/修复先合到这里；同步上游也在这里做 |
| `feature/*`、`fix/*` | 短分支 | 从 `develop` 拉，合完即删 |

```
feature/xxx ──┐
              ├─→ develop ──(发版合并)──→ main ──(tag)──→ 打包
fix/yyy ──────┘         ↑
                   upstream/master（按需 merge）
```

## 同步上游

```bash
git switch develop
env -u https_proxy -u http_proxy git fetch upstream master
git merge upstream/master          # 目标：0 冲突
scripts/smoke-test.sh              # 必跑
```

冲突规律与注意事项见 `docs/UPSTREAM-SYNC.md`。核心纪律两条：

1. 尽量不改 `src/lib/{deskflow,server,client,net,io,arch,base,common,platform}`；
2. 要删上游文件时，优先用"构建排除"而不是 `git rm`。

## 版本号

- `CMakeLists.txt` 的 `DESKFLOW_VERSION_MAJOR/MINOR/PATCH` = **上游版本**（当前 1.27.0）；
- `CMakeLists.txt` 的 `KYLIN_REV` = 本地修订号（当前 1）；
  **开发期间固定不变**，只有正式发版才 +1——否则每次测试都生成一个新版本号，
  既污染包列表，也让"第一个发布版"无从确认；
- deb 包版本 = `1.27.0+kylin1`，由 `scripts/build-native.sh` 拼；
- 程序内显示 `kPackageVersion`（关于窗口 / 日志首行 / `--version`）。

排序：`1.27.0 < 1.27.0+kylin1 < 1.27.1`。

> tag 用 `v1.27.0-kylin1`（**连字符**）。不能用 `+`：`CMakeLists.txt` 用
> `git describe` 拆版本，`+` 会让 PATCH 的 `[0-9]+-` 匹配错位（实测 `v1.27.0+kylin1`
> 会解析成 1.27.1）。连字符形式实测解析为 1.27.0.0，正常。

## 发版

```bash
# 1. develop 上确认干净、冒烟通过
scripts/smoke-test.sh

# 2. 合到 main 并打 tag
git switch main && git merge --no-ff develop
git tag -a v1.27.0-kylin2 -m "麒麟跨屏键鼠 1.27.0+kylin2"

# 3. 打包（KYLIN_REV 与 tag 的后缀保持一致）
KYLIN_REV=2 scripts/build-native.sh
# 产物：dist-native/kylin-kvm_1.27.0+kylin2_amd64.deb

# 4. 回 develop 继续开发
git switch develop
```

## 备份

历史重写类操作（filter-repo 等）前必须先备份：

```bash
git bundle create ../deskflow-backup-$(date +%Y%m%d).bundle --all
```

**当前结论：不做历史重写。** 实测 filter-repo 会改变所有上游提交的 SHA，
导致与 upstream 的共同祖先再次断裂（详见 `docs/UPSTREAM-SYNC.md`）。
仓库体积靠 `git gc --prune=now` 维护即可。

## 远端

| 远端 | 地址 | 用途 |
|---|---|---|
| `origin` | https://github.com/ytywxw/kylin-kvm | 我们自己的仓库（main / develop / tag） |
| `upstream` | https://github.com/deskflow/deskflow | 只读，用于同步上游 |

推送（token 不落盘，用内联 credential helper）：

```bash
GIT_TERMINAL_PROMPT=0 git -c credential.helper='!f() { echo username=x-access-token; echo password=$GH_PAT; }; f' \
  push origin develop:develop main:main
```

首次推送记录（2026-12-04）：develop `632c23c90`、main `b51460da6`、tag `v1.27.0-kylin1`（第一个正式版）。
