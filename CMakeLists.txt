cmake_minimum_required(VERSION 3.28)
project(Computer-Network-Experiment-Project LANGUAGES C CXX)

# Qt main client
option(BUILD_LABLINK_CLIENT "Build LabLink desktop client" OFF)

if(BUILD_LABLINK_CLIENT)
    add_subdirectory(third_party/pjproject EXCLUDE_FROM_ALL)
else()
    add_subdirectory(third_party/pjproject)
endif()

if(BUILD_LABLINK_CLIENT)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets)
    enable_testing()
    add_subdirectory(src)
endif()

# LabLink SIP core test
add_executable(SipCoreTest
    tests/SipCoreTest.cpp
)

target_compile_features(SipCoreTest PRIVATE cxx_std_17)
target_link_libraries(SipCoreTest PRIVATE pjsua2)

if(MSVC)
    target_compile_options(SipCoreTest PRIVATE /utf-8)
endif()

# LabLink SIP account test
add_executable(SipAccountTest tests/SipAccountTest.cpp src/core/SipAccount.h)
target_include_directories(SipAccountTest PRIVATE src/core)
target_compile_features(SipAccountTest PRIVATE cxx_std_17)
target_link_libraries(SipAccountTest PRIVATE pjsua2)

if(MSVC)
    target_compile_options(SipAccountTest PRIVATE /utf-8)
endif()

# Standalone Qt SIP login
option(BUILD_LABLINK_LOGIN "Build standalone Qt SIP login" OFF)

if(BUILD_LABLINK_LOGIN)
    find_package(Qt6 6.5 REQUIRED COMPONENTS Widgets Network)
    add_executable(LabLinkLogin WIN32 src/ui/login/LoginWindow.cpp src/core/SipEngine.h)
    target_include_directories(LabLinkLogin PRIVATE src/core)
    target_compile_features(LabLinkLogin PRIVATE cxx_std_17)
    target_link_libraries(LabLinkLogin PRIVATE pjsua2 Qt6::Widgets Qt6::Network)

    if(MSVC)
        target_compile_options(LabLinkLogin PRIVATE /utf-8)
    endif()
endif()

# Standalone SIP MESSAGE check
if(WIN32)
    add_executable(SipMessageTest tests/SipMessageTest.cpp)
    target_include_directories(SipMessageTest PRIVATE src/core)
    target_link_libraries(SipMessageTest PRIVATE pjsua2)
    target_compile_features(SipMessageTest PRIVATE cxx_std_17)
    if(MSVC)
        target_compile_options(SipMessageTest PRIVATE /utf-8)
    endif()
    if(BUILD_LABLINK_CLIENT)
        add_test(NAME lablink_message COMMAND SipMessageTest --loopback)
        set_tests_properties(lablink_message PROPERTIES TIMEOUT 15)
    endif()
endif()
