# SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
#
# SPDX-License-Identifier: CC0-1.0

# Command-line programs for the tests that need a whole system.
foreach(tool rpm-dump backend-cli)
    add_executable(${tool} tools/${tool}.cpp)
    target_link_libraries(${tool} PRIVATE rpm-installer)
endforeach()

find_package(Qt6 REQUIRED COMPONENTS Test)
add_executable(test_rpm unit/test_rpm.cpp)
target_link_libraries(test_rpm PRIVATE rpm-installer Qt6::Test)

set(FIXTURES ${CMAKE_CURRENT_BINARY_DIR}/fixtures)
add_test(NAME make-fixtures COMMAND ${CMAKE_CURRENT_SOURCE_DIR}/make-fixtures.sh ${FIXTURES})
set_tests_properties(make-fixtures PROPERTIES FIXTURES_SETUP packages)
add_test(NAME rpm COMMAND test_rpm)
set_tests_properties(rpm PROPERTIES FIXTURES_REQUIRED packages ENVIRONMENT RPM_FIXTURES=${FIXTURES})
