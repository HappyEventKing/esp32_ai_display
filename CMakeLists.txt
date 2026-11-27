cmake_minimum_required(VERSION 3.16)
# Match the version convention used by the other workspace products.
execute_process(COMMAND git describe --tags --match "v[0-9]*" --long --dirty --always
                WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                OUTPUT_VARIABLE GIT_VERSION OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
if(GIT_VERSION MATCHES "^v[0-9].*-0-g[0-9a-f]+(-dirty)?$")
    string(REGEX REPLACE "-0-g[0-9a-f]+" "" PROJECT_VER "${GIT_VERSION}")
elseif(GIT_VERSION MATCHES "^v[0-9]")
    set(PROJECT_VER "${GIT_VERSION}")
else()
    execute_process(COMMAND git rev-list --count HEAD WORKING_DIRECTORY ${CMAKE_CURRENT_SOURCE_DIR}
                    OUTPUT_VARIABLE GIT_COUNT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
    if(NOT GIT_COUNT)
        set(GIT_COUNT 0)
    endif()
    set(PROJECT_VER "v0.0.0-${GIT_COUNT}-g${GIT_VERSION}")
endif()
include($ENV{IDF_PATH}/tools/cmake/project.cmake)
project(esp32_ai_display)
