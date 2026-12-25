qt_standard_project_setup()
qt_add_executable(LabLink WIN32 main.cpp mock/MockCall.h
    ui/call/VoiceCallWindow.cpp ui/call/VoiceCallWindow.ui
    contacts/ContactRepository.cpp
    ui/history/HistoryPage.cpp
    ui/settings/DevicePage.cpp media/DeviceManager.cpp
    ui/main/MainWindow.cpp ui/main/MainWindow.ui
    ui/video/VideoWindow.cpp ui/video/VideoWindow.ui
    ../resources/resources.qrc)
set_target_properties(LabLink PROPERTIES AUTOUIC ON AUTORCC ON)
target_include_directories(LabLink PRIVATE .)
find_package(Qt6 6.5 REQUIRED COMPONENTS Network Sql)
add_subdirectory(database)
target_link_libraries(LabLink PRIVATE LabLinkDatabase)
target_sources(LabLink PRIVATE ui/login/LoginWindow.cpp)
target_include_directories(LabLink PRIVATE core)
target_compile_definitions(LabLink PRIVATE LABLINK_INTEGRATED)
target_link_libraries(LabLink PRIVATE Qt6::Widgets Qt6::Network pjsua2)
target_compile_features(LabLink PRIVATE cxx_std_17)
if(MSVC)
    target_compile_options(LabLink PRIVATE /utf-8)
endif()
add_test(NAME lablink_mock COMMAND LabLink -platform offscreen --test)
set_tests_properties(lablink_mock PROPERTIES TIMEOUT 30)
target_sources(LabLink PRIVATE ../tests/MockChecks.cpp)
if(PJMEDIA_WITH_VIDEO)
    add_executable(VideoLoopback ../tests/VideoLoopback.cpp media/DeviceManager.cpp)
    target_include_directories(VideoLoopback PRIVATE . core)
    target_link_libraries(VideoLoopback PRIVATE Qt6::Widgets pjsua2 LabLinkDatabase)
    target_compile_features(VideoLoopback PRIVATE cxx_std_17)
    add_test(NAME lablink_video_loopback COMMAND VideoLoopback -platform offscreen)
    set_tests_properties(lablink_video_loopback PROPERTIES TIMEOUT 45)
endif()
