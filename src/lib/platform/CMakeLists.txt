# SPDX-FileCopyrightText: (C) 2024 - 2026 Chris Rizzitello <sithlord48@gmail.com>
# SPDX-FileCopyrightText: (C) 2012 - 2024 Symless Ltd
# SPDX-FileCopyrightText: (C) 2009 - 2012 Nick Bolton
# SPDX-License-Identifier: MIT

# Wayland 后端（libei + xdg-desktop-portal）。
# 后端是“编译期决定有没有、运行期按 XDG_SESSION_TYPE 选择”：
#   V10/V10 SP1 走 X11，V11（Kylin-WLCOM）走 Wayland。
# 因此默认 ON —— 同一个 deb 才能同时覆盖 V10 与 V11。
# 仅当确定只部署在 V10 上时，才用 -DENABLE_WAYLAND=OFF 编一个更小的包。
option(ENABLE_WAYLAND "Build the Wayland backend (libei + xdg-desktop-portal)" ON)

# wlroots 虚拟输入后端：直接向合成器注入键鼠，不需要 portal/EIS/root。
# 麒麟 V11（kylin-wlcom）支持该路径；若合成器未声明相关协议，运行时会自动回退。
option(ENABLE_WLR_BACKEND "Build the wlroots virtual-input backend" ON)

if(UNIX AND NOT APPLE)
  include(FindPkgConfig)
  find_package(PkgConfig REQUIRED)

  pkg_check_modules(LIBXKBCOMMON REQUIRED xkbcommon)
  message(STATUS "xkbcommon version: ${LIBXKBCOMMON_VERSION}")

  pkg_check_modules(LIBXKBREGISTRY REQUIRED xkbregistry)
  message(STATUS "xkbregistry version: ${LIBXKBREGISTRY_VERSION}")

  if(ENABLE_WLR_BACKEND)
    pkg_check_modules(WAYLAND_CLIENT REQUIRED wayland-client)
    message(STATUS "wayland-client version: ${WAYLAND_CLIENT_VERSION}")
    find_program(WAYLAND_SCANNER NAMES wayland-scanner REQUIRED)
    message(STATUS "wayland-scanner: ${WAYLAND_SCANNER}")
  endif()

  if(ENABLE_WAYLAND)
    pkg_check_modules(LIBEI REQUIRED QUIET "libei-1.0 >= ${REQUIRED_LIBEI_VERSION}")
    message(STATUS "libei version: ${LIBEI_VERSION}")

    pkg_check_modules(LIBPORTAL REQUIRED QUIET "libportal >= ${REQUIRED_LIBPORTAL_VERSION}")
    message(STATUS "libportal version: ${LIBPORTAL_VERSION}")

    # Check if we have the restore ability in the IC portal
    include(CMakePushCheckState)
    include(CheckSymbolExists)
    cmake_push_check_state(RESET)
    set(CMAKE_REQUIRED_INCLUDES "${CMAKE_REQUIRED_INCLUDES};${LIBPORTAL_INCLUDE_DIRS};")
    set(CMAKE_REQUIRED_LIBRARIES "${CMAKE_REQUIRED_LIBRARIES};${LIBPORTAL_LINK_LIBRARIES};")
    check_symbol_exists(xdp_input_capture_session_get_restore_token "libportal/inputcapture.h" HAVE_IC_RESTORE)
    check_symbol_exists(xdp_session_request_clipboard "libportal/portal-helpers.h;libportal/clipboard.h" HAVE_LP_CLIPBOARD)
    check_symbol_exists(xdp_global_shortcut_new "libportal/globalshortcuts.h" HAVE_LP_SHORTCUTS)
    cmake_pop_check_state()
  else()
    message(STATUS "Wayland backend disabled (ENABLE_WAYLAND=OFF), X11 only")
  endif()
endif()

if(UNIX AND NOT APPLE)
  set(PLATFORM_SOURCES
    EiClipboard.cpp
    EiClipboard.h
    XDGPortalRegistry.h
    XDGPowerManager.cpp
    XDGPowerManager.h
    XDGKeyUtil.h
    XDGKeyUtil.cpp
  )
  if (BUILD_X11_SUPPORT)
    configure_file(XWindowsConfig.h.in XWindowsConfig.h @ONLY)
    list(APPEND PLATFORM_SOURCES
      XWindowsClipboard.cpp
      XWindowsClipboard.h
      XWindowsClipboardAnyBitmapConverter.cpp
      XWindowsClipboardAnyBitmapConverter.h
      XWindowsClipboardBMPConverter.cpp
      XWindowsClipboardBMPConverter.h
      XWindowsClipboardHTMLConverter.cpp
      XWindowsClipboardHTMLConverter.h
      XWindowsClipboardTextConverter.cpp
      XWindowsClipboardTextConverter.h
      XWindowsClipboardUCS2Converter.cpp
      XWindowsClipboardUCS2Converter.h
      XWindowsClipboardUTF8Converter.cpp
      XWindowsClipboardUTF8Converter.h
      XWindowsComputer.cpp
      XWindowsComputer.h
      XWindowsEventQueueBuffer.cpp
      XWindowsEventQueueBuffer.h
      XWindowsKeyState.cpp
      XWindowsKeyState.h
      XWindowsScreenSaver.cpp
      XWindowsScreenSaver.h
      XWindowsUtil.cpp
      XWindowsUtil.h
      ${CMAKE_CURRENT_BINARY_DIR}/XWindowsConfig.h
    )
  endif()

  if(WAYLAND_CLIENT_FOUND)
    set(WLR_PROTOCOL_DIR ${CMAKE_CURRENT_SOURCE_DIR}/protocol)
    set(WLR_GENERATED)
    foreach(proto virtual-keyboard-unstable-v1 wlr-virtual-pointer-unstable-v1)
      set(proto_header ${CMAKE_CURRENT_BINARY_DIR}/${proto}-client-protocol.h)
      set(proto_code ${CMAKE_CURRENT_BINARY_DIR}/${proto}-client-protocol.c)
      add_custom_command(
        OUTPUT ${proto_header} ${proto_code}
        COMMAND ${WAYLAND_SCANNER} client-header ${WLR_PROTOCOL_DIR}/${proto}.xml ${proto_header}
        COMMAND ${WAYLAND_SCANNER} private-code ${WLR_PROTOCOL_DIR}/${proto}.xml ${proto_code}
        DEPENDS ${WLR_PROTOCOL_DIR}/${proto}.xml
        COMMENT "Generating ${proto} protocol code"
      )
      list(APPEND WLR_GENERATED ${proto_header} ${proto_code})
    endforeach()

    list(APPEND PLATFORM_SOURCES
      WlrVirtualInput.cpp
      WlrVirtualInput.h
      WlrKeyState.cpp
      WlrKeyState.h
      WlrComputer.cpp
      WlrComputer.h
      ${WLR_GENERATED}
    )
  endif()

  if(LIBEI_FOUND)
    list(APPEND PLATFORM_SOURCES
      EiComputer.cpp
      EiComputer.h
      EiEventQueueBuffer.cpp
      EiEventQueueBuffer.h
      EiKeyState.cpp
      EiKeyState.h
    )
    # The Portal sources also require EI.
    if(LIBPORTAL_FOUND)
      list(APPEND PLATFORM_SOURCES
        PortalInputCapture.cpp
        PortalInputCapture.h
        PortalRemoteDesktop.cpp
        PortalRemoteDesktop.h
      )
      if(HAVE_LP_CLIPBOARD)
        list(APPEND PLATFORM_SOURCES
          PortalClipboard.cpp
          PortalClipboard.h
        )
      endif()
      if(HAVE_LP_SHORTCUTS)
        list(APPEND PLATFORM_SOURCES
          PortalGlobalShortcuts.cpp
          PortalGlobalShortcuts.h
        )
      endif()
    endif()
  endif()
endif()

# wayland.h is included to check for wayland support
add_library(platform STATIC ${PLATFORM_SOURCES})

target_link_libraries(platform PUBLIC client ${libs})

if(UNIX AND NOT APPLE)
  target_link_libraries(platform PRIVATE net app)

  if(${LIBXKBCOMMON_VERSION} VERSION_GREATER_EQUAL "1.10")
    target_compile_definitions(platform PRIVATE HAVE_XKB_KEYMAP_MOD_GET_MASK=1)
  endif()

  target_include_directories(platform
    PUBLIC
      ${LIBXKBCOMMON_INCLUDE_DIRS}
      ${LIBXKBREGISTRY_INCLUDE_DIRS}
    )

  if(WAYLAND_CLIENT_FOUND)
    target_compile_definitions(platform PUBLIC WINAPI_WLR)
    target_include_directories(platform PRIVATE ${CMAKE_CURRENT_BINARY_DIR} ${WAYLAND_CLIENT_INCLUDE_DIRS})
    target_link_libraries(platform PRIVATE ${WAYLAND_CLIENT_LINK_LIBRARIES})
  endif()

  if(LIBEI_FOUND)
    target_compile_definitions(platform PUBLIC WINAPI_LIBEI)
    target_include_directories(platform PUBLIC ${LIBEI_INCLUDE_DIRS})
    target_link_libraries(platform PRIVATE ${LIBEI_LINK_LIBRARIES})
  endif()

  if(LIBPORTAL_FOUND)
    target_compile_definitions(platform PUBLIC WINAPI_LIBPORTAL)
    if (HAVE_IC_RESTORE)
      target_compile_definitions(platform PUBLIC HAVE_LIBPORTAL_INPUTCAPTURE_RESTORE)
    endif()
    if (HAVE_LP_CLIPBOARD)
      target_compile_definitions(platform PUBLIC HAVE_LIBPORTAL_CLIPBOARD)
    endif()
    if (HAVE_LP_SHORTCUTS)
      target_compile_definitions(platform PUBLIC HAVE_LIBPORTAL_SHORTCUTS)
    endif()
    target_include_directories(platform PUBLIC ${LIBPORTAL_INCLUDE_DIRS})
    target_link_libraries(platform PRIVATE ${LIBPORTAL_LINK_LIBRARIES})
  endif()

  target_link_libraries(platform
    PUBLIC
      Qt6::DBus
      ${LIBXKBREGISTRY_LINK_LIBRARIES}
    PRIVATE
      Qt6::Gui
      ${LIBXKBCOMMON_LINK_LIBRARIES}
    )
endif()
