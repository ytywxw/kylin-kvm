# 与上游 deskflow 的关系（同步说明）

## 现状

本项目是 deskflow 的**二次开发分支**，但历史不是 fork 出来的，而是"导入源码快照"：
根提交 `f975885f6` 是 v1.27.0 的整棵树，与上游没有共同祖先，git 无法做三路合并。

2026-12-04 已用 `git replace --graft` 把根提交嫁接到上游 `80221f0f7`（2026-11-18）上，
**合并基已恢复**，之后可以正常 `git merge upstream/master`。

```
git replace --graft f975885f6 80221f0f7
```

- 这是**本地 replace ref**，不写历史、不影响已有提交；
- 注意：它只是"一次性解锁"——第一次 `git merge upstream/master` 完成之后，合并提交本身
  就把两条历史真正连上了（`git merge-base` 直接指向被合并的上游提交），此后即使 replace ref
  丢了也能继续同步（前提是远端保存了这些提交）；
- 撤销：`git replace -d f975885f6`；
- 想共享给别人：`git push origin 'refs/replace/*'`（GitHub 支持）。

备份标签：`backup/pre-graft-20261204`（嫁接前的 HEAD）。

## 怎么判断快照对应哪个上游提交

取"我们没改过的文件"，逐个比对 blob：

```bash
root=$(git rev-list --max-parents=0 HEAD)
for f in src/lib/net/FingerprintDatabase.cpp src/lib/server/Server.cpp; do
  git rev-parse HEAD:$f; git rev-parse upstream/master:$f
done
```

2026-12-04 抽查 40 个未改文件，全部与 `80221f0f7` 一致，故基线取该提交。

## 同步流程

```bash
# 1. 拉上游（沙箱里要绕过代理）
env -u https_proxy -u http_proxy git fetch upstream master

# 2. 开分支试合并
git switch -c sync/$(date +%m%d)
git merge upstream/master

# 3. 只看冲突
git diff --name-only --diff-filter=U

# 4. 验收
scripts/smoke-test.sh
# 手工清单：模式切换 / 设置项 / 布局拖拽 / 右键传输 / 开机自启
```

## 冲突从哪来（2026-12-04 实测）

试合并当时上游最新的 1 个提交，**只有 1 处冲突**：
`src/unittests/server/CMakeLists.txt` —— 因为我们把整个 `src/unittests` 删了，上游却在改它。

规律：冲突几乎都来自"**我们删掉、上游还在改**"的文件。历史上被删的 242 个文件里，
上游近 90 天动过 73 个（`src/lib/arch/win32`、`osx`、`src/unittests`、Windows 部署脚本、其他语言翻译）。

**已执行（2026-12-04）**：把删掉的 242 个文件全部原样恢复（84 个单元测试 + 158 个平台/部署/翻译），
不接构建（CMake 是显式列文件的，重新 configure + 编译 `ninja: no work to do`）。
结果：再次试合并上游最新提交，**冲突数 0**，已正式合并（引入 ClientListener socket handler 泄漏修复）。

现在与上游 `upstream/master` 的差距是 **0 个提交**。

以后新增改动只要遵守两条，冲突面就能一直保持很小：
1. 尽量不改 `src/lib/{deskflow,server,client,net,io,arch,base,common,platform}` 里的文件；
2. 确实要删上游文件时，先想想能不能用"构建排除 / 编译宏"代替。

## 附：传输层自测

`scripts/run-tests.sh`（已挂进 `scripts/smoke-test.sh`）：
不依赖 Qt Test（打包环境只带 Core/Gui/Widgets/Network），纯 assert + 真实 socket。

覆盖：`uniquePath` 重名处理、服务端接入许可（未授权 `busy` / 授权后握手）、
客户端异步发 8MB、服务端发 8MB、进度单调性与完成信号。

**它第一次跑就抓到一个真 bug**：发送超过 1MB 后卡死 ——
只靠 `bytesWritten` 续传，而 Qt 在某些时序下不会再发这个信号。
修法是两侧各加一个 30ms 的兜底泵（`m_outPump` / `m_pumpTimer`），只在传输期间运行。

## 版本号策略（2026-12-04 起）

跟上游对齐，本地修订只体现在 deb 包版本上：

| 位置 | 值 | 说明 |
|---|---|---|
| `CMakeLists.txt` `DESKFLOW_VERSION_*` | `1.27.0` | 跟上游 release，改这一处就够 |
| `CMakeLists.txt` `KYLIN_REV` | `1` | 本地修订号，每次本地发版 +1 |
| deb `Version:` / 文件名 | `1.27.0+kylin1` | 由打包脚本拼：`${版本}+kylin${KYLIN_REV}` |
| 关于窗口 / 日志 | `1.27.0`（`kDisplayVersion`） | 显示干净的 deskflow 版本 |

排序：`1.27.0 < 1.27.0+kylin1 < 1.27.1`，跟随上游的同时区分本地构建。

注意：**不要在 git tag 里写 `+kylin`**。`CMakeLists.txt` 用 `git describe` 拆 tag
（`[0-9]+` / `\.[0-9]+` / `[0-9]+-`），带后缀会让 PATCH 解析错位。tag 用 `v1.27.0`，
本地修订只放在 `KYLIN_REV` 里。

打包时临时改修订号：`KYLIN_REV=2 scripts/build-native.sh`。
