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
| GCC/C++ | C++20 | 9.3.0 | ❌ 需 GCC 11+ |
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

## 4. 已有 .gitignore
已补充 `build/`、CMake 中间产物、IDE 目录、打包产物（deb/rpm/AppImage/dmg/msi）等忽略规则，构建后 `git status` 不会被污染。
