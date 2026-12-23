#
# SPDX-FileCopyrightText: 2010-2026 by Gilles Caulier, <caulier dot gilles at gmail dot com>
#
# SPDX-License-Identifier: BSD-3-Clause
#

APPLY_COMMON_POLICIES()

include(ECMAddTests)

include_directories(${CMAKE_SOURCE_DIR}/core/dplugins/generic/webservices/vkontakte/backend)

add_definitions(-DAUTOTESTS_DATA_DIR="${CMAKE_CURRENT_SOURCE_DIR}/data")
add_definitions(-DAUTOTESTS_API_TOKEN_PATH="${CMAKE_CURRENT_SOURCE_DIR}/api-token.txt")

add_library(testhelper STATIC vktestbase.cpp)

target_link_libraries(testhelper Qt6::Core
                                 Qt6::Test
)

function(add_vk_test name)

    ecm_add_test(${CMAKE_CURRENT_SOURCE_DIR}/${name}.cpp
                 LINK_LIBRARIES testhelper
                                digikamcore
                                vkontaktebackend
                                ${COMMON_TEST_LINK}
    )

endfunction()

# The unit-tests below require a valid VKontakte access token in api-token.txt
# and a network connection. They are disabled by default.

#add_vk_test(vk_userinfo_utest)
#add_vk_test(vk_albums_utest)
#add_vk_test(vk_photos_utest)
#add_vk_test(vk_frequentrequests_utest)
