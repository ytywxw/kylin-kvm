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

## 与 AI 协作的分工（重要）

仓库的日常改动和 Git 操作**由两个对话分别负责**，不要把两件事混在一个对话里：

| 角色 | 能做什么 | 不能做什么 |
|---|---|---|
| **代码对话** | 读代码、改代码、编译、跑测试、读本机日志 | **任何 Git 远端操作**：不 commit、不 push、不打包、不打 tag、不动 `main` |
| **Git 对话** | commit、push `develop`、发版（合 `main` + tag + 打包 + 推送） | 修改代码 |

### 触发词

- 用户说「**提交**」→ 只做 `git add` + `git commit` + `git push origin develop:develop`
- 用户说「**发版**」→ 才走下面的发版流程（合 `main`、打 tag、打包、推送）
- **没说就不做**：不提交、不打包、不打 tag、不动 `main`——不要凭判断"顺手做了"

### Git 对话需要知道的

- 仓库：`/home/kylin/WorkBuddy/deskflow`
- 当前正式版 `1.27.0+kylin1`，`KYLIN_REV` 固定为 `1`；除非用户明确要求换版本号，否则一直用它
- 打包：`KYLIN_REV=1 bash scripts/build-native.sh`，产物在 `dist-native/`
- 推送需要环境变量 `GH_PAT`；代理常常 502，失败重试 3 次，仍失败就改用 GitHub API
  建 commit 后 `PATCH /git/refs/heads/develop`，推完 `git fetch` + `git reset --hard origin/develop` 对齐
- 提交信息用中文，写清"改了什么、为什么"，不要写 "update"

### 代码对话交接格式

改完之后告诉用户（或 Git 对话）：

```
改动文件：src/lib/gui/MainWindow.cpp、README.md
改动内容：一句话说明
验证情况：编译通过 / 自测通过 / 未验证
```

**常见事故**：代码对话顺手把 `KYLIN_REV` 加 1 并打包，导致版本号和 tag 对不上；
或者在没有新内容时重复发版。两边都按触发词走就不会出这种事。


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

首个正式版（2026-12-04）：`1.27.0+kylin1`，提交 `ce29e3474`，
`main`、`develop`、tag `v1.27.0-kylin1` 三者指向同一个提交。
