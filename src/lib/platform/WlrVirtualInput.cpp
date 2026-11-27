/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif

#include "platform/WlrVirtualInput.h"

#include "base/Log.h"

#include "virtual-keyboard-unstable-v1-client-protocol.h"
#include "wlr-virtual-pointer-unstable-v1-client-protocol.h"

#include <xkbcommon/xkbcommon.h>

#include <sys/mman.h>
#include <unistd.h>
#include <wayland-client.h>

#include <algorithm>
#include <chrono>
#include <cstdlib>
#include <cstring>
#include <string>

namespace deskflow {

namespace {

constexpr std::uint32_t kVirtualPointerVersion = 2; // motion_absolute 需要 v2

// ---- wl_registry -----------------------------------------------------------
void onRegistryGlobal(
    void *data, wl_registry *registry, std::uint32_t name, const char *interface, std::uint32_t version
)
{
  static_cast<WlrVirtualInput *>(data)->handleGlobal(registry, name, interface, version);
}

void onRegistryGlobalRemove(void *, wl_registry *, std::uint32_t)
{
}

const wl_registry_listener kRegistryListener = {onRegistryGlobal, onRegistryGlobalRemove};

// ---- wl_output -------------------------------------------------------------
void onOutputGeometry(
    void *data, wl_output *, std::int32_t, std::int32_t, std::int32_t, std::int32_t, std::int32_t, const char *,
    const char *, std::int32_t
)
{
  (void)data;
}

void onOutputMode(void *data, wl_output *, std::uint32_t flags, std::int32_t width, std::int32_t height, std::int32_t)
{
  // 优先使用合成器标记为 current 的模式，否则取最大的一个
  auto *self = static_cast<WlrVirtualInput *>(data);
  static bool seenCurrent = false;
  if ((flags & WL_OUTPUT_MODE_CURRENT) != 0 || !seenCurrent) {
    self->setOutputSize(width, height);
    if ((flags & WL_OUTPUT_MODE_CURRENT) != 0) {
      seenCurrent = true;
    }
  }
}

void onOutputDone(void *, wl_output *)
{
}

void onOutputScale(void *, wl_output *, std::int32_t)
{
}

const wl_output_listener kOutputListener = {onOutputGeometry, onOutputMode, onOutputDone, onOutputScale};

} // namespace

WlrVirtualInput::~WlrVirtualInput()
{
  if (m_keyboard) {
    zwp_virtual_keyboard_v1_destroy(m_keyboard);
  }
  if (m_pointer) {
    zwlr_virtual_pointer_v1_destroy(m_pointer);
  }
  if (m_keyboardManager) {
    zwp_virtual_keyboard_manager_v1_destroy(m_keyboardManager);
  }
  if (m_pointerManager) {
    zwlr_virtual_pointer_manager_v1_destroy(m_pointerManager);
  }
  if (m_output) {
    wl_output_destroy(m_output);
  }
  if (m_seat) {
    wl_seat_destroy(m_seat);
  }
  if (m_registry) {
    wl_registry_destroy(m_registry);
  }
  if (m_display) {
    wl_display_flush(m_display);
    wl_display_disconnect(m_display);
  }
}

std::uint32_t WlrVirtualInput::nowMs()
{
  using namespace std::chrono;
  return static_cast<std::uint32_t>(duration_cast<milliseconds>(steady_clock::now().time_since_epoch()).count());
}

void WlrVirtualInput::handleGlobal(
    wl_registry *registry, std::uint32_t name, const char *interface, std::uint32_t version
)
{
  if (std::strcmp(interface, wl_seat_interface.name) == 0 && m_seat == nullptr) {
    m_seat = static_cast<wl_seat *>(wl_registry_bind(registry, name, &wl_seat_interface, std::min(version, 4u)));
  } else if (std::strcmp(interface, wl_output_interface.name) == 0 && m_output == nullptr) {
    m_output = static_cast<wl_output *>(wl_registry_bind(registry, name, &wl_output_interface, std::min(version, 2u)));
    wl_output_add_listener(m_output, &kOutputListener, this);
  } else if (std::strcmp(interface, zwp_virtual_keyboard_manager_v1_interface.name) == 0 && !m_keyboardManager) {
    m_keyboardManager = static_cast<zwp_virtual_keyboard_manager_v1 *>(
        wl_registry_bind(registry, name, &zwp_virtual_keyboard_manager_v1_interface, 1)
    );
  } else if (std::strcmp(interface, zwlr_virtual_pointer_manager_v1_interface.name) == 0 && !m_pointerManager) {
    m_pointerManager = static_cast<zwlr_virtual_pointer_manager_v1 *>(wl_registry_bind(
        registry, name, &zwlr_virtual_pointer_manager_v1_interface,
        std::min(version, kVirtualPointerVersion)
    ));
  }
}

void WlrVirtualInput::setOutputSize(std::int32_t width, std::int32_t height)
{
  if (width > 0 && height > 0) {
    m_width = width;
    m_height = height;
    m_haveOutputSize = true;
  }
}

bool WlrVirtualInput::init(std::string &error)
{
  m_display = wl_display_connect(nullptr);
  if (m_display == nullptr) {
    error = "无法连接 Wayland 显示（WAYLAND_DISPLAY 未设置？）";
    return false;
  }

  m_registry = wl_display_get_registry(m_display);
  wl_registry_add_listener(m_registry, &kRegistryListener, this);
  wl_display_roundtrip(m_display); // 收集全局接口
  wl_display_roundtrip(m_display); // 收取 output 的 mode 事件

  if (m_keyboardManager == nullptr && m_pointerManager == nullptr) {
    error = "合成器未提供 zwp_virtual_keyboard / zwlr_virtual_pointer 接口";
    return false;
  }

  if (m_keyboardManager != nullptr) {
    m_keyboard = zwp_virtual_keyboard_manager_v1_create_virtual_keyboard(m_keyboardManager, m_seat);
    if (m_keyboard != nullptr && !uploadKeymap(error)) {
      zwp_virtual_keyboard_v1_destroy(m_keyboard);
      m_keyboard = nullptr;
      return false;
    }
  }

  if (m_pointerManager != nullptr) {
    m_pointer = zwlr_virtual_pointer_manager_v1_create_virtual_pointer(m_pointerManager, m_seat);
  }

  wl_display_flush(m_display);

  if (m_keyboard == nullptr) {
    error = "虚拟键盘创建失败";
    return false;
  }

  LOG_INFO(
      "wlr 虚拟输入已就绪（键盘=%s 指针=%s 屏幕=%dx%d）", m_keyboard ? "是" : "否", m_pointer ? "是" : "否", m_width,
      m_height
  );
  return true;
}

bool WlrVirtualInput::uploadKeymap(std::string &error)
{
  xkb_context *ctx = xkb_context_new(XKB_CONTEXT_NO_FLAGS);
  if (ctx == nullptr) {
    error = "xkb_context_new 失败";
    return false;
  }

  xkb_keymap *keymap = xkb_keymap_new_from_names(ctx, nullptr, XKB_KEYMAP_COMPILE_NO_FLAGS);
  if (keymap == nullptr) {
    xkb_context_unref(ctx);
    error = "无法生成默认键盘布局（xkb_keymap_new_from_names 失败）";
    return false;
  }

  char *text = xkb_keymap_get_as_string(keymap, XKB_KEYMAP_FORMAT_TEXT_V1);
  xkb_keymap_unref(keymap);
  xkb_context_unref(ctx);

  if (text == nullptr) {
    error = "xkb_keymap_get_as_string 失败";
    return false;
  }

  const std::size_t len = std::strlen(text) + 1; // 含结尾 \0
  const int fd = memfd_create("deskflow-keymap", MFD_CLOEXEC);
  if (fd < 0) {
    free(text);
    error = "memfd_create 失败";
    return false;
  }

  const bool ok = (ftruncate(fd, static_cast<off_t>(len)) == 0) && (write(fd, text, len) == static_cast<ssize_t>(len));
  free(text);

  if (!ok) {
    close(fd);
    error = "写入键盘布局失败";
    return false;
  }

  zwp_virtual_keyboard_v1_keymap(m_keyboard, WL_KEYBOARD_KEYMAP_FORMAT_XKB_V1, fd, static_cast<std::uint32_t>(len));
  close(fd); // 合成器已 dup
  return true;
}

void WlrVirtualInput::key(std::uint32_t evdevKey, bool press)
{
  if (m_keyboard == nullptr) {
    return;
  }
  zwp_virtual_keyboard_v1_key(m_keyboard, nowMs(), evdevKey, press ? 1 : 0);
}

void WlrVirtualInput::motionAbsolute(std::int32_t x, std::int32_t y)
{
  if (m_pointer == nullptr) {
    return;
  }
  const auto version = wl_proxy_get_version(reinterpret_cast<wl_proxy *>(m_pointer));
  if (version >= kVirtualPointerVersion) {
    zwlr_virtual_pointer_v1_motion_absolute(
        m_pointer, nowMs(), static_cast<std::uint32_t>(x), static_cast<std::uint32_t>(y),
        static_cast<std::uint32_t>(m_width), static_cast<std::uint32_t>(m_height)
    );
    zwlr_virtual_pointer_v1_frame(m_pointer);
  } else {
    zwlr_virtual_pointer_v1_motion(
        m_pointer, nowMs(), wl_fixed_from_double(x), wl_fixed_from_double(y)
    );
    zwlr_virtual_pointer_v1_frame(m_pointer);
  }
}

void WlrVirtualInput::motionRelative(std::int32_t dx, std::int32_t dy)
{
  if (m_pointer == nullptr) {
    return;
  }
  zwlr_virtual_pointer_v1_motion(m_pointer, nowMs(), wl_fixed_from_double(dx), wl_fixed_from_double(dy));
  zwlr_virtual_pointer_v1_frame(m_pointer);
}

void WlrVirtualInput::button(std::uint32_t evdevButton, bool press)
{
  if (m_pointer == nullptr) {
    return;
  }
  zwlr_virtual_pointer_v1_button(m_pointer, nowMs(), evdevButton, press ? 1 : 0);
  zwlr_virtual_pointer_v1_frame(m_pointer);
}

void WlrVirtualInput::axis(bool horizontal, double value)
{
  if (m_pointer == nullptr) {
    return;
  }
  // WL_POINTER_AXIS_VERTICAL_SCROLL = 0, HORIZONTAL = 1
  zwlr_virtual_pointer_v1_axis(
      m_pointer, nowMs(), horizontal ? 1u : 0u, wl_fixed_from_double(value)
  );
  zwlr_virtual_pointer_v1_frame(m_pointer);
}

void WlrVirtualInput::flush()
{
  if (m_display != nullptr) {
    wl_display_flush(m_display);
  }
}

} // namespace deskflow
