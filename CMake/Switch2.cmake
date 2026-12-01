# Copyright 2026 Dolphin Emulator Project
# Copyright 2026 PalindromicBreadLoaf (palindromicbreadloaf@tuta.com)
# SPDX-License-Identifier: GPL-2.0-or-later

# Toolchain for Switch 2 builds against libounce.

if(NOT DEFINED ENV{DEVKITPRO} AND NOT DEVKITPRO)
  message(FATAL_ERROR "Set DEVKITPRO in the environment before configuring.")
endif()

set(OUNCE_SHARED ON CACHE BOOL "Link programs dynamically, against libounce.so" FORCE)

include($ENV{DEVKITPRO}/libounce/cmake/Switch2.cmake)

set(NEZUMIIRUKA_OUNCE TRUE)
set(NX_PORTLIBS_SWITCH2 ${OUNCE_PORTLIBS})
