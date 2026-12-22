cmake_minimum_required(VERSION 3.28)
project(Computer-Network-Experiment-Project LANGUAGES C CXX)

add_subdirectory(third_party/pjproject)

# LabLink SIP core test
add_executable(SipCoreTest
    tests/SipCoreTest.cpp
)

target_compile_features(SipCoreTest PRIVATE cxx_std_17)

target_link_libraries(SipCoreTest PRIVATE pjsua2)

if(MSVC)
    target_compile_options(SipCoreTest PRIVATE /utf-8)
endif()
add_executable(SipAccountTest tests/SipAccountTest.cpp src/core/SipAccount.h)
target_include_directories(SipAccountTest PRIVATE src/core)
target_compile_features(SipAccountTest PRIVATE cxx_std_17)
target_link_libraries(SipAccountTest PRIVATE pjsua2)
if(MSVC)
    target_compile_options(SipAccountTest PRIVATE /utf-8)
endif()
