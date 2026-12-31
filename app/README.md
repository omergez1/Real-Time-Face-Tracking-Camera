# app/: the face tracker program

C++17, built with CMake. The product program is `facetracker`. The four `*_test` programs are the
service and measurement tools we used in every stage. The pure logic is unit-tested on the PC with
GoogleTest (88 tests).

## Build

**Unit tests on the PC.** There's no OpenCV on the PC, so only the hardware-free parts and their
tests are built:
```sh
cmake -S app -B app/build && cmake --build app/build -j4 && ctest --test-dir app/build
```
GoogleTest is downloaded by CMake (`FetchContent`, see `tests/CMakeLists.txt`).

**For the Pi, during development** (with Buildroot's toolchain and its OpenCV; the image must have
been built once):
```sh
cmake -S app -B app/build-pi -DBUILD_TESTING=OFF \
      -DCMAKE_TOOLCHAIN_FILE=rpi-buildroot-2026.08/output/host/share/buildroot/toolchainfile.cmake
cmake --build app/build-pi -j4
scp app/build-pi/facetracker root@<pi-ip>:/usr/bin/
```

**In the product image**, Buildroot builds it as the package `face-tracker`
(`br2-external/package/face-tracker/`). After a code change, run `make face-tracker-rebuild`, then `make`.
`cmake --install` puts the programs in `/usr/bin` and the model in `/usr/share/facetracker/`.

## Source files (`src/`)

| File | Role | Decisions |
|---|---|---|
| `main.cpp` | Init (config, `mlockall`, model, camera, PWM), starts the 3 threads, waits with `sigwait` for SIGINT/SIGTERM/SIGHUP or an internal fault (SIGUSR1), clean shutdown. Exit 0 = stopped, 1 = fault. | D-048 |
| `v4l2_capture.*` | Raw V4L2 camera: `ioctl`, 4 `mmap` buffers, newest frame only, `poll` with timeout, kernel timestamps (CLOCK_MONOTONIC) | D-035, D-036 |
| `face_detector.*`, `face.hpp` | YuNet (`cv::FaceDetectorYN`) at 320×240; returns plain `Face` structs | D-038…D-040 |
| `vision.*` | Vision thread: YUYV → BGR → YuNet → state machine → command; logs events and one CSV line per frame | D-047, D-052 |
| `state_machine.*` | Search / Detect / Track / Lost, search positions from the limits and the field of view | D-052, D-053 |
| `target_selector.*` | Which face to follow: keep the current target, else the largest | D-041, D-051, D-054 |
| `controller.*` | Control math: offset, dead zone, Kp, latency compensation, rate limit | D-042, D-049, D-050 |
| `angle_history.hpp` | Ring buffer of commanded angles (where the camera pointed when a frame was taken) | D-050 |
| `control_loop.*` | Control thread: `SCHED_FIFO` 80, `clock_nanosleep` (absolute), every 20 ms, never calls syslog | D-047 |
| `control_command.hpp` | The messages between Vision and Control (Track / GoTo, status back) | D-052 |
| `latest_value.hpp`, `pi_mutex.hpp` | Thread hand-off slot "newest value only" (mutex with priority inheritance + condition variable) | D-046 |
| `captured_frame.hpp` | A frame copied out of the driver's buffer | D-046 |
| `servo_mapping.*` | Angle ↔ pulse width with the calibration, clamped to the limits | D-027, D-032, D-034 |
| `pwm_channel.*` | sysfs PWM (RAII: disables the channel in its destructor), fd kept open | D-029 |
| `config.*` | `/etc/facetracker.conf` parser with strict errors (line number + reason) | D-033, D-040 |
| `event_log.*` | `logEvent()`: syslog (local0) + stderr | D-012 |

## Tools (installed in `/usr/bin` on the device)

Stop the tracker first (`/etc/init.d/S90facetracker stop`), because only one program can drive the servos.

| Tool | Usage | What for |
|---|---|---|
| `servo_test pan\|tilt` | type a pulse (`1400`) or an angle (`a 30`), `q` to quit | calibrating an axis (D-032) |
| `control_test [s] [hold\|steps]` | e.g. `control_test 600 hold` with `stress-ng --cpu 4` | FR-12: control-loop period and jitter |
| `detect_test [width] [frames] [threshold] [model]` | e.g. `detect_test 320 250 0.8 /usr/share/facetracker/face_detection_yunet_2023mar.onnx` | live detection rate, time, distance (NFR-01) |
| `capture_test [device] [frames]` | `capture_test /dev/video0 300` | camera fps, lost frames, timestamp clock |

## Settings: `/etc/facetracker.conf`

`key = value` lines: the servo calibration (`pan.*`, `tilt.*`: pulse at 0° and at +45°, angle limits)
and the detector (`detector.input_width`, `detector.score_threshold`). The file in the image comes from
`br2-external/board/rootfs-overlay/etc/facetracker.conf`. The control parameters (Kp 0.04 °/px,
dead zone ±10 %, rate limit 2°/tick) are compiled in for now. Moving them into this file is planned.

## Unit tests (`tests/`)

Servo mapping, config parser, PWM channel (against a fake sysfs folder), controller, target
selection, state machine, angle history, thread slots. They need no hardware.

## Model

`models/face_detection_yunet_2023mar.onnx`: YuNet from the OpenCV model zoo (~230 KB, MIT license).
