add_executable(home_sensor home_sensor.cpp)
set_target_properties(home_sensor PROPERTIES AUTOMOC OFF)
target_compile_features(home_sensor PRIVATE cxx_std_17)
if(MSVC)
    target_compile_definitions(home_sensor PRIVATE _CRT_SECURE_NO_WARNINGS)
endif()
install(TARGETS home_sensor RUNTIME DESTINATION bin)

if(BUILD_TESTING AND NOT CMAKE_CROSSCOMPILING)
    add_test(NAME board_sensor_fixture
        COMMAND "${Python3_EXECUTABLE}"
                "${CMAKE_CURRENT_SOURCE_DIR}/tests/sensor_fixture.py"
                "$<TARGET_FILE:home_sensor>")
endif()
