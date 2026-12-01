# Copyright 2026 Dolphin Emulator Project
# Copyright 2026 PalindromicBreadLoaf (palindromicbreadloaf@tuta.com)
# SPDX-License-Identifier: GPL-2.0-or-later

# Writes the package.json and icon for hpak

foreach(_var VERSION VULKAN DEKO3D_DEBUG ICON OUTPUT_DIR)
  if(NOT DEFINED ${_var})
    message(FATAL_ERROR "HpakPackage.cmake: ${_var} is not set")
  endif()
endforeach()

if(NOT VERSION MATCHES "^[0-9]+(\\.[0-9]+)?(\\.[0-9]+)?(\\.[0-9]+)?$")
  message(FATAL_ERROR "HpakPackage.cmake: hpak only supports versions of 1-4 numbers, not ${VERSION}")
endif()

if(DEKO3D_DEBUG)
  set(_dependencies "\"drako3d-debug\": \"x.x.x\"")
else()
  set(_dependencies "\"drako3d\": \"x.x.x\"")
endif()
if(VULKAN)
  string(APPEND _dependencies ", \"ouncevk\": \"x.x.x\"")
endif()

string(TIMESTAMP _date "%d/%m/%Y %H:%M" UTC)

file(MAKE_DIRECTORY "${OUTPUT_DIR}")
file(WRITE "${OUTPUT_DIR}/package.json" "{
    \"title\": \"Nezumiiruka\",
    \"author\": \"PalindromicBreadLoaf and the Dolphin Emulator Project\",
    \"version\": \"${VERSION}\",
    \"description\": \"An unofficial Switch 1/2 port of the Dolphin emulator.\",
    \"details\": \"Play your official GameCube and Wii dumps right on your Nintendo Switch family of systems. No games are included.\",
    \"license\": \"GPL-2.0-or-later with some GPL-3.0-or-later\",
    \"changelog\": \"${VERSION}: https://github.com/PalindromicBreadLoaf/nezumiiruka/releases/tag/v${VERSION}\",
    \"date\": \"${_date}\",
    \"dependencies\": { ${_dependencies} },
    \"requiredDeletion\": [],
    \"userDeletion\": [\"sdmc:/switch/nezumiiruka/\"]
}
")
file(COPY_FILE "${ICON}" "${OUTPUT_DIR}/icon.jpg" ONLY_IF_DIFFERENT)
