add_executable(home_server main.cpp devices.cpp rpcserver.cpp)
target_link_libraries(home_server PRIVATE Qt${QT_VERSION_MAJOR}::Core Qt${QT_VERSION_MAJOR}::Network)
target_compile_features(home_server PRIVATE cxx_std_17)
install(TARGETS home_server RUNTIME DESTINATION bin)
