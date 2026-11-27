/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include <cstdint>
#include <string>

struct wl_display;
struct wl_registry;
struct wl_seat;
struct wl_output;
struct zwp_virtual_keyboard_manager_v1;
struct zwp_virtual_keyboard_v1;
struct zwlr_virtual_pointer_manager_v1;
struct zwlr_virtual_pointer_v1;

namespace deskflow {

//! 极简 wlroots 虚拟输入后端
/*!
 * 通过 zwp_virtual_keyboard_manager_v1 与 zwlr_virtual_pointer_manager_v1
 * 直接向合成器注入键鼠事件。不需要 xdg-desktop-portal，也不需要 root。
 *
 * 适用于 Kylin V11（kylin-wlcom）这类开放了 wlroots 协议的合成器；
 * 若合成器未声明这些全局接口，init() 会失败，调用方应回退到其它后端。
 */
class WlrVirtualInput
{
public:
  WlrVirtualInput() = default;
  ~WlrVirtualInput();

  WlrVirtualInput(const WlrVirtualInput &) = delete;
  WlrVirtualInput &operator=(const WlrVirtualInput &) = delete;

  //! 连接 wayland、绑定全局接口并创建虚拟设备；失败时返回 false 并填充 error
  bool init(std::string &error);

  //! 键盘注入是否可用（鼠标可单独缺失）
  bool keyboardReady() const
  {
    return m_keyboard != nullptr;
  }
  bool pointerReady() const
  {
    return m_pointer != nullptr;
  }

  std::int32_t width() const
  {
    return m_width;
  }
  std::int32_t height() const
  {
    return m_height;
  }

  //! evdev 键码（linux input code，非 X 键码）
  void key(std::uint32_t evdevKey, bool press);
  void motionAbsolute(std::int32_t x, std::int32_t y);
  void motionRelative(std::int32_t dx, std::int32_t dy);
  //! evdev 按钮码，如 BTN_LEFT=0x110
  void button(std::uint32_t evdevButton, bool press);
  //! axis: false=垂直, true=水平
  void axis(bool horizontal, double value);
  void flush();

  //! 供 wl_registry 监听器回调使用（内部接口）
  void handleGlobal(wl_registry *registry, std::uint32_t name, const char *interface, std::uint32_t version);
  void setOutputSize(std::int32_t width, std::int32_t height);

private:
  bool uploadKeymap(std::string &error);
  static std::uint32_t nowMs();

  wl_display *m_display = nullptr;
  wl_registry *m_registry = nullptr;
  wl_seat *m_seat = nullptr;
  wl_output *m_output = nullptr;

  zwp_virtual_keyboard_manager_v1 *m_keyboardManager = nullptr;
  zwp_virtual_keyboard_v1 *m_keyboard = nullptr;
  zwlr_virtual_pointer_manager_v1 *m_pointerManager = nullptr;
  zwlr_virtual_pointer_v1 *m_pointer = nullptr;

  std::int32_t m_width = 1920;
  std::int32_t m_height = 1080;
  bool m_haveOutputSize = false;
};

} // namespace deskflow
