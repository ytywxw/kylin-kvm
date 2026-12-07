# 麒麟跨屏键鼠（kylin-kvm）

一套键鼠同时控制多台麒麟电脑：鼠标移到屏幕边缘自动跨到另一台，键盘、剪贴板、文件都跟着走。
面向银河麒麟桌面（V10 SP1 / V11）做适配，基于 [deskflow](https://github.com/deskflow/deskflow) 二次开发。

- 程序名：`kylin-kvm`（界面） / `kylin-kvm-core`（键鼠核心）
- 包名：`kylin-kvm`，当前版本 `1.27.0+kylin1`（跟上游 1.27.0，`+kylinN` 是本地修订）

## 功能

- **跨屏键鼠**：主控端（服务端）把键鼠共享给一台或多台客户端，鼠标过边缘切换
- **剪贴板同步**：文字/图片（大小上限由 core 控制）
- **文件传输**：右键文件 →「跨屏传输到…」，直接落到对端桌面；有进度与失败提示
- **跨机复制粘贴**：在一台机器上 `Ctrl+C` 复制文件或文件夹，到另一台直接 `Ctrl+V` 粘贴
  （文件走文件通道推过去，对端落到 `~/.cache/kylin-kvm/clipboard/` 并写进剪贴板）
- **目录传输**：整棵目录树可传，保留嵌套结构与空目录；符号链接会跳过并记日志
- **屏幕布局**：拖拽色块调整相对位置，改完即时生效（300ms 防抖后重启核心）
- **开机自启**：静默进托盘（`--tray`），不弹窗
- **状态与日志**：连接状态、本机/对端 IP、分级着色的运行日志（右键可切级别）

## 支持环境

| | |
|---|---|
| 系统 | 银河麒麟桌面 V10 SP1（X11）、V11（Wayland / kylin-wlcom） |
| 架构 | x86_64（本仓库构建产物）；源码支持 aarch64，需在目标机构建 |
| 显示后端 | X11 / libei / xdg-desktop-portal / zwlr-virtual-*（编译期启用，运行期按 `XDG_SESSION_TYPE` 选择） |
| 运行时依赖 | 见 `dist-native/*-depends.txt`（主要是 libc6>=2.31、libxcb 系列、libxtst、libxi） |

Qt 6.7 等依赖已随包自带（`/opt/kylin-kvm`），不依赖系统 Qt。

## 安装

```bash
sudo dpkg -i kylin-kvm_1.27.0+kylin1_amd64.deb
# 依赖缺失时
sudo apt -f install
```

免安装版：解压 `kylin-kvm-*-portable-x86_64.tar.gz` 后直接跑 `bin/kylin-kvm`。

装完后：

1. 托盘出现图标，右键可启动/停止、退出；
2. 首次使用在界面里选角色：**服务端**（被控制的那台，键鼠接在它上面）或 **客户端**（填服务端 IP）；
3. 服务端「屏幕布局」里把客户端拖到相对位置，客户端需要在本机确认一次指纹（首次连接）。

## 端口

| 用途 | 默认端口 | 配置项 |
|---|---|---|
| 键鼠 | 24800 | 设置页「端口」 |
| 文件传输 | 24801 | 设置页「文件传输端口」（`core/transferPort`） |

两端填相同端口即可。

### 要不要放行端口

**同网段、防火墙宽松时不用管**，装完就能用。以下情况才需要手动放行：
对端防火墙默认拒绝入站（`ufw` 严格模式 / `firewalld` 未开端口），或者跨网段、中间有 ACL。

```bash
# ufw（麒麟桌面默认装的是这个）
sudo ufw allow 24800/tcp
sudo ufw allow 24801/tcp

# firewalld
sudo firewall-cmd --permanent --add-port=24800/tcp --add-port=24801/tcp
sudo firewall-cmd --reload

# 纯 iptables
sudo iptables -I INPUT -p tcp --dport 24800 -j ACCEPT
sudo iptables -I INPUT -p tcp --dport 24801 -j ACCEPT
```

### 连不上时先看报错类型

| 日志里的报错 | 含义 | 该查什么 |
|---|---|---|
| `Connection refused`（拒绝连接） | 端口上没有程序在监听 | 本机服务是否启动、是否被残留进程占了端口 |
| `Connection timed out`（超时，要等几秒） | 包被丢弃，没有任何回应 | 防火墙、路由、安全组 |

两种情况的处理方式完全不同，先分清再动手。日志在 `~/.cache/kylin-kvm/logs/kylin-kvm.log`。

## 构建

```bash
scripts/build-native.sh          # 产物在 dist-native/
KYLIN_REV=2 scripts/build-native.sh   # 指定本地修订号
```

脚本会在 `.native-build/` 里复用 Qt6/GCC/OpenSSL/libei 的预编译前缀，再拷一份源码快照编译，
**不改动系统目录、不需要 Docker**。首次运行会准备前缀，耗时较长。

## 测试

```bash
scripts/run-tests.sh    # 传输层自测（uniquePath / 接入许可 / 双向 8MB 传输），约 10 秒
scripts/smoke-test.sh   # 启动 GUI + 本地协议 + 上游嫁接检查 + 上面的自测
```

改动涉及传输、IPC、事件绑定的，提交前请跑一遍 `smoke-test.sh`——历史上两次"功能还在但没接上线"的
问题（事件过滤器漏装）就是靠它兜住的。

## 目录结构

```
src/lib/gui/        界面（自绘标题栏、模式卡片、日志、弹窗、主题 kylin.qss）
src/lib/gui/transfer/   文件通道：Controller / Server / Client / Utils
src/plugins/peony-menu/ 文件管理器右键菜单插件（跨屏传输）
src/lib/{deskflow,server,client,net,arch,platform,...}  上游核心，尽量不改
scripts/            构建、打包、测试
docs/               功能清单、界面清单、上游同步、分支流程
```

## 与上游的关系

本项目是 deskflow 的二次开发，**跟上游保持同步**：

```bash
git switch develop
env -u https_proxy -u http_proxy git fetch upstream master
git merge upstream/master
scripts/smoke-test.sh
```

- 历史已通过 `git replace --graft` 与上游 `80221f0f7` 接通，可以正常 merge；
- 约定：尽量只改 `src/lib/gui`、`src/plugins`、`scripts`、`docs`；
- 详见 `docs/UPSTREAM-SYNC.md`、`docs/GIT-WORKFLOW.md`。

## 版本号

`1.27.0+kylin1` = 上游版本 `1.27.0` + 本地修订 `1`。

- 上游数字在 `CMakeLists.txt`（`DESKFLOW_VERSION_*`），跟上游 release 改；
- 本地修订在 `CMakeLists.txt` 的 `KYLIN_REV`，**只在正式发版时 +1**（开发期间的构建沿用同一版本号）；
- 关于窗口、日志首行、`--version` 显示完整版本；deb 包版本同样是完整版本。

## 已知限制

- 文件通道有三层准入：① 键鼠链路上没有客户端时一律 `busy`；② 只允许与当前对端**同 IP** 的连接
  （防顶替进行中的传输）；③ 握手必须携带由**主控端 TLS 证书指纹**派生的令牌，否则 `deny`。
  仍建议只在可信网络中使用；
- 剪贴板（文字/图片）单次传输有大小上限（超过会丢弃并记 warning）；
- 跨机粘贴的文件放在 `~/.cache/kylin-kvm/clipboard/`，程序启动时会清掉超过 24 小时的旧副本
  （运行期间不清理；程序退出后原有的剪贴板内容本来就失效了）；
- Wayland 下的键鼠注入依赖合成器支持 `zwlr-virtual-*` / libei，不同合成器表现可能有差异。

## 许可证

基于 deskflow，遵循 **GPL-2.0-only WITH LicenseRef-OpenSSL-Exception**，本仓库的修改沿用同一许可。
分发二进制时需同时提供对应源码与上游版权声明。
