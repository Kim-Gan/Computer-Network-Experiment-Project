add_library(LabLinkDatabase STATIC DatabaseManager.cpp)
target_include_directories(LabLinkDatabase PUBLIC ..)
target_link_libraries(LabLinkDatabase PUBLIC Qt6::Sql)
target_compile_features(LabLinkDatabase PUBLIC cxx_std_17)

add_executable(DatabaseTest ../../tests/DatabaseTest.cpp)
target_link_libraries(DatabaseTest PRIVATE LabLinkDatabase)
add_test(NAME lablink_database COMMAND DatabaseTest)
