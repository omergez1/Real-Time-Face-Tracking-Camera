# Face tracker application.
# On the PC:  cmake -B build && cmake --build build && ctest --test-dir build
# For the Pi: cross-compiled with Buildroot's toolchain file (tests are not built there).
cmake_minimum_required(VERSION 3.16)
project(facetracker LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)          # D-027/D-028: C++17 on the PC and on the Pi
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)       # plain -std=c++17, not GNU extensions

add_compile_options(-Wall -Wextra -Wpedantic)

# Standard install folders (D-056): CMAKE_INSTALL_BINDIR = bin, CMAKE_INSTALL_DATADIR = share.
# Buildroot installs with prefix /usr into the image, so they become /usr/bin and /usr/share.
include(GNUInstallDirs)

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

# Which face to follow (FR-05, D-041). Plain Face structs only, tested on the PC.
add_library(target_selector STATIC src/target_selector.cpp)
target_include_directories(target_selector PUBLIC src)

# Control math: dead zone, P-gain, rate limit (D-042). Plain numbers only, tested on the PC.
add_library(controller STATIC src/controller.cpp)
target_include_directories(controller PUBLIC src)

# State machine: Search / Detect / Track / Lost (D-052). Pure logic, tested on the PC.
add_library(state_machine STATIC src/state_machine.cpp)
target_link_libraries(state_machine PUBLIC controller target_selector servo_mapping)

# Thread hand-off slots (D-046): header-only (templates), so an INTERFACE library: it only
# passes on the include folder and the pthread link flag to whoever uses it.
find_package(Threads REQUIRED)
add_library(thread_slots INTERFACE)
target_include_directories(thread_slots INTERFACE src)
target_link_libraries(thread_slots INTERFACE Threads::Threads)

# The Control thread's 20 ms loop (D-047): SCHED_FIFO, clock_nanosleep, PWM writes.
# Needs root and real PWM, so it is tested on the Pi (control_test), not with unit tests.
add_library(control_loop STATIC src/control_loop.cpp)
target_link_libraries(control_loop PUBLIC controller servo_mapping pwm_channel thread_slots)

# Stage 4 tool: run only the control loop; measure its period (FR-12), fake target steps.
add_executable(control_test src/control_test.cpp)
target_link_libraries(control_test PRIVATE control_loop config)

# Service tools without OpenCV (D-056): calibration and the FR-12 measurement on the device.
install(TARGETS servo_test control_test RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})

# Camera capture with raw V4L2 (D-022, D-036). No OpenCV; compiles on the PC too,
# but it needs a real camera, so it is tested on the Pi with capture_test.
add_library(v4l2_capture STATIC src/v4l2_capture.cpp)
target_include_directories(v4l2_capture PUBLIC src)

# OpenCV is only in the Pi build (Buildroot's staging folder), not on the PC.
# Programs that need it are built only when CMake finds it.
find_package(OpenCV QUIET COMPONENTS core imgproc imgcodecs dnn objdetect)
if(OpenCV_FOUND)
    # Stage 3 tool: measure fps, lost frames, timestamps; save one frame as JPEG.
    add_executable(capture_test src/capture_test.cpp)
    target_link_libraries(capture_test PRIVATE v4l2_capture ${OpenCV_LIBS})

    # YuNet face detection (D-038). Returns plain Face structs (face.hpp, no OpenCV).
    add_library(face_detector STATIC src/face_detector.cpp)
    target_include_directories(face_detector PUBLIC src)
    target_link_libraries(face_detector PUBLIC ${OpenCV_LIBS})

    # Stage 3 tool: live detection; detection time, processed fps, detected.jpg.
    add_executable(detect_test src/detect_test.cpp)
    target_link_libraries(detect_test PRIVATE face_detector v4l2_capture ${OpenCV_LIBS})

    # The product program (D-048): Capture, Vision and Control threads; settings from
    # /etc/facetracker.conf; events and timing through syslog.
    add_library(vision STATIC src/vision.cpp src/event_log.cpp)
    target_link_libraries(vision PUBLIC face_detector state_machine controller control_loop
                          thread_slots ${OpenCV_LIBS})
    add_executable(facetracker src/main.cpp)
    target_link_libraries(facetracker PRIVATE vision control_loop v4l2_capture config)

    # The product and the OpenCV tools (D-056). The model goes where main.cpp looks for it
    # (kDefaultModelPath: /usr/share/facetracker/face_detection_yunet_2023mar.onnx).
    install(TARGETS facetracker detect_test capture_test RUNTIME DESTINATION ${CMAKE_INSTALL_BINDIR})
    install(FILES models/face_detection_yunet_2023mar.onnx
            DESTINATION ${CMAKE_INSTALL_DATADIR}/facetracker)
else()
    message(STATUS "OpenCV not found: skipping the OpenCV programs (they are built for the Pi)")
endif()

# include(CTest) adds the BUILD_TESTING option (ON by default).
# Buildroot passes -DBUILD_TESTING=OFF, so the Pi build skips the tests.
include(CTest)
if(BUILD_TESTING)
    add_subdirectory(tests)
endif()
