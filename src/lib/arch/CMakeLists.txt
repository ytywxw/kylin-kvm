# SPDX-FileCopyrightText: (C) 2024 - 2025 Chris Rizzitello <sithlord48@gmail.com>
# SPDX-FileCopyrightText: (C) 2012 - 2024 Symless Ltd
# SPDX-FileCopyrightText: (C) 2009 - 2012 Nick Bolton
# SPDX-License-Identifier: MIT

# Platform Specific Code（仅 Linux：Windows 后端已移除）
set(PLATFORM_CODE
  unix/ArchLogUnix.cpp
  unix/ArchLogUnix.h
  unix/ArchMultithreadPosix.cpp
  unix/ArchMultithreadPosix.h
  unix/ArchNetworkBSD.cpp
  unix/ArchNetworkBSD.h
  unix/XArchUnix.cpp
  unix/XArchUnix.h
)

add_library(arch STATIC ${PLATFORM_CODE}
  Arch.cpp
  Arch.h
  ArchException.h
  IArchDaemon.h
  IArchLog.h
  IArchMultithread.h
  IArchNetwork.h
)

target_link_libraries (arch PUBLIC common)
