# SPDX-FileCopyrightText: 2022 - 2026 UnionTech Software Technology Co., Ltd.
# SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
#
# SPDX-License-Identifier: CC0-1.0

cmake_minimum_required(VERSION 3.25)
project(dde-rpm-installer VERSION 0.1.0 LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()
add_compile_options(-Wall -Wextra)
add_compile_definitions(QT_MESSAGELOGCONTEXT)

include(GNUInstallDirs)
include(CTest)

find_package(PkgConfig REQUIRED)
find_package(Qt6 REQUIRED COMPONENTS Core Concurrent DBus Gui Widgets LinguistTools)
find_package(Dtk6 REQUIRED COMPONENTS Core Gui Widget)
pkg_check_modules(RPM REQUIRED IMPORTED_TARGET rpm>=4.18)

add_subdirectory(src/deb-installer)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
