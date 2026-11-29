# 功能精简评估（面向麒麟跨屏键鼠）

> 2026-11-30。每一项都基于代码实测，标注了位置与依据。
> 判断标准：**这个产品真正被用到的只有三件事——连上、摆好屏幕、共用剪贴板。**
> 其余功能只有"解决特定故障"或"满足特定环境"时才用得上，不应占据主路径。

## 1. 先看结论

| 档位 | 数量 | 处理方式 | 预计影响 |
|---|---:|---|---|
| A 直接删 | 6 项 | 删代码 + 删 UI | 约 500 行逻辑 + 6 个开关，零风险 |
| B 隐藏/固定默认 | 7 项 | 保留代码，UI 收进"高级"或直接去掉 | 约 1,000 行 UI，行为不变 |
| C 保留但简化 | 5 项 | 保留功能，减少可调项 | 界面复杂度明显下降 |
| D 绝不能删 | 6 项 | —— | 删了产品不成立 |

精简后：设置页 **5 页 → 2 页**，服务器配置 **3 页 → 2 页**，屏幕属性 **5 组 → 2 组**。

---

## 2. A 档：建议直接删（6 项）

### ① 自动更新检查

| 项 | 内容 |
|---|---|
| 代码 | `gui/VersionChecker.cpp`（129 行）、状态栏更新按钮、`Gui::AutoUpdateCheck`、`Gui::UpdateCheckUrl` |
| 依据 | URL 是 `https://api.deskflow.org/version`（`common/UrlConstants.h:21`，`kOrgDomain = deskflow.org`）。改名 kylin-kvm 后这个域名完全不属于你；而且内网环境不可达，勾上只会静默失败 |
| 收益 | 129 行 + 一个网络请求 + 状态栏一个按钮 |
| 风险 | 无。默认值本来就是"未设置"（等价 false），绝大多数用户从没开过 |

### ② 帮助（外链 wiki）

| 项 | 内容 |
|---|---|
| 代码 | `dialogs/HelpDialog.cpp`（94 行）+ `MainWindow::m_helpPath` 分支 |
| 依据 | 本地帮助文件**根本没打包**（`deploy/linux/deploy.cmake` 里没有任何 help 资源），所以走的是 `kUrlWiki` = `https://deskflow.org/wiki`。内网点"帮助"只会打开一个打不开的网页 |
| 收益 | 94 行 + 一个死入口 |
| 风险 | 无。若想保留，应改成内嵌的一页图文说明，而不是外链 |

### ③ 提权守护（`cbElevateDaemon`）

| 项 | 内容 |
|---|---|
| 代码 | `SettingsDialog.ui` 高级页 + `Daemon::Elevate` 读写 |
| 依据 | 这是 Windows 时代"以服务方式提权运行"的开关。`deskflow-daemon` 已被我们删除，Linux 上没有守护进程，**勾选后没有任何效果** |
| 收益 | 一个误导性开关 |
| 风险 | 无 |

### ④ Win32KeepForeground

| 项 | 内容 |
|---|---|
| 代码 | 17 处引用，全部是设置项定义与内部映射 |
| 依据 | Windows 专用（保持前台窗口）。Linux 后端根本不存在这个概念 |
| 收益 | 清掉一批 Windows 遗留 |
| 风险 | 无 |

### ⑤ 首次连接提示 / 服务器首次启动提示

| 项 | 内容 |
|---|---|
| 代码 | `MainWindow.cpp:941-971`，`ShownFirstConnectedMessage`、`ShownServerFirstStartMessage` |
| 依据 | 两个一次性弹窗，内容与界面上的状态栏重复，属于噪音 |
| 收益 | 两个弹窗分支 |
| 风险 | 无 |

### ⑥ GUI 调试日志（`cbGuiDebug`）

| 项 | 内容 |
|---|---|
| 代码 | 设置 → 日志页的复选框 |
| 依据 | 只有开发者用；普通用户勾了只会让日志膨胀 |
| 收益 | 一个开关 |
| 风险 | 无（保留代码，改用命令行开关或编译期宏） |

---

## 3. B 档：建议隐藏或固定默认值（7 项，不删逻辑）

> 这一档的特点是：**默认值就是正确答案，让用户去改反而会改坏。**

### ⑦ 相对鼠标（`cbRelativeMouseMoves`）

- 只对 3D 游戏、远程桌面、CAD 有意义；跨屏办公场景下开启会导致指针漂移
- 默认 false，UI 占"杂项"组一行
- 建议：删 UI，固定 false

### ⑧ 四角切换 + 双击切屏

- 三种切屏方式（边缘、四角、双击）里，**只有"移到边缘"是主流用法**；四角和双击都是误触来源
- 代码：`ComputerSettingsDialog.ui` 的 `groupDeadCorners`（4 个复选框 + 尺寸）、`SettingsDialog` 的 `cbSwitchDoubleTap`
- 建议：删四角与双击的 UI；**保留"切换延时"**（防误触，真有用）

### ⑨ 修饰键映射（Meta / Shift / Alt / Super / Ctrl / AltGr 六个下拉）

- 只在 macOS / Windows / Linux 混合环境需要（比如 Cmd 对应 Ctrl）
- 纯麒麟环境全是默认值
- 代码：`ComputerSettingsDialog.ui` 的 `groupModifers`，占了整个屏幕属性对话框近一半高度
- 建议：从主界面移走，收进"高级"；底层映射逻辑保留

### ⑩ 屏幕别名（aliases）

- 多网卡、多 IP、DHCP 改名时用来兜底匹配
- 普通用户一台机器一个固定主机名，从不用
- 建议：收进高级

### ⑪ 协议选择（Synergy / Barrier）

- 只有需要与旧版 Synergy、Barrier 或麒麟自带"多端协同"互通时才用
- 默认就是 Barrier 协议
- **前提：如果确定只部署自己的两端，可以固定 Deskflow 协议并删掉这个选项**
- 风险：删了之后与 kylin-connectivity 自带版可能握不上手

### ⑫ 语言下拉

- 实际只打包了 `kylin-kvm_zh_CN.ts`，`I18N::detectedLanguages()` 只返回已安装的翻译，下拉里其实只有"中文"和"English"
- 建议：如果只面向中文用户，删下拉、跟随系统；保留代码
- 收益：设置页少一个永远不需要动的控件

### ⑬ 托盘图标样式（彩色 / 单色）

- 默认单色（`SymbolicTrayIcon` 默认 true），与麒麟托盘风格一致
- 几乎没人会去改；改了反而可能和主题冲突
- 建议：固定单色，删设置

---

## 4. C 档：保留功能，但减少可调项（5 项）

### ⑭ 锁键修复（CapsLock / NumLock / ScrollLock 半双工、XTest、WeakX11Focus）

- **这些不是可选项，是 X11 下的真实故障修复**（按键状态不同步会表现为"CapsLock 亮了但打出来是小写"）
- 建议：**保留，但默认全开，UI 收进高级**。不要删逻辑

### ⑮ 热键与动作

- 热键切屏是实用功能，但"动作编辑器"（触发时机 × 动作类型 × 目标 × 锁定光标）组合过于自由
- 建议：保留热键，把动作收敛为 3 个固定类型（切到某屏 / 按方向切 / 锁定光标），去掉"触发时机"的自由组合
- 收益：`ActionDialog.ui`（188 行）+ `ActionDialog.cpp`（154 行）可大幅简化

### ⑯ 滚动设置（反转 + 速度倍率）

- 反转偶有需要（客户端滚轮方向异常），**速度倍率几乎没人调**
- 建议：留反转，删 X/Y 两个速度倍率

### ⑰ 剪贴板容量上限

- 保留剪贴板（核心），但"上限 3MB"这个数值不必暴露
- 建议：固定 3MB，删数值框

### ⑱ 日志文件路径手填

- 保留日志与级别，删掉"路径 + 浏览"这一行
- 固定到 `~/.config/kylin-kvm/kylin-kvm.log`

---

## 5. D 档：绝不能删（6 项）

| 功能 | 原因 |
|---|---|
| TLS（含自签证书） | 默认开启；关掉后与任何标准 Deskflow/Synergy 客户端握手失败。内网也需要它防误连 |
| 屏幕布局画布 | 产品本体。没有它就不是 KVM |
| 剪贴板 | 用户感知最强的功能，删了体验断崖 |
| 服务器地址历史 | 客户端每次都要输 IP 是灾难 |
| 日志 | 唯一的排障手段，出问题时没有它只能靠猜 |
| 修饰键/锁键的**底层逻辑** | 即使 UI 删了，服务端仍要靠它转发按键状态 |

---

## 6. 精简后的界面形态

| 界面 | 现在 | 精简后 |
|---|---|---|
| 设置 | 5 页：通用 / 窗口 / 日志 / 网络 / 高级 | **2 页**：通用（语言固定、启动行为、关闭行为）/ 网络与安全（端口、TLS） |
| 服务器配置 | 3 页：屏幕 / 热键 / 高级（6 组） | **2 页**：屏幕 / 热键（高级内容折进屏幕页的"高级"按钮） |
| 屏幕属性 | 5 组：名称 / 修饰键 / 死角 / 修复 / 别名 | **2 组**：名称 / 修复（其余进"高级"折叠区） |
| 客户端配置 | 1 页：5 个开关 | **3 项**：动态重连、语言同步、滚动反转 |
| 主界面 | 角色 + 配置 + 启停 + 日志 | 不变（结构另议） |

代码量估计：

- 删除约 **500 行**逻辑（VersionChecker、HelpDialog、首次提示分支、Win32 残留）
- 减少约 **1,500 行** UI 定义（三个 .ui 文件合计 2,577 行，可压到约 1,100 行）

---

## 7. 需要你先确认的 4 个前提

这几个答案会改变 B 档的判断：

1. **要不要和麒麟自带的"多端协同"（kylin-connectivity）互通？**
   - 要 → 协议选择必须保留
   - 不要 → 可固定协议、删选项
2. **只发中文包，还是要保留多语言能力？**
   - 只发中文 → 删语言下拉
3. **会不会出现 macOS / Windows 作为一端？**
   - 不会（纯麒麟）→ 修饰键映射可完全隐藏
4. **是否需要企业批量部署（用配置文件下发屏幕布局）？**
   - 需要 → 外部配置文件保留
   - 不需要 → 删，这个开关开着会忽略 GUI 配置，对普通用户是坑

## 8. 建议执行顺序

1. **先做 A 档**（6 项）：纯删除，不改变任何现有行为，构建跑通即可
2. 再做 C 档的界面收敛（锁键修复默认开、动作编辑器简化、日志路径固定）
3. 最后按你确认的 4 个前提做 B 档

A 档完成后，设置页就能从 5 页压到 4 页，服务器高级页能少 3 组——界面会立刻清爽。

---

## 9. 执行记录（2026-11-30）

三档全部实施，`git diff` 合计 **23 个文件，+56 / −1,567 行**。

### 9.1 A 档：已删除（6 项）

| 项 | 具体改动 |
|---|---|
| 自动更新检查 | 删除 `VersionChecker.{cpp,h}`（129 行）；移除 `MainWindow` 的成员、连接、启动时检查、`openGetNewVersionUrl`；移除 `StatusBar` 的更新按钮 `m_btnUpdate`、`updateFound`、`requestUpdateVersion`；删除 `messages::showUpdateCheckOption`；删除 `Gui::AutoUpdateCheck`、`Gui::UpdateCheckUrl` 与 `kUrlUpdateCheck` |
| 帮助 | 删除 `dialogs/HelpDialog.{cpp,h}`（94 行）；移除菜单项“帮助”、快捷键、`setHelpFilePath`、`showHelpViewer`、`m_helpPath`；删除 `<QDesktopServices>` 依赖 |
| 提权守护 | 删除整个 `groupService` 分组（含 `cbElevateDaemon`）及其 12 处读写逻辑；不再写 `ProcessMode`（固定 Desktop） |
| Win32 前台保持 | 删除 `cbWin32KeepForeground` 及其加载/保存/启用/修改判定 |
| 首次连接提示 | 删除 `showFirstServerStartMessage`、`showFirstConnectedMessage` 两个消息函数与两处调用 |
| GUI 调试日志 | 删除 `cbGuiDebug` 及 6 处读写；`Log::GuiDebug` 键保留但无 UI |

### 9.2 B 档：已隐藏并固定（7 项）

| 项 | 处理方式 |
|---|---|
| 相对鼠标 | 删 UI 与读写；`server/relativeMouseMoves` 键保留，值不再变化 |
| 四角 + 双击切屏 | 删除屏幕属性里的 `groupDeadCorners`（4 个复选 + 尺寸）、服务器高级页的 `cbSwitchDoubleTap` / `sbSwitchDoubleTap` |
| 修饰键映射 | 删除屏幕属性的 `groupModifers`（6 个下拉）及全部读写；底层 `modifier*` 键仍被 `Config` 读取，旧配置继续生效 |
| 屏幕别名 | 删除 `groupAliases` 与 4 个别名槽函数；`Config` 仍解析别名，老配置里的别名继续可用 |
| 协议选择 | 删除 2 个单选；保存时固定 `barrier`（本项目与 Deskflow 1.27 的握手协议名） |
| 语言下拉 | 删除语言标签与下拉；不再写 `Core::Language`，由系统 locale 决定（麒麟中文环境即 zh_CN） |
| 托盘图标样式 | 删除 2 个单选；固定单色（`SymbolicTrayIcon` 默认 true） |

### 9.3 C 档：已简化（5 项）

| 项 | 处理方式 |
|---|---|
| 锁键修复 | `Settings::computerDefaults` 中 `halfDuplex*` 默认改为 **true**（X11 下 CapsLock/NumLock/ScrollLock 状态不同步是真实故障）；UI 仍可单独关闭 |
| 动作编辑器 | 删除“触发时机”下拉（固定按下触发）；动作类型从 8 项收敛为 **6 项**（去掉“切到下一台电脑”“重启服务端”）。为避免删项导致索引错位，改为代码填充并写入 `userData` 存真实类型值 |
| 滚动速度倍率 | 删除 X/Y 两个倍率输入；保存时固定 1.0；保留“反转”开关 |
| 剪贴板上限 | 删除容量输入框；保存时固定 3 MB |
| 日志路径 | 删除路径输入与浏览按钮；保存时固定默认路径（`~/<app>.log`） |

### 9.4 刻意保留的东西

- `Settings` 中 7 个“无 UI”的键（`SymbolicTrayIcon`、`GuiDebug`、`Daemon::Elevate`、`RelativeMouseMoves`、`EnableSwitchDoubleTap`、`SwitchDoubleTap`、`Win32KeepForeground`）**保留定义**，并加行内注释。
  理由：旧配置文件里可能已有这些键，删定义会让升级时的配置迁移出错；保留后既可读也不影响行为。
- 修饰键、死角、别名的**底层数据与解析逻辑**全部保留。它们不再出现在 UI，但 `Config` 仍能读懂旧配置，不会因为升级而改变既有布局行为。

### 9.5 验证方式与结果

本机无法完整构建（无系统 Qt），采用三层静态校验：

1. **uic 生成**：用 Qt 6.7 的 `uic` 对全部 8 个 `.ui` 生成头文件，**8/8 通过**，说明删控件后 XML 结构完整
2. **控件引用核对**：把 8 个界面的生成头与对应 `.cpp` 逐一比对，**代码引用的 129 个控件全部存在，缺失 0**
3. **语法检查**：GCC 12 + Qt 6.7 头 + 生成的 ui 头，对 11 个改动文件执行 `-fsyntax-only -std=c++20`，**11/11 通过**

### 9.6 尚未做的（等结构确定）

- 设置页仍是 5 个分页（通用/窗口/日志/网络/高级），只是每页控件大幅减少；**合并为 2 页要等主界面结构定稿后一起做**
- 服务器高级页仍保留“剪贴板/切换/心跳/外部配置”四组，外部配置文件按你的要求（不做企业下发）后续可再删
- 翻译文件 `kylin-kvm_zh_CN.ts` 里仍留有已删控件的条目，重新 `lupdate` 时会自动清理，不影响编译

---

## 10. 第二轮精简（前提改为「首次安装」，2026-11-30）

前提变化：**不考虑旧配置迁移**，所有升级兼容代码视同废码。

### 10.1 删除的设置兼容层（约 180 行）

| 项 | 说明 |
|---|---|
| `Settings::upgradeSettings()` | 把 `screen_*` 改名成 `computer_*`、把 `internalConfig/*` 搬到 `server/*`、把旧 screens 数组拆成 computer 组——全是升级路径 |
| `m_upgradedMap` | 16 条旧键 → 新键映射 |
| `InternalConfig` 命名空间 | 15 个旧键（`internalConfig/numRows`、`protocol`、`clipboardSharing` 等） |
| `cleanSettings()` / `cleanStateSettings()` | 清理“不属于当前版本”的键；首次安装没有这类键 |
| `m_validKeys` / `m_validGroup` / `m_oldServerConfigKeys` | 上述清理函数的数据表，共约 100 行 |
| `Settings::validKeys()` / `restoreDefaultSettings()` | 无任何调用者 |
| `migrateLegacyConfig()` | 上一轮我们自己加的 `~/.config/Deskflow` → `~/.config/kylin-kvm` 迁移 |
| `Core::UseHooks` | Windows 低级钩子，Linux 无实现 |

`removeUnknownComputers()` 因依赖 `m_validGroup` 被重写为「只删 `computer_*` 组中不属于当前布局的项」，语义更准确。

### 10.2 删除的平台死分支（约 40 行）

`ServerApp::createComputer()` 与 `ClientApp::createComputer()` 里仍有
`#if defined(Q_OS_WIN) → MSWindowsComputer` / `#elif Q_OS_MACOS → OSXComputer` 分支。
这两个类已在上一轮删除，分支因 `#if` 不参与编译而残留。现已整块移除，两个函数只保留
Wayland / X11 两条路径。

### 10.3 界面第二轮（约 810 行 .ui）

| 项 | 处理 |
|---|---|
| **外部配置文件** | 整块删除（分组、路径输入、浏览按钮、`toggleExternalConfig`、`browseConfigFile`、`setServerConfig`）。同时移除主界面的「导出服务器配置」按钮与 `saveServerConfig()` |
| **锁键修复三项** | 复选框删除，固定为开启（默认值上一轮已改 true） |
| **语言同步** | 客户端配置里的复选框删除（单一中文环境无意义） |
| **标题显示版本** | 删除复选框 |
| **开发者名单** | 关于对话框里的 “Important Developers” 分组与 30 行名单常量删除 |
| **菜单重复项** | 文件菜单里的启动/重启/停止删除（主界面与托盘已有入口），只留退出 |
| **设置分页 5 → 2** | 窗口/日志/高级并入「常规」，只留 **常规** 与 **网络与安全** |

设置页最终结构：

```
常规：防休眠 · 启动显示/自动隐藏 · 关闭到托盘 · 日志级别与写文件 · 进出命令 · 清除设置
网络与安全：网卡 · 端口 · TLS 证书（路径/长度/重新生成/要求客户端证书）
```

服务器配置仍是 3 页（屏幕 / 热键 / 高级），高级页由 6 组减为 3 组（剪贴板、切换延时、心跳）。

### 10.4 明确「能做但不做」的四项

| 项 | 规模 | 不做的原因 |
|---|---|---|
| 协议版本兼容 `ClientProxy1_0..1_8` | 991 行 | 是**继承链**（1_8→1_7→…→1_0），不是并列文件。只留最新版必须把它们拍平成一个类，协议逻辑一旦改错，两端握手直接失败，风险远超收益 |
| `Config` 文本解析器 | 约 1,000 行 | `ServerApp.cpp:118` 显示 core 是 `configStream >> *m_config` 读取布局的，解析器是**运行必需路径**，不是“外部配置专用” |
| `ProcessMode`（桌面/服务）+ `DaemonIpcClient` | 约 300 行 | Linux 恒为 Desktop，但分支贯穿 `CoreProcess` 的启动/停止/重启（22 处）。删它要重写启停路径，属于核心功能，改错会导致 GUI 无法启动 core |
| `XdpClipboardRetried` / `XdpRestoreToken` | 22 处 | Wayland portal 剪贴板恢复用；V11 现在走 wlr 后端用不到，但保留给未来 portal 可用时 |

### 10.5 验证

- `uic` 生成 8 个界面头：**8/8 通过**
- 控件引用核对：**缺失 0**
- 语法检查（GCC 12 + Qt 6.7）：8 个改动文件 **8/8 通过**

### 10.6 累计效果

| | 第一轮 | 第二轮 | 合计 |
|---|---:|---:|---:|
| 文件 | 23 | 20 | — |
| 删除行 | −1,567 | −1,030 | **−2,597** |
| 新增行 | +56 | +91 | +147 |
| 设置分页 | 5 → 5 | 5 → **2** | — |
| `Settings.{h,cpp}` | — | 664 → **约 560** | — |
