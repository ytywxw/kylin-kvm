/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#pragma once

#include "deskflow/PlatformComputer.h"
#include "platform/WlrVirtualInput.h"

#include <memory>

namespace deskflow {

class WlrKeyState;
class EiClipboard;

//! 基于 wlroots 虚拟输入协议的被控端实现
/*!
 * 只实现「被控端」所需的能力：把服务端发来的键鼠事件注入本机合成器。
 * 不提供输入捕获（主控端），也不读写系统剪贴板（此版本仅内存中转）。
 */
class WlrComputer : public PlatformComputer
{
public:
  WlrComputer(IEventQueue *events, std::unique_ptr<WlrVirtualInput> input);
  ~WlrComputer() override;

  // IComputer overrides
  void *getEventTarget() const override;
  bool getClipboard(ClipboardID id, IClipboard *) const override;
  void getShape(std::int32_t &x, std::int32_t &y, std::int32_t &width, std::int32_t &height) const override;
  void getCursorPos(std::int32_t &x, std::int32_t &y) const override;

  // IPrimaryComputer overrides（被控端不使用，提供最小实现）
  void reconfigure(std::uint32_t activeSides) override;
  std::uint32_t activeSides() override;
  void warpCursor(std::int32_t x, std::int32_t y) override;
  std::uint32_t registerHotKey(KeyID key, KeyModifierMask mask) override;
  void unregisterHotKey(std::uint32_t id) override;
  void fakeInputBegin() override;
  void fakeInputEnd() override;
  std::int32_t getJumpZoneSize() const override;
  bool isAnyMouseButtonDown(std::uint32_t &buttonID) const override;
  void getCursorCenter(std::int32_t &x, std::int32_t &y) const override;

  // ISecondaryComputer overrides
  void fakeMouseButton(ButtonID id, bool press) override;
  void fakeMouseMove(std::int32_t x, std::int32_t y) override;
  void fakeMouseRelativeMove(std::int32_t dx, std::int32_t dy) const override;
  void fakeMouseWheel(ScrollDelta delta) const override;

  //! 注入单个按键（evdev 键码）
  void fakeKey(std::uint32_t keycode, bool isDown) const;

  // IPlatformComputer overrides
  void enable() override;
  void disable() override;
  void enter() override;
  bool canLeave() override;
  void leave() override;
  bool setClipboard(ClipboardID id, const IClipboard *clipboard) override;
  void checkClipboards() override;
  void openScreensaver(bool notify) override;
  void closeScreensaver() override;
  void screensaver(bool activate) override;
  void resetOptions() override;
  void setOptions(const OptionsList &options) override;
  void setSequenceNumber(std::uint32_t seqNum) override;
  std::string getSecureInputApp() const override;
  bool isPrimary() const override;

protected:
  // IPlatformComputer overrides
  void handleSystemEvent(const Event &event) override;
  void updateButtons() override;
  IKeyState *getKeyState() const override;

private:
  static std::uint32_t mapButtonToEvdev(ButtonID button);

  std::unique_ptr<WlrVirtualInput> m_input;
  WlrKeyState *m_keyState = nullptr;
  EiClipboard *m_clipboard = nullptr;

  std::int32_t m_x = 0;
  std::int32_t m_y = 0;
  std::int32_t m_w = 0;
  std::int32_t m_h = 0;
  mutable std::int32_t m_cursorX = 0;
  mutable std::int32_t m_cursorY = 0;
  std::uint32_t m_buttons = 0;
  std::uint32_t m_sequenceNumber = 0;
  OptionsList m_options;
  bool m_activated = false;
};

} // namespace deskflow
