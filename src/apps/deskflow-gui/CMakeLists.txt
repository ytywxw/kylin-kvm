# SPDX-FileCopyrightText: (C) 2024 - 2025 Chris Rizzitello <sithlord48@gmail.com>
# SPDX-FileCopyrightText: (C) 2024 Symless Ltd
# SPDX-License-Identifier: MIT

# Linux only: Windows / macOS packaging support was removed from this fork.
set(target kylin-kvm)

set(CMAKE_INCLUDE_CURRENT_DIR ON)

add_executable(${target}
  ../res/deskflow.qrc
  deskflow-gui.cpp
)

target_link_libraries(
  ${target}
  gui
  common
  Qt6::Core
  Qt6::Widgets
  Qt6::Network)

install(
  TARGETS ${target}
  RUNTIME_DEPENDENCY_SET guiDeps
  RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR}
)

generate_app_man(${target} "${CMAKE_PROJECT_DESCRIPTION} \\(GUI\\)")
