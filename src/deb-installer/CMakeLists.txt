# SPDX-FileCopyrightText: 2022 - 2023 UnionTech Software Technology Co., Ltd.
# SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
#
# SPDX-License-Identifier: CC0-1.0

set(APP_RES_DIR ${PROJECT_SOURCE_DIR}/assets)
configure_file(${APP_RES_DIR}/environments.h.in environments.h @ONLY)

# Everything but main(), so that the tests can use it.
file(GLOB_RECURSE APP_SRCS CONFIGURE_DEPENDS *.h *.cpp)
list(REMOVE_ITEM APP_SRCS ${CMAKE_CURRENT_SOURCE_DIR}/main.cpp)
add_library(rpm-installer STATIC ${APP_SRCS})
target_include_directories(rpm-installer PUBLIC ${CMAKE_CURRENT_SOURCE_DIR} ${CMAKE_CURRENT_BINARY_DIR})
target_link_libraries(rpm-installer PUBLIC
    Qt6::Core
    Qt6::Concurrent
    Qt6::DBus
    Qt6::Gui
    Qt6::Widgets
    Dtk6::Core
    Dtk6::Gui
    Dtk6::Widget
    PkgConfig::RPM
)

add_executable(${PROJECT_NAME} main.cpp ${APP_RES_DIR}/resources.qrc)
target_link_libraries(${PROJECT_NAME} PRIVATE rpm-installer)

file(GLOB TS_FILES CONFIGURE_DEPENDS ${PROJECT_SOURCE_DIR}/translations/*.ts)
qt_add_lrelease(TS_FILES ${TS_FILES} QM_FILES_OUTPUT_VARIABLE QM_FILES)

install(TARGETS ${PROJECT_NAME} RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
install(FILES ${QM_FILES} DESTINATION ${CMAKE_INSTALL_DATADIR}/${PROJECT_NAME}/translations)
install(FILES ${APP_RES_DIR}/${PROJECT_NAME}.desktop DESTINATION ${CMAKE_INSTALL_DATADIR}/applications)
install(FILES ${APP_RES_DIR}/icons/deepin/builtin/light/icons/${PROJECT_NAME}.svg
        DESTINATION ${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps)
