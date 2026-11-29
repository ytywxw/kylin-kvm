# Deskflow 1.27.0 功能地图与精简评估

> 统计口径：本仓库 `src/` 下 `.cpp/.h/.mm` 行数（含注释与空行），基线 `upstream/master` = `80221f0`。
> 目的：在动刀之前先看清「有哪些功能 / 各占多少代码 / 谁依赖谁」。

---

## 1. 产品定位

局域网内**一套键鼠控制多台电脑**（软件 KVM），跨 Windows / macOS / Linux(X11 + Wayland)，
兼容 Synergy 1.x / Barrier 协议。没有屏幕画面传输，只转发输入事件与剪贴板。

## 2. 交付物（3 个可执行）

| 可执行 | 作用 | 平台 | 规模 |
|---|---|---|---|
| `deskflow` | Qt 图形界面，负责配置与拉起 core | 全平台 | 180 行（入口）+ gui 模块 10,070 行 |
| `deskflow-core` | 无界面核心，`server` / `client` 两种模式 | 全平台 | 318 行（入口）+ 各库 |
| `deskflow-daemon` | 服务/守护模式 | **仅 Windows**（CMake 注释明确） | 476 行 |

Linux 侧我们打出的 deb 为 21MB，自包含 Qt6 / glib / OpenSSL3 / GCC12 运行库。

---

## 3. 功能全景

### 3.1 连接与会话

| 功能 | 说明 | 实现位置 |
|---|---|---|
| 双角色 | 服务器（用本机键鼠）/ 客户端（被控制） | `core/coreMode`、`MainWindow` |
| 屏幕网格 | 最多 15 格布局，可拖动排列 | `screens\size=15`、`ComputerSetupView/Model` |
| 方向链接 | left / right / up / down 决定鼠标穿越方向 | `deskflow-server.conf` 的 `links` 段 |
| 主屏概念 | 服务器自身即 primary，始终占用一个名字 | `Server.cpp:124 addClient(m_primaryClient)` |
| 多客户端 | 同时接入多台被控机 | `m_clients` map |
| 计算机别名 | 兼容旧名字，避免改机名后连不上 | `computer_%1/aliases`、`Config::addAlias` |
| 心跳 | 可选心跳保活，防 NAT/防火墙断链 | `enableHeartbeat`、`heartbeat` |
| 自动重连 | 客户端断线后按间隔重试 | `client/dynamicConnectionInterval` |
| 切换延时 / 双击切换 | 防误切屏 | `switchDelay`、`switchDoubleTap` |
| 边角切换 | 屏幕四角热区切到指定机器 | `switchCorner*`（4 角 + 尺寸） |

### 3.2 输入转发

| 功能 | 说明 | 实现位置 |
|---|---|---|
| 键鼠事件 | key down/up/repeat、鼠标移动/按下/滚轮 | `deskflow/ProtocolTypes`、`server`/`client` |
| 修饰键映射 | Alt/Ctrl/Meta/Shift/Super/AltGr 逐个可配 | `computer_%1/modifier*` |
| 锁键半双工修复 | CapsLock/NumLock/ScrollLock 状态同步 | `halfDuplex*`、`KeyState` |
| 键盘布局同步 | 把服务器布局推给客户端 | `client/languageSync`、`kMsgDLanguageSynchronisation` |
| 滚动反转 / 缩放 | 按机器单独设置 | `invertXScroll`、`xScrollScale` 等 |
| 相对鼠标 | 支持相对位移模式 | `relativeMouseMoves` |
| X11 后端 | XTest 注入 + XRecord 捕获 | `XWindowsComputer/KeyState/EventQueueBuffer`（7,099 行） |
| Windows 后端 | 底层钩子、虚拟桌面切换、前台保持 | `MSWindows*`（8,638 行） |
| macOS 后端 | Carbon/IOKit 事件与安全输入 | `OSX*` / `IOSX*`（5,225 行） |
| Wayland 后端 | libei 注入 + xdg-desktop-portal 远控 | `Ei*` / `Portal*`（4,640 行） |

### 3.3 剪贴板

| 功能 | 说明 |
|---|---|
| 共享开关 + 容量上限 | `enableClipboard`、`clipboardSize`（MB） |
| 多格式 | 纯文本 / HTML / 位图 / BMP / UCS2 / UTF8，各平台独立转换器 |
| 所有权协商 | 双向同步，避免互相抢占（`Clipboard` 基类 + 平台实现） |

> 全平台剪贴板相关共 **54 个文件、5,644 行**；Linux X11 部分约 2.6k 行。

### 3.4 安全

| 功能 | 说明 | 配置项 |
|---|---|---|
| TLS 传输 | 1.27 默认开启，证书自签 | `security/tlsEnabled`、`security/keySize` |
| 证书持久化 | `~/.config/Deskflow/tls/deskflow.pem` | `security/certificate` |
| 指纹校验 | 首次连接核对指纹，写入信任列表 | `checkPeerFingerprints`、`FingerprintDialog` |
| 安全输入通知 | macOS 场景（明文输入保护） | `kMsgDSecureInputNotification` |

### 3.5 自动化

| 功能 | 说明 | 实现 |
|---|---|---|
| 热键 | 绑定组合键触发动作 | `HotkeyDialog`、`KeySequenceWidget` |
| 动作 | 按键/释放/组合键、切到指定电脑、按方向切换、切下一台、锁定光标 | `ActionDialog`、`common/Action` |
| 锁屏 / 屏保联动 | 主屏锁屏时通知客户端 | `kMsgCScreenSaver`、`defaultLockToComputerState` |
| 进入/退出命令 | 切到/离开本机时执行脚本 | `core/enableEnterCommand`、`enableExitCommand` |
| 防休眠 | 运行期间阻止系统睡眠 | `core/preventSleep` |

### 3.6 界面与运维

| 功能 | 说明 |
|---|---|
| 主界面 | 角色切换、连接/断开、启动/停止/重启 core、状态与 IP 提示 |
| 日志面板 | 可展开、可搜索、可过滤（`LogDock`/`LogWidget`） |
| 托盘 | 关闭到托盘、最小化到托盘、自动隐藏、符号化图标 |
| 设置页 | 通用 / 窗口 / 日志 / 网络 / 高级 |
| 服务器配置页 | 电脑 / 热键 / 高级（协议、心跳、延时、外部配置） |
| 外部配置文件 | `server/externalConfig`，便于脚本化部署 |
| 更新检查 | `VersionChecker` + `Messages`，访问 `gui/updateCheckUrl`，可关 |
| 诊断 | `Diagnostic`（环境自检信息） |
| 多语言 | 7 种：en / es / it / ja / ko / ru / zh_CN，323 条文案 |
| 无头运行 | `deskflow-core server --settings <文件>`，`--new-instance` 跳过单实例检查 |

### 3.7 协议兼容

- 协议族：**Synergy 1.x / Barrier**（`NetworkProtocol = Synergy | Barrier`），当前最高 **1.8**。
- 服务端实现了 1.0–1.8 逐级代理（`ClientProxy1_0` … `ClientProxy1_8`），可接受老客户端。
- 消息集：hello / 进入离开 / 键鼠 / 剪贴板 / 屏保 / 选项 / 心跳 / 语言同步 / 安全输入。
- **文件传输（`kMsgDFileTransfer`）与拖放（`kMsgDDragInfo`）只是空实现**（`ClientProxy1_5.cpp` 里 `// do nothing`），
  仅为兼容旧协议占位——不存在"拖文件过去"的功能。

### 3.8 打包

- Linux：deb / rpm / AppImage / Flatpak / Arch（`deploy/linux`）
- Windows：MSI；macOS：DMG / Bundle
- 共 20 个文件、1.4MB

---

## 4. 代码规模分布（产品代码 79,547 行 / 约 460 个文件）

| 模块 | 文件 | 行数 | 占比 | 内容 |
|---|---:|---:|---:|---|
| platform | 117 | 27,416 | 34.5% | 四套平台后端 |
| deskflow | 71 | 12,624 | 15.9% | 协议、核心应用框架 |
| gui | 94 | 10,070 | 12.7% | Qt 界面 |
| server | 34 | 8,384 | 10.5% | 服务端逻辑 |
| arch | 27 | 6,109 | 7.7% | 系统抽象（网络/线程/守护） |
| net | 32 | 3,999 | 5.0% | Socket 与 TLS |
| base | 33 | 3,668 | 4.6% | 基础工具 |
| common | 21 | 2,717 | 3.4% | 设置、常量、协议枚举 |
| client | 8 | 2,160 | 2.7% | 客户端逻辑 |
| mt | 11 | 872 | 1.1% | 多线程 |
| io | 7 | 554 | 0.7% | 流封装 |
| apps | 8 | 974 | 1.2% | 三个入口 |

另有 `src/unittests`：84 个文件、5,267 行（当前 `SKIP_BUILD_TESTS=ON`，不参与编译）。

单文件热点：

```
2,064  server/Server.cpp            键盘鼠标路由与切屏决策
1,961  platform/XWindowsComputer.cpp X11 注入与捕获
1,937  platform/OSXComputer.mm
1,746  platform/MSWindowsComputer.cpp
1,593  platform/XDGKeyUtil.cpp       XKB 键盘布局解析（X11 也用）
1,576  server/Config.cpp            配置解析（含名字校验）
```

---

## 5. 依赖链（Linux 构建）

```
deskflow / deskflow-core
├── Qt 6.7  (Core, Gui, Widgets, Network, DBus)
│   └── libglib-2.0  ← libQt6Core/Gui/XcbQpa 的 DT_NEEDED，去不掉（除非 Qt 加 -no-glib 重编）
├── OpenSSL 3        ← TLS
├── libei            ← 仅 Wayland 输入注入
├── libportal        ← 仅 Wayland 远控/剪贴板/全局快捷键
│   └── libgio / libgobject / libgmodule
├── libxkbcommon 1.x + xkbregistry
├── libxkbfile       ← XKBrules.h / XKBstr.h
└── X11 系列（X11, Xext, Xi, Xtst, Xinerama, Xrandr, Xcursor…）
```

关键事实：
1. `platform/CMakeLists.txt:16,19` 对 **libei / libportal 是 `REQUIRED`**，不装就配置失败——所以"精简 Wayland"必须改 CMake，不是少装包就行。
2. 去掉它们后，代码里 `#if WINAPI_LIBEI / WINAPI_LIBPORTAL` 的 13 处会自然走 X11 分支，**不需要改业务逻辑**。
3. glib 无法靠删 libportal 甩掉（Qt 自己需要），但可以不再自编 2.72，改用 bullseye 系统的 2.66 打进包。

---

## 6. 精简方案

### A 档：零风险瘦身（只删不被编译的代码）

| 删除对象 | 省下 | 影响 |
|---|---:|---|
| `platform/MSWindows*`、`OSX*`、`IOSX*`、`arch/win32`、`deskflow/win32`、`apps/deskflow-daemon` | 约 12,555 行 | 无（Linux 构建根本不编译） |
| `deploy/windows`、`deploy/mac`、`deploy/linux/{flatpak,arch}` | ~1MB | 无 |
| `translations/*.ts`（只留 zh_CN + en） | ~280KB | 少 5 种语言 |
| `src/unittests` | 5,267 行 | 无（当前不编译） |

**合计 ≈ 17,800 行（22%）**，产物、依赖、构建流程完全不变。适合先做，纯粹降低阅读与维护成本。

### B 档：推荐——去掉 Wayland 支持（真正的减依赖）

| 动作 | 效果 |
|---|---|
| 删 `platform/Ei*`、`platform/Portal*`（16 文件 4,640 行） | 少 4,640 行 |
| `platform/CMakeLists.txt`：把 libei/libportal 的 `pkg_check_modules(... REQUIRED)` 改成可选开关 `ENABLE_WAYLAND=OFF` | 配置不再依赖它们 |
| 自编依赖：OpenSSL、libei、glib 2.72、libportal、Qt、qttools（6 个）→ **OpenSSL、glib(2.66 系统包)、Qt、qttools（4 个）** | 构建步骤少 2 个，构建时间约 −35%，deb 少约 3MB |
| 进一步：Qt 配置加 `-no-glib`，则 glib 也彻底去掉（需重编 Qt 一次） | 依赖再少 1 个 |

**风险**：Kylin V10 SP1 是 X11 会话，无影响；若将来切 Wayland，输入注入会失效。
**代码改动量**：CMake 约 20 行 + 删除文件；业务代码 0 行（宏已隔离）。

### C 档：激进——做"极简内网 KVM"

| 砍掉 | 省下 | 代价 |
|---|---:|---|
| GUI（`gui/`、Widgets 依赖、tray、日志面板） | 10,070 行 + Qt Widgets | 只能用文本配置 + `deskflow-core server`，靠 systemd 管 |
| 剪贴板共享（平台实现 + 协议处理） | ~2,600 行（X11 部分） | 只能传键鼠 |
| 热键 / 动作 | ~1,000 行 | 只能靠屏幕边缘切屏 |
| 更新检查（VersionChecker + Messages） | ~250 行 | 内网环境本就用不上 |
| TLS + 指纹 | ~600 行 + OpenSSL 依赖 | 与 1.27 官方客户端不兼容，只能同版本互通 |
| 多语言 | 400KB | 只剩中文 |

C 档全做，产品代码可降到 **约 40k 行**，产物只剩一个 2MB 级可执行文件 + 配置。
但它已经不是 Deskflow 了，属于"另做一个产品"。

---

## 7. 不建议动的部分

| 部分 | 原因 |
|---|---|
| `deskflow/` 协议层（12.6k 行） | 与 Barrier/Synergy 兼容性的全部价值所在 |
| `server/` + `client/`（10.5k 行） | 路由、切屏、配置解析的核心 |
| X11 后端 + 剪贴板（约 9.5k 行） | 你的实际使用场景，砍掉就没功能了 |
| TLS（默认开启） | 关掉后与官方 1.27 客户端握手失败 |
| `Config` 的名字校验 | 就是上次服务端起不来的原因，删了会重现 |

---

## 8. 建议路径

1. 先做 **A 档**（半天内可完成，零风险，仓库变干净）
2. 再做 **B 档**（CMake 改 20 行 + 删 16 个文件，然后重跑一次构建验证；预计构建时间从 ~50 分钟降到 ~30 分钟）
3. C 档需要先明确产品目标：如果只是自用 + 内网 + 只要键鼠，C 档很划算；如果还要给人装、要图形配置，不要动 GUI

---

## 9. 待你确认

- 精简的目标是哪一个：**仓库变小/好读**、**依赖变少好打包**、**功能变少好维护**、还是**做定制产品**？
- 是否需要保留 Wayland 支持（Kylin V10 SP1 目前是 X11）？
- GUI 是否必须保留？

---

## 10. 面向麒麟（arm64 + x86_64）的最终裁剪清单

> 2026-11-27 追加。约束变化：只跑 Linux、只跑麒麟、需要覆盖 arm64 与 x86_64。

### 10.1 一个新事实改变了对 Wayland 的判断

| 系统 | 显示框架 | 对本项目的影响 |
|---|---|---|
| 麒麟 V10 / V10 SP1 | **X11**（本机只有 `/usr/share/xsessions/ukui.desktop`，无 wayland-sessions） | `XWindows*` 后端即可 |
| 麒麟 V11（2025-08 发布） | **Wayland**（自研 Kylin-WLCOM，基于 wlroots，UKUI 4.20） | 只能走 `Ei*` / `Portal*` 后端 |

结论：**Wayland 代码不能删，而且默认必须编进去**（`ENABLE_WAYLAND=ON`）。

原因是后端的选用分两段（`ServerApp.cpp:393`、`ClientApp.cpp:108`）：

```cpp
if (isWayland()) {          // 运行期：看 XDG_SESSION_TYPE
#if WINAPI_LIBEI            // 编译期：这个宏决定"有没有 EI 后端"
    return new EiComputer(...);
#else
    throw XNoEiSupport();   // X11-only 的包在 V11 上直接抛异常，起不来
#endif
}
```

所以「本机 X11 就只编 X11」是行不通的：只带 X11 的 deb 装到 V11 上不是功能受限，
而是**启动即抛 `XNoEiSupport`**。一个包要同时覆盖 V10 与 V11，就必须两个后端都编，
运行时自动按会话选择。代价是多编 libei + libportal 约 5 分钟、deb 大约 2MB。

`ENABLE_WAYLAND=OFF` 只适用于「确定全部部署在 V10」的场景。

### 10.2 可删清单（与麒麟无关的全部）

| 类别 | 具体路径 | 文件 | 行数 / 体积 | 依据 |
|---|---|---:|---:|---|
| Windows 平台 | `src/lib/platform/MSWindows*`、`IMSWindowsClipboardFacade.h` | 36 | 8,638 行 | 仅 `if(WIN32)` 编译 |
| Windows 系统层 | `src/lib/arch/win32/` | 12 | 3,171 行 | 仅 `if(WIN32)` 编译 |
| Windows 协议层 | `src/lib/deskflow/win32/` | 2 | 270 行 | 仅 `if(WIN32)` 编译 |
| Windows 守护进程 | `src/apps/deskflow-daemon/` | 3 | 476 行 | 注释写明 "Only used on windows" |
| macOS 平台 | `src/lib/platform/OSX*`、`IOSXKeyResource.*` | 36 | 5,225 行 | 仅 `elseif(APPLE)` 编译 |
| 单元测试 | `src/unittests/` | 84 | 5,267 行 | 当前 `SKIP_BUILD_TESTS=ON` 不编译 |
| Windows 打包 | `deploy/windows/` | 8 | 80 KB | |
| macOS 打包 | `deploy/mac/` | 4 | 1.2 MB | |
| 其它发行版打包 | `deploy/linux/flatpak/`、`deploy/linux/arch/` | 3 | 20 KB | 只发 deb |
| 平台图标 | `res/Deskflow.icns`、`deskflow.ico`、`deskflow.plist.in`、`entitlements-dev.plist`、`windows.rc.in` | 5 | 290 KB | 保留 `res/icons/`、`deskflow.qrc`、`manpage.txt` |
| 多余翻译 | `translations/deskflow_{es,it,ja,ko,ru}.ts` | 5 | ~280 KB | 保留 en + zh_CN |
| 上游 CI | `.github/` | 24 | 176 KB | 不再向上游提 PR（AGENTS.md 也禁止） |

**合计：约 23,000 行代码（占 79.5k 的 29%）+ 2 MB 资源**，产物与依赖不变。

### 10.3 必须同步修改的 CMake（否则配置直接失败）

| 文件 | 改法 |
|---|---|
| `src/apps/CMakeLists.txt:51` | 删掉 `add_subdirectory(deskflow-daemon)` |
| `src/lib/arch/CMakeLists.txt` | 删掉 `if(WIN32) ... endif()` 整块（win32 源文件列表） |
| `src/lib/platform/CMakeLists.txt` | 把 `if(WIN32)/elseif(APPLE)/elseif(UNIX)` 折成只剩 UNIX 分支 |
| `deploy/CMakeLists.txt` | 删掉 `if(WIN32)`、`elseif(APPLE)` 两个分支 |
| `translations/CMakeLists.txt` | `_TRS` 列表只留 `zh_CN`（en 是自动生成的 pluralonly） |

### 10.4 保留清单（不要动）

- `src/lib/platform/XWindows*`（7,099 行）：V10 的全部功能
- `src/lib/platform/Ei*`、`Portal*`（4,640 行）：V11 的唯一可能路径，改开关而不是删
- `src/lib/platform/XDG*`（1,594 行）：XKB 布局解析，X11 也依赖
- `src/lib/deskflow/`（12,624 行）：协议与兼容性
- `src/lib/server/`、`client/`（10,544 行）
- `net/`（3,999 行，含 TLS）
- `gui/`（10,070 行）

### 10.5 arm64 带来的额外影响

1. **代码层面无阻碍**：全仓没有 `__x86_64__` / `__aarch64__` / SSE / NEON 之类的架构特判，是纯架构中立代码。
2. **真正的工作量在"自编依赖要编两遍"**：现在 Linux 侧自编 6 个组件
   （OpenSSL、libei、glib 2.72、libportal、Qt 6.7、qttools），arm64 还要再来一轮。
   这就是为什么建议把 Wayland 关掉——可以少编 libei 和 libportal 两个。
3. **打包脚本目前写死 amd64**，需要参数化：
   - `scripts/docker/build-inside.sh:380` `Architecture: amd64`
   - `scripts/docker/build-inside.sh:406` 产物名 `_amd64.deb`
   - `scripts/build-deb.sh:46,57` `--platform linux/amd64`
   建议改为 `TARGETARCH` 变量（x86_64 → amd64 / arm64 → arm64）。
4. **arm64 构建方式**（三选一，后续单独处理）：
   - 在麒麟 arm 机器上原生构建：最稳，但机器慢，Qt 编译可能 2–4 小时
   - x86 上 qemu-user 模拟 arm64 容器：无需 arm 机器，Qt 编译可能 6 小时以上
   - 交叉编译（aarch64 工具链 + 交叉 Qt）：最快，但 Qt 交叉编译配置复杂

### 10.6 建议执行顺序

1. 先做 10.2 + 10.3（约 23k 行），验证一次完整构建仍能通过
2. 把 Wayland 改为 `ENABLE_WAYLAND` 选项（默认 OFF），再验证一次
3. 参数化打包脚本，x86_64 先出包验证，再解决 arm64 构建

### 10.7 执行记录（2026-11-27）

已完成 10.2 删除 + 10.3 CMake 调整 + Wayland 开关，提交 `aa2f95d35`：

```
254 个文件变更，+91 / -34,086 行
```

实际改动比预估多一点（多清了 4 个 macOS 辅助文件与若干 `#if Q_OS_WIN` 死引用）：

| 额外清理 | 位置 |
|---|---|
| `OSXAutoReleasePool.{h,mm}` | `src/lib/base/` |
| `OSXHelpers.{h,mm}` | `src/lib/gui/` |
| `#if Q_OS_WIN` 下的 win32 头引用 | `Arch.h`、`Arch.cpp`、`App.h`、`Computer.cpp`、`deskflow-core.cpp` |
| `#if Q_OS_MACOS` 下的 OSXHelpers 引用 | `MainWindow.h`、`CoreProcess.cpp` |
| Arch PKGBUILD 生成 | `deploy/linux/deploy.cmake` |

Wayland 开关的实现方式：

```cmake
option(ENABLE_WAYLAND "Build the Wayland backend (libei + xdg-desktop-portal)" OFF)
...
if(ENABLE_WAYLAND)
  pkg_check_modules(LIBEI REQUIRED ...)      # 默认不执行
  pkg_check_modules(LIBPORTAL REQUIRED ...)
endif()
```

- `WINAPI_LIBEI` / `WINAPI_LIBPORTAL` 不再无条件定义，改为跟随 `LIBEI_FOUND` / `LIBPORTAL_FOUND`
- 构建脚本新增 `WAYLAND` 变量（默认 OFF），关闭时**不编译 libei/libportal，也不把这两个库打进 deb**
- 默认值最初设为 OFF（打算「本机 X11 就只编 X11」），**这是个错误判断**，已改为 ON：
  后端是编译期能力 + 运行期选择，X11-only 的包在 V11 上一启动就抛 `XNoEiSupport`。

静态校验结果（本机无 Qt6，无法完整 configure，故采用静态检查）：

1. 所有 CMakeLists 列出的源文件均存在于磁盘（唯一一处悬空的 Arch PKGBUILD 已修）
2. 所有 `#include "..."` 均能解析（生成的 `Constants.h`/`VersionInfo.h`/`ui_*.h` 除外）
3. 改动过的 13 个 CMake 文件 if/endif 块配对平衡

### 10.8 一个 deb 通吃 V10 / V11 之前，还有两件事要验证

编译开关只是第一层。真正决定「能不能在 V11 上跑」的还有两个变量，都不是改代码能解决的：

**① V11 的合成器是否实现 xdg-desktop-portal 的 RemoteDesktop / InputCapture**

Wayland 下注入键鼠必须经过 portal 授权，如果 Kylin-WLCOM 没实现这两个接口，
`EiComputer` 初始化会失败，报错退不出。在任意 V11 机器上跑下面三条即可判断：

```bash
echo $XDG_SESSION_TYPE                      # 期望 wayland
busctl --user list | grep -i portal         # 期望有 org.freedesktop.portal.Desktop
gdbus introspect --session --dest org.freedesktop.portal.Desktop \
  --object-path /org/freedesktop/portal/desktop | grep -iE "RemoteDesktop|InputCapture"
```

第三条如果两个接口都没有，Wayland 后端就是死路，只能等麒麟适配或退回 XWayland。

**② V11 的根分区是只读的（ostree + KARE 容器）**

据公开评测，V11 采用 ostree 不可变根，`/usr` 常态只读，apt 跑在 KARE 容器里，
用户包安装落在 overlay 上。这意味着 `dpkg -i` 可能装不进去，或装完重启后消失。
验证命令：

```bash
findmnt -no FSTYPE,OPTIONS /          # 看是否 ro / overlay
cat /etc/os-release | grep KYLIN_RELEASE_ID
```

如果真的只读，V11 上要用麒麟的开明包（kaiming）格式，而不是 deb。

**③（可选）给 Wayland 失败加个回退**

目前 `isWayland()` 为真但 portal 不可用时是硬抛异常。如果想让它「至少能在 XWayland 里用」，
可以在 `ServerApp.cpp` / `ClientApp.cpp` 的 EI 分支外包一层 try/catch，失败时退回
`XWindowsComputer`。代价是行为不完整（只能控制 XWayland 应用），容易被误认为"坏了"，
是否做取决于实际测试结果。

---

## 11. 麒麟 V11 实测结论（10.41.119.122，2026-11-27）

### 11.1 那台机器的实际情况

| 项目 | 实测值 |
|---|---|
| 系统 | Kylin V11，`KYLIN_RELEASE_ID=2603`，内核 6.6.0-76 |
| 架构 | **aarch64（arm64）**，`dpkg --print-architecture` = arm64 |
| 会话 | `wayland`，合成器 `kylin-wlcom`（`kylin-wayland-compositor 1.3.1.0`） |
| 可选会话 | 只有 `kylin-wlcom.desktop`，**没有 xsessions** |
| Xwayland | 在运行（`:0 -rootless`），X11 应用可跑，但只影响 XWayland 窗口 |
| 根分区 | `/usr` 为 **ro 的 overlay**（ostree 部署 + KARE 覆盖层） |
| glibc | 2.38 |
| 系统自带 | 无 `libei`、无 `libportal`；有 `ydotool`（无 ydotoold 守护）、`krd-daemon` |

### 11.2 三条输入注入通道的实测结果

| 通道 | 结果 | 证据 |
|---|---|---|
| xdg-desktop-portal（RemoteDesktop / InputCapture） | ❌ **不可用** | `ukui.portal` 只声明 FileChooser/Inhibit/Notification/AppChooser/Print；portal 前端接口列表里没有 RemoteDesktop、InputCapture，连 ScreenCast 都没有 |
| libei（EIS socket） | ❌ **无入口** | `/run/user/1000` 下没有 eis socket，环境变量也没有 `LIBEI_SOCKET`；libei 只能经 portal 拿 fd，而 portal 没实现 |
| wlroots 虚拟输入协议 | ✅ **可用** | 合成器对外声明了 `zwp_virtual_keyboard_manager_v1`、`zwlr_virtual_pointer_manager_v1`、`zwlr_data_control_manager_v1`、`zwlr_screencopy_manager_v1`（用 Python 直连 wayland-0 枚举 73 个全局接口确认） |
| uinput（/dev/uinput） | ⚠️ 可行但需 root | `crw------- root root`，ydotoold 未运行 |

### 11.3 由此得出的结论

1. **Deskflow 现有的两个后端在 V11 上都用不了**
   - X11 后端：V11 没有 X11 会话；XWayland 虽在，但 XTest/XRecord 只能触及 XWayland 窗口，无法控制原生 Wayland 应用。
   - EI 后端：需要 EIS，EIS 只能由 portal 提供，而 UKUI portal 没实现 RemoteDesktop/InputCapture，启动即失败。
2. **V11 作为「被控端」是可行的**，路径是新增一个 wlroots 后端：
   用 `zwp_virtual_keyboard_manager_v1` + `zwlr_virtual_pointer_manager_v1` 注入键鼠，
   `zwlr_data_control_manager_v1` 做剪贴板。**不需要 root，不需要 portal**。
   工作量估计：新增 1 个 Computer/KeyState/Clipboard 后端实现，约 800–1,200 行，另加 CMake 开关。
3. **V11 作为「主控端」目前无解**：捕获全局输入在 Wayland 上没有可用接口
   （portal InputCapture 缺失，读 `/dev/input` 需要 root 且会绕过合成器）。
4. **arm64 构建是硬需求**：那台 V11 就是 aarch64，x86_64 包在它上面直接报「可执行文件格式错误」。

### 11.4 建议的推进顺序

1. 先确认 V11 的角色：只做被控端，还是也要做主控端？（决定要不要做 wlroots 后端）
2. 若只做被控端：实现 wlroots 后端，工程量中等，可以不依赖 portal，适配面也最广（其他 wlroots 桌面同样适用）
3. arm64 构建并行推进（打包脚本参数化 → 在 V11 上原生编译，或 x86 上用 qemu/交叉编译）
4. V11 上安装 deb 前要确认 ostree 只读根的影响，必要时改用开明包格式

---

## 12. 新增 wlroots 虚拟输入后端（V11 被控端）

### 12.1 为什么是这个方案

V11 的 portal 没有 RemoteDesktop/InputCapture，也没有 EIS socket，所以 libei 路线走不通；
但它的合成器 `kylin-wlcom` 声明了 wlroots 的三个协议，可以**直接注入**，且**不需要 root、不需要 portal**：

| 协议 | 用途 |
|---|---|
| `zwp_virtual_keyboard_manager_v1` | 键盘注入 |
| `zwlr_virtual_pointer_manager_v1` | 鼠标移动/按键/滚轮（`motion_absolute` 需 v2） |
| `zwlr_data_control_manager_v1` | 剪贴板（本期未接入，见 12.4） |

### 12.2 代码结构

| 文件 | 职责 | 行数 |
|---|---|---|
| `src/lib/platform/WlrVirtualInput.{h,cpp}` | wayland 连接、绑全局、创建虚拟键盘/指针、键码注入、键盘布局上传 | ~330 |
| `src/lib/platform/WlrKeyState.{h,cpp}` | 键码 ↔ KeyID 映射（由 `EiKeyState` 改造，两处差异：构造函数与 fakeKey 出口） | ~340 |
| `src/lib/platform/WlrComputer.{h,cpp}` | `PlatformComputer` 实现，仅作被控端；鼠标绝对/相对移动、按钮、滚轮、剪贴板中转 | ~290 |
| `src/lib/platform/protocol/*.xml` | 三个 wlroots 协议定义（从 wlroots 仓库取，构建时用 wayland-scanner 生成代码） | — |

接入点：`src/lib/deskflow/ClientApp.cpp` 的 Wayland 分支里**优先尝试 wlr 后端**，
不可用时（合成器没提供协议）自动回退到 EI：

```cpp
if (isWayland()) {
#if WINAPI_WLR
    if (wlrInput->init(err)) return new Computer(new WlrComputer(...), events);
    LOG_INFO("wlroots virtual input unavailable: %s", err.c_str());
#endif
#if WINAPI_LIBEI
    return new Computer(new EiComputer(...), events);   // Fedora/GNOME 等仍走 portal
#endif
}
```

构建开关：`ENABLE_WLR_BACKEND`（默认 ON），需要 `libwayland-dev` + `wayland-scanner`，
镜像里已加入 `libwayland-dev libwayland-bin`。

### 12.3 已做的验证

本机没有 Qt6 运行环境，无法完整 configure，因此用**编译期语法检查**代替：

- 下载 wayland 1.18 与 xkbcommon 1.4 的开发头文件（解包到工作目录，未改动系统）
- 用缓存里的 GCC 12 + Qt 6.7 头文件，对四个文件执行 `-fsyntax-only -std=c++20`
- 结果：`WlrVirtualInput` / `WlrKeyState` / `WlrComputer` / `ClientApp` **全部通过**
- 协议 XML 用 `wayland-scanner` 实际生成过 client-header 与 private-code，无报错

仍需真机构建与真机运行验证（见 12.5）。

### 12.4 本期范围（MVP）

**已实现**：键盘注入、鼠标绝对/相对移动、按键、滚轮、屏幕尺寸读取（wl_output）、多键区布局（xkb）。

**未实现**：
- 剪贴板与系统互通：目前只在 Deskflow 内部中转，不与 V11 上的其它应用交换剪贴板。
  后续可用 `zwlr_data_control_manager_v1` 补齐（协议 XML 已放进仓库）。
- 主控端（输入捕获）：Wayland 下没有可用接口，明确不支持。

### 12.5 下一步

1. 出 x86_64 包，确认 V10 上功能不退化（X11 路径完全没动）
2. 出 arm64 包（V11 是 aarch64），在 V11 上以「客户端」模式连 V10
3. 观察日志：成功时打印 `detected wayland platform, using wlroots virtual input`；
   失败会打印 `wlroots virtual input unavailable: ...` 并回退

---

## 13. 界面改造：技术选型与命名（2026-11-30）

### 13.1 参考对象的技术栈（实测）

| 对象 | 技术栈 | 依据 |
|---|---|---|
| `~/脚本/test-assistant` | **Web**：HTML + CSS 变量 + JS，Python 后端提供服务 | `index.html` 引入 `shared/ui/tokens.css` 等 |
| 麒麟「传书」`kylin-ipmsg` | **Qt5 Widgets** + 系统样式插件 | `ldd` 只有 Qt5Core/Gui/Widgets；系统装有 `libqt5-style-ukui.so` |
| 麒麟「设置」`ukui-control-center` | **Qt5 Quick/QML** | `ldd` 含 Qt5Qml/Qt5Quick |
| 本项目 | **Qt 6.7 Widgets（自编译）** | 既有代码，10,070 行 GUI |

### 13.2 结论：不换语言，做"主题层 + 布局重构"

三条硬约束决定了不能照搬：

1. **Qt5 的 ukui 样式插件在 Qt6 下不可用**。`libqt5-style-ukui.so` 是 Qt5 ABI，
   而本项目自带 Qt 6.7.3（V10 系统根本没有 Qt6）。所以"直接继承系统原生组件样式"做不到。
2. **设置应用是 QML**，其组件是 Qt5 QML 模块，Qt6 无法 import。
3. **传书是 Widgets**——与本项目同类，但它的外观来自系统样式插件，我们也加载不了。

因此可行方案是：**保持 C++ / Qt Widgets，写一套 QSS 主题复刻麒麟观感**，
设计变量直接取参考项目 `tokens.css`（浅灰底 + 白卡片 + 蓝灰主色 + 细描边 + 圆角）。
好处：V10/V11、x86/arm 表现完全一致，不依赖目标机装了什么主题包。

> 如果将来要"100% 原生"，唯一路径是在麒麟上拿到 Qt6 版的 ukui 样式插件并保证 ABI 匹配，
> 目前不现实。

### 13.3 命名变更（已完成）

| 项 | 旧 | 新 |
|---|---|---|
| 中文名 | Deskflow | **麒麟跨屏键鼠** |
| 英文名 | Deskflow | **Kylin KVM** |
| 项目名 | deskflow | **kylin-kvm** |
| 可执行文件 | deskflow / deskflow-core | **kylin-kvm / kylin-kvm-core** |
| deb 包名 | deskflow-local | **kylin-kvm** |
| 安装前缀 | /opt/deskflow | **/opt/kylin-kvm** |
| 配置目录 | ~/.config/Deskflow | **~/.config/kylin-kvm**（首次启动自动迁移） |
| 桌面文件 | org.deskflow.deskflow.desktop | **kylin-kvm.desktop**（Name=Kylin KVM / 麒麟跨屏键鼠） |
| 图标 | org.deskflow.deskflow | **kylin-kvm** |

实现要点：新增 `kAppDisplayName` 常量专供界面显示；`kAppName` 保留为路径安全的标识
（`kylin-kvm`）。两者分离，避免"显示名带空格/中文"污染配置文件路径。

### 13.4 主题层（已完成基础版）

- `src/lib/gui/Theme.{h,cpp}`：统一 Fusion 风格 + 调色板 + 中文字体回退
  （Noto Sans CJK SC → Source Han Sans CN → 文泉驿）
- `src/lib/gui/theme/kylin.qss`：按钮/输入框/选项卡/表格/菜单/滚动条/日志区等 20+ 控件
- 通过 qrc 内嵌，随程序分发，不依赖系统主题

### 13.5 下一步（界面重构的主体工作）

当前只是"换肤"，布局仍是上游结构。真正重构需要确认：

1. 主界面是否改为「左导航 + 右内容」？还是保持单页 + 分区卡片？
2. 是否拆成三个页面：**连接**（角色/地址/状态）、**屏幕布局**、**设置**？
3. 日志面板保留为底部可折叠，还是移到独立「诊断」页？
4. 是否需要深浅两套主题跟随系统？

确认后按 test-assistant 的视觉规范重排 MainWindow 与各对话框。
