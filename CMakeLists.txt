cmake_minimum_required(VERSION 3.28)
project(Computer-Network-Experiment-Project LANGUAGES C CXX)

option(BUILD_LABLINK_CLIENT "Build LabLink desktop client" OFF)
if(BUILD_LABLINK_CLIENT)
    # Mock calls do not link PJSIP. Keep its targets available on demand.
    add_subdirectory(third_party/pjproject EXCLUDE_FROM_ALL)
else()
    add_subdirectory(third_party/pjproject)
endif()

if(BUILD_LABLINK_CLIENT)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
    enable_testing()
    add_subdirectory(src)
endif()
