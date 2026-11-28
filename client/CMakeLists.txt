add_library(home_panel_widgets STATIC panel.cpp panel.h)
target_link_libraries(home_panel_widgets PUBLIC
    Qt${QT_VERSION_MAJOR}::Widgets Qt${QT_VERSION_MAJOR}::Network)
target_include_directories(home_panel_widgets PUBLIC "${CMAKE_CURRENT_SOURCE_DIR}")
if(MSVC)
    target_compile_options(home_panel_widgets PUBLIC /utf-8)
endif()

add_executable(home_panel main.cpp)
target_link_libraries(home_panel PRIVATE home_panel_widgets)
install(TARGETS home_panel RUNTIME DESTINATION bin)

if(BUILD_TESTING)
    add_executable(home_panel_test panel_test.cpp)
    target_link_libraries(home_panel_test PRIVATE home_panel_widgets)
    add_test(NAME panel_rpc_roundtrip COMMAND home_panel_test)
    add_test(NAME panel_real_service COMMAND home_panel_test "$<TARGET_FILE:home_server>")
    set_tests_properties(panel_rpc_roundtrip panel_real_service PROPERTIES
        ENVIRONMENT "QT_QPA_PLATFORM=offscreen" TIMEOUT 20)
endif()
