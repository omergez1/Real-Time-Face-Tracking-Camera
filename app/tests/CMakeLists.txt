# Unit tests (D-028). GoogleTest is downloaded once into the build folder.
include(FetchContent)
FetchContent_Declare(
    googletest
    URL https://github.com/google/googletest/archive/refs/tags/v1.15.2.tar.gz
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(googletest)

add_executable(unit_tests test_servo_mapping.cpp test_pwm_channel.cpp test_config.cpp
               test_target_selector.cpp test_controller.cpp test_latest_value.cpp test_angle_history.cpp
               test_state_machine.cpp)
target_link_libraries(unit_tests PRIVATE servo_mapping pwm_channel config target_selector controller thread_slots state_machine
                      GTest::gtest_main)

# Register every TEST() with ctest, so "ctest" runs and reports them one by one.
include(GoogleTest)
gtest_discover_tests(unit_tests)
