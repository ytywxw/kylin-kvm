/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Kylin KVM Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

class QApplication;

namespace deskflow::gui {

//! 统一主题入口
/*!
 * 把参考项目（test-assistant）的设计变量落成 Qt 调色板 + 样式表：
 * 浅灰底、白色卡片、蓝灰主色、8~10px 圆角、1px 描边。
 * 在 QApplication 构造之后、创建窗口之前调用一次。
 */
class Theme
{
public:
  static void apply(QApplication *app);
};

} // namespace deskflow::gui
