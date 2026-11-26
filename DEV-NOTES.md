# Deskflow 本地二次开发说明

## 1. 代码来源与仓库状态

| 项目 | 内容 |
|---|---|
| 上游 | https://github.com/deskflow/deskflow |
| 版本 | v1.27.0（`DESKFLOW_VERSION_MAJOR/MINOR/PATCH = 1/27/0`） |
| 获取方式 | 源码包快照（`codeload.github.com` 的 master 分支 tarball） |
| 本地分支 | `master` |
| 基线提交 | `f975885` — `chore: 导入 deskflow 上游 v1.27.0 master 源码快照 (baseline)` |
| 跟踪文件 | 842 个 |

> ⚠️ 这是**快照**而非完整 git clone：本地仓库没有上游的提交历史，也不是上游远程的 fork。
> 好处是不影响你的改动追踪；坏处是无法直接 `git pull` 上游更新。

### 为什么没用 git clone
本机网络环境下 `github.com` 的 git 服务走代理会被返回 `502`，直连则超时；
而 `codeload.github.com` 直连正常。故改用源码包 + 本地初始化仓库。

### 想接回上游历史（网络恢复后）
```bash
cd /home/kylin/WorkBuddy/deskflow
git remote add upstream https://github.com/deskflow/deskflow.git
git fetch upstream master --depth 1
git reset --soft upstream/master   # 把当前工作区对齐上游，改动会保留在暂存区
git commit -m "feat: 我的改动"
```

## 2. 项目结构速览

```
deskflow/
├── CMakeLists.txt          # 顶层构建，C++20，Qt6 Core/Widgets/Network(/DBus)
├── src/
│   ├── lib/                # 核心库：协议、平台后端、剪贴板、网络
│   ├── apps/               # deskflow-gui / deskflow-core / deskflow-daemon
│   └── unittests/
├── deploy/                 # linux(deb/rpm/AppImage/flatpak/arch) / mac / windows 打包
├── docs/                   # dev/build.md 构建文档、Configuration.md 配置项、protocol_reference.md
├── translations/           # i18n
└── cmake/
```

修改点通常落在：`src/lib/`（协议与逻辑）、`src/apps/deskflow-gui/`（界面）、`translations/`（文案）。

## 3. 构建要求 vs 本机现状

| 依赖 | 项目要求 | 本机 (Kylin V10 SP1) | 结论 |
|---|---|---|---|
| CMake | ≥ 3.24 | 3.16.3 | ❌ |
| GCC/C++ | C++20 | 9.3.0 | ❌ 需 GCC 12+ |
| Qt | ≥ 6.7.0 | 无（Qt5/Qt6 均无） | ❌ |
| OpenSSL | ≥ 3.0 | 1.1.1f | ❌ |
| libportal | ≥ 0.9.1 | 无 | ❌ |
| libei | ≥ 1.3 | 无 | ❌ |

**本机 apt 源里没有 qt6-base-dev**，所以无法「装几个包就能编」。直接用本机编译不可行。

### 推荐方案：容器内构建（Docker 已安装 26.1.4）
Kylin 上 docker 需要 root，请在真实终端执行：

```bash
# 在容器里用较新的发行版，自带 Qt ≥ 6.7
sudo docker run -it --rm -v /home/kylin/WorkBuddy/deskflow:/src -w /src ubuntu:25.04 bash

# 容器内：
apt update && apt install -y build-essential cmake ninja-build \
  qt6-base-dev qt6-base-dev-tools libssl-dev libportal-dev libei-dev \
  libxkbcommon-dev libxtst-dev libx11-dev libxi-dev libice-dev libsm-dev \
  libgl1-mesa-dev extra-cmake-modules
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Debug -DSKIP_BUILD_TESTS=ON
cmake --build build -j$(nproc)
```

产物在 `build/bin/`：`deskflow`（GUI）、`deskflow-core`、`deskflow-daemon`。

> Ubuntu 24.04 的 Qt 是 6.4，**不满足** 6.7 要求，请用 25.04+ 或 Fedora 41+/Debian trixie。
> 若坚持在本机裸编：需自行安装 Qt 6.7+（Qt 官方在线安装器）+ 新版 GCC + CMake，工作量大且易冲突，不建议。

## 4. 上游同步状态

当前工作树**与上游 master 完全一致**（`80221f0`），`git diff upstream/master HEAD` 只剩本地新增的
三个构建脚本、`DEV-NOTES.md` 和 `.gitignore` 追加的几行。

```bash
git remote -v                 # upstream -> https://github.com/deskflow/deskflow.git
git log --oneline upstream/master   # 上游最新提交
git diff --stat upstream/master     # 相对上游改了哪些文件
```

说明：

- 上游历史是**完整的**：7438 个提交，2001-05-13 → 2026-11-17。
  一次性 `fetch` 在这条链路上会因 TLS 中断失败，最终用**分批加深**拿到：
  ```bash
  for i in $(seq 1 40); do
    git rev-parse --is-shallow-repository | grep -q false && break
    env -u https_proxy -u http_proxy git -c http.version=HTTP/1.1 \
        fetch --deepen=500 --no-tags upstream master
  done
  ```
  断了下一轮会从新边界继续，不会丢进度。
- **注意代理**：本机环境变量里有个 `https_proxy=http://127.0.0.1:42517`，它 CONNECT 到 GitHub 会返回
  502/超时。所有 git 操作都要 `env -u https_proxy -u http_proxy -u HTTPS_PROXY -u HTTP_PROXY` 绕开它。
- 早期的源码包快照缺少 `.github/`、`.gitattributes`、`.gitignore`，已从上游补回。

## 5. 已有 .gitignore
已补充 `build/`、CMake 中间产物、IDE 目录、打包产物（deb/rpm/AppImage/dmg/msi）等忽略规则，构建后 `git status` 不会被污染。

## 6. 构建 amd64 deb（自包含，可直接装在本机）

本机没有 Qt6、glibc 只有 2.31，所以 deb 必须**自带 Qt6 运行库**。另外 Deskflow 用了 95 处 C++20 的
`using enum`（GCC 11+）和数组版 `std::make_shared`（GCC 12+），而 bullseye/backports 只有 GCC 10
—— 脚本会自己编译一份 GCC 12.4
（一次性，约 30–50 分钟，之后有标记跳过）。构建在
`debian:bullseye`（glibc 2.31，与本机同源）容器里完成，脚本会自动编译
OpenSSL 3、libei、glib、libportal、Qt 6.7.3、qttools(linguist)、Deskflow。

```bash
cd /home/kylin/WorkBuddy/deskflow
sudo bash scripts/build-deb.sh          # 首次约 40-70 分钟
```

产物：
- `dist/deskflow_1.27.0_amd64.deb` —— 自包含 deb
- `dist/deskflow-1.27.0-portable-x86_64.tar.gz` —— 免安装，先试效果用

免安装试跑：
```bash
rm -rf /tmp/df && mkdir -p /tmp/df
tar -xzf dist/deskflow-*-portable-x86_64.tar.gz -C /tmp/df
LD_LIBRARY_PATH=/tmp/df/deskflow/lib QT_PLUGIN_PATH=/tmp/df/deskflow/plugins \
    /tmp/df/deskflow/bin/deskflow
```

安装（包名已改为 deskflow-local）：
```bash
sudo dpkg -i dist/deskflow-local_*_amd64.deb
```

> 为什么改名：Kylin 自带的 `kylin-connectivity`（多端协同，本身就是改名版 Deskflow）
> 声明了 `Replaces/Breaks: deskflow, libei1, libportal1`，任何名为 `deskflow` 的包都会被拦住。
> 我们改名 `deskflow-local` 并与系统自带工具并存；libei/libportal 已私有打包在
> `/opt/deskflow/lib`，不受其 Breaks 影响。

已产出并验证（2026-11-26）：
- `deskflow_1.27.0_amd64.deb`（gzip 压缩约 21MB，自包含 Qt6/glib/OpenSSL/GCC12 运行库）
- 在本机实测可运行：`Deskflow: 1.27.0`，`initial language: zh_CN`，无缺失库
- 39 个 Depends 全部为本机已有包，`dpkg -i` 不会报依赖

打包注意（已固化进脚本）：
- 桌面项/图标/metainfo 必须装到 `/usr/share` 下，否则应用菜单里看不到
- Depends 只按**直接 DT_NEEDED** 计算；用 ldd 全闭包会把间接依赖（如 libicu67）算进去，
  导致在目标系统上 dpkg 报缺包

重跑与排错：
- 各阶段有标记文件，重跑会跳过已完成步骤（缓存在 `.build-cache/`）
- `sudo bash scripts/build-deb.sh --fresh` 从零再来
- 日志在 `.build-cache/logs/`，失败时会直接打印关键片段

脚本结构：
```
scripts/build-deb.sh              # 宿主机入口（调 docker）
scripts/docker/Dockerfile.builder     # 编译环境
scripts/docker/build-inside.sh    # 容器内：编译各依赖 + 打包
```

架构说明：
- 包内 Qt6 等库放在 `/opt/deskflow/lib`，启动脚本 `/usr/bin/deskflow` 注入
  `LD_LIBRARY_PATH`，因此不依赖系统 Qt，也不影响系统里其它程序。
- arm64 需要另外交叉编译 Qt（或 qemu 全量模拟，耗时数小时），暂未包含。

