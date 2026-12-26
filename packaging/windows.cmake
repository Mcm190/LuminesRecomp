# SPDX-FileCopyrightText: Copyright 2026 LuminesRecomp contributors
# SPDX-License-Identifier: GPL-2.0-or-later
# Windows x86-64 from Linux, with llvm-mingw (packaging/deps.sh) and its static libraries.
set(CMAKE_SYSTEM_NAME Windows)
set(CMAKE_SYSTEM_PROCESSOR x86_64)
get_filename_component(LM_DEPS "${CMAKE_CURRENT_LIST_DIR}/../out/deps" ABSOLUTE)
set(CMAKE_C_COMPILER "${LM_DEPS}/llvm-mingw/bin/x86_64-w64-mingw32-clang")
set(CMAKE_CXX_COMPILER "${LM_DEPS}/llvm-mingw/bin/x86_64-w64-mingw32-clang++")
set(CMAKE_RC_COMPILER "${LM_DEPS}/llvm-mingw/bin/x86_64-w64-mingw32-windres")
set(CMAKE_FIND_ROOT_PATH "${LM_DEPS}/windows")
set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
set(CMAKE_EXE_LINKER_FLAGS_INIT "-static")
