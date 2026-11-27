/*
 * Deskflow -- mouse and keyboard sharing utility
 * SPDX-FileCopyrightText: (C) 2026 Deskflow Developers
 * SPDX-License-Identifier: GPL-2.0-only WITH LicenseRef-OpenSSL-Exception
 */

#include "platform/WlrComputer.h"

#include "base/Log.h"
#include "common/Settings.h"
#include "deskflow/ClipboardTypes.h"
#include "deskflow/IClipboard.h"
#include "deskflow/MouseTypes.h"
#include "platform/EiClipboard.h"
#include "platform/WlrKeyState.h"

namespace deskflow {

namespace {
constexpr std::uint32_t kBtnLeft = 0x110;   // BTN_LEFT
constexpr std::uint32_t kBtnRight = 0x111;  // BTN_RIGHT
constexpr std::uint32_t kBtnMiddle = 0x112; // BTN_MIDDLE
constexpr std::uint32_t kBtnSide = 0x113;   // BTN_SIDE
constexpr std::uint32_t kBtnExtra = 0x114;  // BTN_EXTRA

//! 每个滚轮格对应 wayland axis 的数值（libinput 惯例 15）
constexpr double kAxisPerNotch = 15.0;
constexpr double kNotch = 120.0;
} // namespace

WlrComputer::WlrComputer(IEventQueue *events, std::unique_ptr<WlrVirtualInput> input)
    : PlatformComputer(events), m_input(std::move(input))
{
  m_w = m_input->width();
  m_h = m_input->height();
  m_cursorX = m_w / 2;
  m_cursorY = m_h / 2;
  m_clipboard = new EiClipboard(kClipboardClipboard);
  m_keyState = new WlrKeyState(this, events);
  LOG_INFO("wlr 后端已启用：屏幕 %dx%d（被控端）", m_w, m_h);
}

WlrComputer::~WlrComputer()
{
  delete m_keyState;
  delete m_clipboard;
}

void *WlrComputer::getEventTarget() const
{
  return const_cast<void *>(static_cast<const void *>(this));
}

bool WlrComputer::getClipboard(ClipboardID id, IClipboard *dst) const
{
  if (dst == nullptr || m_clipboard == nullptr || id != kClipboardClipboard) {
    return false;
  }
  return IClipboard::copy(dst, m_clipboard);
}

void WlrComputer::getShape(std::int32_t &x, std::int32_t &y, std::int32_t &w, std::int32_t &h) const
{
  x = m_x;
  y = m_y;
  w = m_w;
  h = m_h;
}

void WlrComputer::getCursorPos(std::int32_t &x, std::int32_t &y) const
{
  x = m_cursorX;
  y = m_cursorY;
}

void WlrComputer::reconfigure(std::uint32_t)
{
}

std::uint32_t WlrComputer::activeSides()
{
  return 0;
}

void WlrComputer::warpCursor(std::int32_t x, std::int32_t y)
{
  m_cursorX = x;
  m_cursorY = y;
  m_input->motionAbsolute(x, y);
  m_input->flush();
}

std::uint32_t WlrComputer::registerHotKey(KeyID, KeyModifierMask)
{
  return 0;
}

void WlrComputer::unregisterHotKey(std::uint32_t)
{
}

void WlrComputer::fakeInputBegin()
{
}

void WlrComputer::fakeInputEnd()
{
}

std::int32_t WlrComputer::getJumpZoneSize() const
{
  return 1;
}

bool WlrComputer::isAnyMouseButtonDown(std::uint32_t &buttonID) const
{
  if (m_buttons == 0) {
    return false;
  }
  buttonID = m_buttons;
  return true;
}

void WlrComputer::getCursorCenter(std::int32_t &x, std::int32_t &y) const
{
  x = m_w / 2;
  y = m_h / 2;
}

std::uint32_t WlrComputer::mapButtonToEvdev(ButtonID button)
{
  switch (button) {
  case kButtonLeft:
    return kBtnLeft;
  case kButtonMiddle:
    return kBtnMiddle;
  case kButtonRight:
    return kBtnRight;
  case kButtonExtra0:
    return kBtnSide;
  case kButtonExtra1:
    return kBtnExtra;
  default:
    return kBtnLeft;
  }
}

void WlrComputer::fakeMouseButton(ButtonID id, bool press)
{
  const auto code = mapButtonToEvdev(id);
  m_input->button(code, press);

  const std::uint32_t mask = 1u << (id == 0 ? 0 : (id - 1));
  if (press) {
    m_buttons |= mask;
  } else {
    m_buttons &= ~mask;
  }
  m_input->flush();
}

void WlrComputer::fakeMouseMove(std::int32_t x, std::int32_t y)
{
  m_cursorX = x;
  m_cursorY = y;
  m_input->motionAbsolute(x, y);
  m_input->flush();
}

void WlrComputer::fakeMouseRelativeMove(std::int32_t dx, std::int32_t dy) const
{
  m_cursorX += dx;
  m_cursorY += dy;
  m_input->motionRelative(dx, dy);
  m_input->flush();
}

void WlrComputer::fakeMouseWheel(ScrollDelta delta) const
{
  delta = applyScrollModifier(delta);
  if (delta.y != 0) {
    // 与 X11/EI 保持一致的方向
    m_input->axis(false, -delta.y / kNotch * kAxisPerNotch);
  }
  if (delta.x != 0) {
    m_input->axis(true, -delta.x / kNotch * kAxisPerNotch);
  }
  m_input->flush();
}

void WlrComputer::fakeKey(std::uint32_t keycode, bool isDown) const
{
  if (m_keyState != nullptr) {
    // xkb 使用 X 键码，evdev 键码需要 +8
    m_keyState->updateXkbState(keycode + 8, isDown);
  }
  m_input->key(keycode, isDown);
  m_input->flush();
}

void WlrComputer::enable()
{
  m_activated = true;
}

void WlrComputer::disable()
{
  m_activated = false;
}

void WlrComputer::enter()
{
  m_activated = true;
}

bool WlrComputer::canLeave()
{
  return true;
}

void WlrComputer::leave()
{
  m_activated = false;
}

bool WlrComputer::setClipboard(ClipboardID id, const IClipboard *clipboard)
{
  if (clipboard == nullptr || m_clipboard == nullptr || id != kClipboardClipboard) {
    return false;
  }
  return IClipboard::copy(m_clipboard, clipboard);
}

void WlrComputer::checkClipboards()
{
}

void WlrComputer::openScreensaver(bool)
{
}

void WlrComputer::closeScreensaver()
{
}

void WlrComputer::screensaver(bool)
{
}

void WlrComputer::resetOptions()
{
  m_options.clear();
}

void WlrComputer::setOptions(const OptionsList &options)
{
  m_options = options;
}

void WlrComputer::setSequenceNumber(std::uint32_t seqNum)
{
  m_sequenceNumber = seqNum;
}

std::string WlrComputer::getSecureInputApp() const
{
  return {};
}

bool WlrComputer::isPrimary() const
{
  return false; // 本后端只用于被控端
}

void WlrComputer::handleSystemEvent(const Event &)
{
}

void WlrComputer::updateButtons()
{
}

IKeyState *WlrComputer::getKeyState() const
{
  return m_keyState;
}

} // namespace deskflow
