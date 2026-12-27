# Face tracker application.
# On the PC:  cmake -B build && cmake --build build && ctest --test-dir build
# For the Pi: cross-compiled with Buildroot's toolchain file (tests are not built there).
cmake_minimum_required(VERSION 3.16)
project(facetracker LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)          # D-027/D-028: C++17 on the PC and on the Pi
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)       # plain -std=c++17, not GNU extensions

add_compile_options(-Wall -Wextra -Wpedantic)

# Pure logic, no hardware: used by the Pi program and by the unit tests.
add_library(servo_mapping STATIC src/servo_mapping.cpp)
target_include_directories(servo_mapping PUBLIC src)

# sysfs PWM access. Talks to files only, so it can be tested on the PC against a fake folder.
add_library(pwm_channel STATIC src/pwm_channel.cpp)
target_include_directories(pwm_channel PUBLIC src)

# Settings from /etc/facetracker.conf (D-033). Text only, tested on the PC.
add_library(config STATIC src/config.cpp)
target_link_libraries(config PUBLIC servo_mapping)

# Stage 2 tool: move one servo by pulse (calibration) or by angle (through the config). Runs on the Pi.
add_executable(servo_test src/servo_test.cpp)
target_link_libraries(servo_test PRIVATE pwm_channel config)

# include(CTest) adds the BUILD_TESTING option (ON by default).
# Buildroot passes -DBUILD_TESTING=OFF, so the Pi build skips the tests.
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
