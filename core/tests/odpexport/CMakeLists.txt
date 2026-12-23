#
# SPDX-FileCopyrightText: 2026 by Gilles Caulier, <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

APPLY_COMMON_POLICIES()

set(ODPEXPORT_PLUGIN_DIR ${CMAKE_SOURCE_DIR}/core/dplugins/generic/tools/odpexport)

include_directories(${ODPEXPORT_PLUGIN_DIR}
                    $<TARGET_PROPERTY:Qt6::Test,INTERFACE_INCLUDE_DIRECTORIES>
)

ecm_add_tests(${CMAKE_CURRENT_SOURCE_DIR}/odpexport_utest.cpp

              NAME_PREFIX

              "digikam-"

              LINK_LIBRARIES

              odpexportbackend
              digikamcore

              ${COMMON_TEST_LINK}
)
