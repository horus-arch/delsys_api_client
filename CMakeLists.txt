cmake_minimum_required(VERSION 3.16)
project(delsys_api_client VERSION 0.0.1 LANGUAGES CXX)

# Options:
#   WITH_EXAMPLES       ON   the program delsys_api_monitor
#   WITH_TESTS          OFF  the unit tests for ctest, and the programs feature_test and
#                            performance_test, which need a Trigno base (gtest)
#   ENABLE_SANITIZER    ""   address or thread
#   BUILD_SHARED_LIBS   OFF  a shared library instead of a static one
#
# The bridge, the small .NET program in the folder bridge, is not built here: tools/build_bridge.sh
# does it, once, with the library that Delsys gives you.

option(WITH_EXAMPLES "Build delsys_api_monitor" ON)
option(WITH_TESTS "Build the tests" OFF)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)  # a ROS component is a shared library
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE RelWithDebInfo)
endif()

include(GNUInstallDirs)
include(CMakePackageConfigHelpers)
include(cmake/compiler_options.cmake)
include(cmake/sanitizers.cmake)

find_package(Threads REQUIRED)
find_path(ASIO_INCLUDE_DIR asio.hpp REQUIRED)  # only headers: the package libasio-dev

# --- the library ---

# The orientation filters, copied without a change: compiled without our warnings and checks.
add_library(delsys_api_client_filters OBJECT
    third_party/imu_tools/complementary_filter.cpp
    third_party/vqf/vqf.cpp
)
target_include_directories(delsys_api_client_filters PRIVATE third_party/imu_tools)
target_enable_sanitizer(delsys_api_client_filters)

add_library(delsys_api_client
    src/client/client.cpp
    src/client/critical.cpp
    src/client/types.cpp
    src/connection/base.cpp
    src/connection/bridge.cpp
    src/connection/bridge_process.cpp
    src/connection/frames.cpp
    src/connection/messages.cpp
    src/filters/complementary_filter.cpp
    src/filters/orientation_filter.cpp
    src/filters/vqf_filter.cpp
    src/sensors/inertial_sensor.cpp
    src/sensors/sensor.cpp
    src/timing/base_clock.cpp
    src/timing/rate_meter.cpp
    src/timing/sample_clock.cpp
    $<TARGET_OBJECTS:delsys_api_client_filters>
)
add_library(delsys_api_client::delsys_api_client ALIAS delsys_api_client)
target_include_directories(delsys_api_client
    PUBLIC
        $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>
        $<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>
    PRIVATE
        src
)
target_include_directories(delsys_api_client SYSTEM PRIVATE
    ${ASIO_INCLUDE_DIR}
    third_party/imu_tools
    third_party/vqf
)
target_compile_definitions(delsys_api_client PRIVATE ASIO_STANDALONE ASIO_NO_DEPRECATED)
target_compile_features(delsys_api_client PUBLIC cxx_std_17)
target_link_libraries(delsys_api_client PRIVATE Threads::Threads)
target_apply_compiler_options(delsys_api_client)
target_enable_sanitizer(delsys_api_client)

# --- the example ---

if(WITH_EXAMPLES)
    add_executable(delsys_api_monitor examples/delsys_api_monitor.cpp)
    target_link_libraries(delsys_api_monitor PRIVATE delsys_api_client Threads::Threads)
    target_apply_compiler_options(delsys_api_monitor)
    target_enable_sanitizer(delsys_api_monitor)
    install(TARGETS delsys_api_monitor RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
endif()

# --- the tests ---

if(WITH_TESTS)
    enable_testing()
    find_package(GTest REQUIRED)
    include(GoogleTest)
    add_executable(unit_test
        tests/unit/base_clock_test.cpp
        tests/unit/client_test.cpp
        tests/unit/frames_test.cpp
        tests/unit/messages_test.cpp
        tests/unit/rate_meter_test.cpp
        tests/unit/sample_clock_test.cpp
        tests/unit/sensor_test.cpp
        tests/unit/settings_test.cpp
    )
    # The unit tests start this program in place of the bridge.
    add_executable(small_bridge tests/unit/small_bridge.cpp)
    set_target_properties(small_bridge PROPERTIES
        OUTPUT_NAME delsys_api_bridge
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/small_bridge
    )
    foreach(test unit_test small_bridge)
        target_include_directories(${test} PRIVATE src)
        target_compile_definitions(${test} PRIVATE
            SMALL_BRIDGE_FOLDER="$<TARGET_FILE_DIR:small_bridge>"
        )
    endforeach()
    target_link_libraries(small_bridge PRIVATE delsys_api_client)
    target_link_libraries(unit_test PRIVATE delsys_api_client GTest::gtest_main Threads::Threads)
    add_dependencies(unit_test small_bridge)
    gtest_discover_tests(unit_test)

    # With hardware. ctest does not know these two: a person starts them.
    add_executable(feature_test tests/hardware/feature_test.cpp)
    add_executable(performance_test tests/hardware/performance_test.cpp)
    target_link_libraries(feature_test PRIVATE delsys_api_client GTest::gtest Threads::Threads)
    target_link_libraries(performance_test PRIVATE delsys_api_client GTest::gtest Threads::Threads)

    foreach(test unit_test small_bridge feature_test performance_test)
        target_apply_compiler_options(${test})
        target_enable_sanitizer(${test})
    endforeach()
endif()

# --- install: other packages use find_package(delsys_api_client) ---

install(TARGETS delsys_api_client EXPORT delsys_api_clientTargets
    ARCHIVE DESTINATION ${CMAKE_INSTALL_LIBDIR}
    LIBRARY DESTINATION ${CMAKE_INSTALL_LIBDIR}
)
install(DIRECTORY include/delsys_api_client DESTINATION ${CMAKE_INSTALL_INCLUDEDIR})
install(EXPORT delsys_api_clientTargets
    NAMESPACE delsys_api_client::
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/delsys_api_client
)
configure_package_config_file(
    cmake/delsys_api_clientConfig.cmake.in delsys_api_clientConfig.cmake
    INSTALL_DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/delsys_api_client
)
write_basic_package_version_file(delsys_api_clientConfigVersion.cmake COMPATIBILITY SameMajorVersion)
install(
    FILES
        ${CMAKE_CURRENT_BINARY_DIR}/delsys_api_clientConfig.cmake
        ${CMAKE_CURRENT_BINARY_DIR}/delsys_api_clientConfigVersion.cmake
    DESTINATION ${CMAKE_INSTALL_LIBDIR}/cmake/delsys_api_client
)
install(FILES package.xml DESTINATION ${CMAKE_INSTALL_DATADIR}/delsys_api_client)
