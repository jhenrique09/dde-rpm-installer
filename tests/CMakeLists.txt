# SPDX-FileCopyrightText: 2026 The dde-rpm-installer contributors
#
# SPDX-License-Identifier: CC0-1.0

# Command-line programs for the tests that need a whole system.
foreach(tool rpm-dump backend-cli)
    add_executable(${tool} tools/${tool}.cpp)
    target_link_libraries(${tool} PRIVATE rpm-installer)
endforeach()
