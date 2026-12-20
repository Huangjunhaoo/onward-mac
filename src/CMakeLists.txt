cmake_minimum_required(VERSION 3.22)
project(OnwardMac LANGUAGES C CXX)

# Preserve the original -S src interface while compiling the released sources.
option(ONWARD_BUILD_AU "Build the Onward Audio Unit" OFF)
if(ONWARD_BUILD_AU)
    set(onward_format AU)
else()
    set(onward_format Standalone)
endif()
add_subdirectory("${CMAKE_CURRENT_SOURCE_DIR}/../Source/${onward_format}" "${CMAKE_CURRENT_BINARY_DIR}/current")
add_custom_target(Onward_${onward_format} DEPENDS Study_${onward_format})
