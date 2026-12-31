# Decision log — Real-Time Face Tracking Camera

One entry per real design decision, written when it is made.
D-001 … D-015 were made before/at the PDR and recorded in the first session.

---

## D-001: YuNet is the only face detector; Haar cascade is a fallback
Date: 2026-12-21 · Stage: PDR
Context: We need face detection on the Pi 5 CPU (no accelerator, C-04) at ≥ 10 frames/s (FR-10).
Options: (a) Haar cascade (`cv::CascadeClassifier`)  (b) YuNet CNN (`cv::FaceDetectorYN`)  (c) a larger DNN detector / external framework
Decision: (b) YuNet; (a) only if YuNet cannot meet FR-10, and only after discussing it.
Why: YuNet is a small CNN (~230 KB model) that runs fast on a CPU. It handles head angle and lighting better than Haar, and it's built into OpenCV, so we need no extra framework.
Consequences: OpenCV needs the dnn and objdetect modules; the ONNX model goes into the rootfs.

## D-002: USB UVC webcam instead of the Raspberry Pi Camera Module 3
Date: 2026-12-21 · Stage: PDR
Context: The camera sits on a moving pan/tilt bracket and must work with standard kernel drivers (C-02).
Options: (a) Camera Module 3 (CSI ribbon, libcamera)  (b) USB UVC webcam (`uvcvideo`, V4L2)
Decision: (b)
Why: A round USB cable bends with the movement more easily than a flat CSI ribbon. UVC uses the standard `uvcvideo` driver and a plain V4L2 `/dev/video0`, without the libcamera stack.
Consequences: The frames are probably MJPEG, which costs some CPU to decode. Frame timing goes through USB. `uvcvideo` must be loaded at boot because there is no mdev/udev.

## D-003: MG90S metal-gear servos instead of SG90
Date: 2026-12-21 · Stage: PDR
Context: The servos carry the camera and make many small corrections during tracking.
Options: (a) SG90 (plastic gears)  (b) MG90S (metal gears)
Decision: (b)
Why: Metal gears survive constant movement and a stall at the limits better. Same size, pulse format and bracket fit as the SG90, with slightly more torque.
Consequences: A slightly higher current draw (part of the reason for D-004).
(D-030 replaced this for a few hours on 2026-12-27 and was reverted: D-003 stands.)

## D-004: Separate 5 V 3 A servo supply with a 470 µF bulk capacitor
Date: 2026-12-21 · Stage: PDR
Context: Servo current spikes (~1 A) can make the supply voltage dip. A dip on the Pi's own supply could reset the Pi (C-08).
Options: (a) power the servos from the Pi's 5 V pin  (b) a separate supply  (c) a separate supply plus a bulk capacitor
Decision: (c). Ground is shared with the Pi; servo 5 V is not connected to the Pi.
Why: This keeps servo noise off the Pi. The capacitor supplies current during a spike until the supply reacts (~100 µs): C = I·Δt/ΔV ≈ 1 A·100 µs / 0.25 V ≈ 400 µF → 470 µF. A shared ground gives the PWM signal its reference.
Consequences: More wiring. The capacitor's polarity and voltage rating (10 V > 5 V) must be correct.

## D-005: Hardware PWM through sysfs, no custom kernel driver
Date: 2026-12-21 · Stage: PDR
Context: The servos need a stable 50 Hz pulse of 0.5–2.5 ms. No custom kernel drivers are allowed (C-02).
Options: (a) software PWM from a user-space thread  (b) hardware PWM through `/sys/class/pwm` (enabled by a device-tree overlay)  (c) an external PWM board (e.g. PCA9685 over I2C)
Decision: (b). Pins GPIO12 (pan) and GPIO13 (tilt) are preferred; other PWM-capable pins are acceptable if the Pi 5 overlay check favours them.
Why: The hardware generates the pulses, so scheduling jitter doesn't reach the servos. It uses an existing kernel interface and plain file I/O, and needs no extra parts.
Consequences: The overlay line and `pwmchipN` number must be verified on the Pi 5 (RP1) in Stage 1.

## D-006: Three threads with a newest-frame-only handoff
Date: 2026-12-21 · Stage: PDR
Context: Face detection is slow and its time varies; servo control must run at a fixed rate.
Options: (a) a single loop (capture → detect → move)  (b) 3 threads (Capture, Vision, Control) with queues  (c) 3 threads where each handoff slot holds only the newest data
Decision: (c)
Why: Separating slow vision from the fixed-rate control loop keeps the 20 ms loop steady. Keeping only the newest frame means Vision never works on stale frames and latency can't build up in a queue.
Consequences: Frames are dropped when Vision is slower than the camera (intended). The shared slots need a mutex or safe atomics.

## D-007: PID runs only on new face offsets; the 50 Hz loop interpolates between them
Date: 2026-12-21 · Stage: PDR
Context: Detections arrive at ~10–15/s, but the servos take a new pulse every 20 ms.
Options: (a) run the PID every 20 ms on the last known offset  (b) run the PID only when a new offset arrives, and rate-limit movement toward the target every 20 ms
Decision: (b)
Why: With (a), the same old error would be corrected several times, causing overshoot. With (b), each measurement is used once, and the motion between measurements is smooth, which means less motion blur and better detection.
Consequences: Control needs a "new data" sequence number to detect fresh offsets.

## D-008: Tune P first; add I or D only if tests need them
Date: 2026-12-21 · Stage: PDR
Context: The control law is θ_cmd += Kp·e (image-based visual servoing).
Options: (a) full PID from the start  (b) P-only first, add I/D only if measured behaviour requires it
Decision: (b), starting with Kp ≈ 0.03–0.05 °/px (the full-correction value would be ≈ 0.094 °/px).
Why: Adding Δθ to the commanded angle already acts as an integrator, so P alone gives zero steady-state error for a still face. D amplifies bounding-box noise. A low gain keeps phase margin despite the capture→detect→move delay.
Consequences: Tracking a fast-moving face may lag; we accept that unless tests show it's a problem.

## D-009: ±10 % dead zone around the image centre
Date: 2026-12-21 · Stage: PDR
Context: Bounding-box noise would otherwise make the servos hunt around the centre.
Options: (a) no dead zone  (b) ±10 % dead zone  (c) a filter on the offset
Decision: (b)
Why: It's simple and stops jitter; a face within 10 % of the centre is "centred enough" for this product.
Consequences: There's a small permanent offset within the dead zone, which is acceptable.

## D-010: 8-position snake search with ~0.2 s settle
Date: 2026-12-21 · Stage: PDR
Context: The camera must find a face anywhere in its range; a full sweep must take ≤ 10 s (NFR-02).
Options: (a) a continuous sweep while detecting  (b) discrete positions: move, settle, detect
Decision: (b): 4 pan × 2 tilt positions in snake order, wrapping around, with ~0.2 s settle before analysing (FR-03).
Why: Frames taken while moving are blurred. Snake order minimises travel between positions. 8 × ~1 s fits NFR-02.
Consequences: A face that appears between positions is found on a later visit.

## D-011: Keep the current target, otherwise take the largest face
Date: 2026-12-21 · Stage: PDR
Context: YuNet can return several faces (FR-05).
Options: (a) always take the largest  (b) keep the face closest to the previous target, else the largest  (c) identity recognition (SFace)
Decision: (b)
Why: (a) would jump between people of similar size. (c) adds a second model and CPU cost. Geometric continuity is enough to "keep the same target".
Consequences: If two faces cross each other, the target may switch.

## D-012: Standard syslog + rsyslog + logrotate instead of a logger thread
Date: 2026-12-21 · Stage: PDR (lecturer's note)
Context: We must log states, errors and per-frame timing (FR-08, FR-09).
Options: (a) our own logger thread writing files  (b) libc `syslog()` → rsyslogd (local0 for states, local1 for timing CSV), rotated by logrotate from cron
Decision: (b)
Why: The lecturer required the standard Linux logging service. It's less code, and rotation/file handling are done by standard tools.
Consequences: rsyslog replaces BusyBox syslogd (only one daemon may own `/dev/log`). logrotate needs a cron entry kept in the rootfs overlay, because `/var/spool` is in tmpfs.

## D-013: The Control thread never calls syslog() in its loop
Date: 2026-12-21 · Stage: PDR
Context: `syslog()` sends to `/dev/log` and can block if rsyslogd is slow.
Options: (a) log from Control  (b) Control publishes timestamps, Vision logs them  (c) a lock-free ring buffer plus a reader thread
Decision: (b). Control calls syslog only on a fault.
Why: It keeps the 20 ms real-time loop free of blocking I/O with almost no extra code.
Consequences: Timing lines are written one frame late, which is acceptable.

## D-014: Timing requirements are judged by p99 (max also reported)
Date: 2026-12-21 · Stage: PDR
Context: Linux is soft real-time here; rare outliers happen.
Options: (a) max  (b) p99  (c) mean
Decision: (b), with max reported alongside.
Why: Max would fail on one rare outlier; mean hides bad tails. p99 shows typical worst behaviour honestly.
Consequences: Enough samples are needed (≥ 60 s tracking, 10 min jitter test).

## D-015: V-model verification
Date: 2026-12-21 · Stage: PDR
Context: Every requirement must be shown to be met.
Options: (a) only end-to-end testing  (b) V-model: unit tests (PC) ↔ detailed design, integration tests (hardware, every stage) ↔ architecture, system tests ↔ requirements
Decision: (b), using the methods Inspection, Demonstration and Test.
Why: Errors are found at the level where they are cheapest to fix, and every requirement has a matching test.
Consequences: Logic modules (PID, clamping, mapping, state machine, target selection) must not depend on hardware, so they can be unit-tested on the PC.

## D-016: Repository layout: our files beside the Buildroot tree, Buildroot not tracked
**Superseded by D-018** (2026-12-24): Buildroot is now in the repo.
Date: 2026-12-21 · Stage: 0
Context: The lecturer's Buildroot tree (`rpi-buildroot-2026.08/`) is in the project folder. We need a git repo for our own work.
Options: (a) a git repo in `final-project/` that ignores the Buildroot tree  (b) a separate `face-tracker/` repo next to Buildroot
Decision: (a): `docs/`, `app/`, `br2-external/` beside `rpi-buildroot-2026.08/`. `.gitignore` excludes the Buildroot tree.
Why: One folder for the whole project, and BR2_EXTERNAL is a short relative path (`../br2-external`). The repo holds only what is ours, so it stays small.
Consequences: Everything needed to rebuild the product must live in `br2-external/` (D-017), not inside the Buildroot tree.

## D-017: Buildroot is changed only through configuration; the product defconfig lives in br2-external
Date: 2026-12-21 · Stage: 0
Context: C-01 allows only package and kernel configuration changes. The final product must be reproducible from our files (§2a).
Options: (a) edit files inside the Buildroot tree  (b) change only the config (menuconfig, kernel config) and save the result into br2-external
Decision: (b). The product defconfig starts from the current `.config`. After every config change, run
`make savedefconfig BR2_DEFCONFIG=<path>/br2-external/configs/<name>_defconfig` so git tracks it. Our kernel changes go into our own config fragment in br2-external (details decided at the first kernel change).
Why: It respects the course rules, and anyone can rebuild the product from the defconfig plus br2-external.
Consequences: `BR2_DEFCONFIG` must always be given explicitly: the current `.config` still points to an old path (`/home/student/projects/buildroot/.../trn_raspberrypi5_defconfig`). Open item: the Pi runs kernel `6.12.61-v8-16k`, but the current config uses a 4 KB page-size fragment. We need to check whether the SD image was built from this `.config`.

## D-018: The repository contains the Buildroot tree (vendored), committed in two steps
Date: 2026-12-24 · Stage: 0
Context: The lecturer wants a "product" repo: someone with a Pi 5 clones it, runs `make` and gets the SD image with our app. The tree is the lecturer's modified Buildroot 2026.08 (e.g. `trn_raspberrypi5_defconfig`, `logtel-overlay`), not plain upstream. Redistribution is allowed (Buildroot is GPL-2.0; checked by Omer).
Options: (a) commit the tree into our repo  (b) a git submodule (needs a second repo; users must clone with `--recursive`)  (c) a script that downloads upstream Buildroot (loses the lecturer's changes)
Decision: (a). `output/` (5.6 GB), `dl/` and `.config*` are not committed; Buildroot's own `.gitignore` already excludes them. The folder name `rpi-buildroot-2026.08/` stays: renaming it would invalidate the absolute paths in `output/` and force a full rebuild. The tree was compared with the course archive `rpi-buildroot-2026.08.tar.gz` and committed in two steps: (1) the lecturer's original, unmodified; (2) Omer's i2c-exercise changes (dropbear + gesftpserver, `dtparam=i2c_arm=on`, `i2c.conf`).
Why: It's the simplest way to make "clone + make" work, and it keeps the lecturer's exact changes. The two commits make the origin of every line checkable in the history.
Consequences: The repo is ~70 MB, and VS Code's git panel warns while 10k+ files are uncommitted (harmless). C-01 still applies: Buildroot files are in our repo, but we change only configuration, and our own work lives in `br2-external/`.

## D-019: Git workflow: feature branches, Pull Requests, commits as Omer
Date: 2026-12-24 · Stage: 0
Context: We want to work as in industry, and the repo is public on GitHub (`omergez1/Real-Time-Face-Tracking-Camera`).
Options: (a) commit directly on `main`  (b) a branch per step, merged locally with `git merge --no-ff`  (c) a branch per step, pushed, then a Pull Request on GitHub merged with "Create a merge commit"
Decision: (c). Branches are named by topic (e.g. `setup/include-buildroot`, `stage1/br2-external`). Commits are made with Omer's identity, without a Claude co-author line. Omer runs the git commands himself to learn git; Claude explains them and checks the result.
Why: `main` always holds finished, reviewed work. Each PR shows the lecturer one step with its diff and discussion. A merge commit keeps the individual commits and shows where each branch was merged.
Consequences: Every step ends with a push and a PR, which takes a little more time per step. The GitHub CLI (`gh`) isn't needed: PRs are opened on the website.
Update (2026-12-24, after Stage 1): one branch per step turned out too fine-grained (separate branches for a status update or a one-line fix). From Stage 2 on: **one branch per stage or feature** (e.g. `stage2/servos`) with many small commits, docs and decision-log updates included. **Push often** (after each working piece, at least at the end of each session): a push only copies the branch to GitHub, it doesn't touch `main`, and it's our backup against VM crashes. **One PR when the feature is done and tested on the hardware.** In practice Omer asks Claude to run most git commands; Claude explains them.

## D-020: Root filesystem image size 512 MB
Date: 2026-12-24 · Stage: 1
Context: The course image has a 120 MB ext4 rootfs. OpenCV (core, imgproc, imgcodecs, dnn, objdetect) plus its dependencies, rsyslog and the test tools need much more. genimage makes the SD-card rootfs partition exactly as large as `rootfs.ext4`.
Options: (a) 512 MB  (b) 1 GB or more  (c) keep it small and grow the partition on first boot (resize script)
Decision: (a), set as `BR2_TARGET_ROOTFS_EXT2_SIZE="512M"` (menuconfig: Filesystem images → ext2/3/4 root filesystem → exact size).
Why: Enough headroom for OpenCV, with room to spare. The image stays small to write (`dd` copies the whole 512 MB). A first-boot resize adds a script and risk for no real benefit.
Consequences: Most of the 32 GB card stays unused. If the build fails with "No space left on device" while creating the rootfs, we raise the size. We'll check the real usage after the first build (`du` on `output/target`).

## D-021: OpenCV 4 module set
Date: 2026-12-24 · Stage: 1
Context: OpenCV has ~30 modules (37 Buildroot options). Selecting all of them makes the image and the build much bigger.
Options: (a) only what the design needs  (b) a broad set "in case we need it later"
Decision: (a). Chosen: `opencv4`, `objdetect` (YuNet `cv::FaceDetectorYN`), `imgcodecs` + `jpeg support` (MJPEG decoding with `cv::imdecode`, debug snapshots). Forced on by Kconfig `select`: `dnn`, `imgproc`, `calib3d`, `features2d`, `flann`, `ml`, `protobuf`. Off: GUI toolkits, python, ffmpeg, gstreamer, tbb, other image formats, tests, extra data.
Why: Small image and shorter build. Every module has a reason. Adding a module later only rebuilds OpenCV.
Consequences: Buildroot quirk: the hidden symbol `BR2_PACKAGE_FREESWITCH_OPENCV4` (package/freeswitch/Config.in) has `default y` whenever OpenCV 4 is on, even though FreeSWITCH is off. It selects `highgui` and `objdetect`, and highgui selects `imgcodecs` and `videoio`. So:
(1) `highgui` and `videoio` are built although we don't use them. With GUI "none" and no V4L/ffmpeg/gstreamer backend they are small, which is acceptable. We can't switch them off without editing Buildroot (C-01).
(2) `savedefconfig` doesn't write `LIB_OBJDETECT`/`LIB_IMGCODECS`, because they're already implied. Our defconfig relies on this quirk for them. That's safe while we use this vendored Buildroot (D-018); if Buildroot is ever upgraded, check that objdetect is still enabled.

## D-022: Camera capture with raw V4L2, not cv::VideoCapture
Date: 2026-12-24 · Stage: 1 (decided before writing capture code, because it affects the OpenCV options)
Context: The Capture thread must deliver the newest frame plus an exact capture time. FR-11 (command ≤ 150 ms after capture) is measured from that time.
Options: (a) raw V4L2: `open`, `ioctl` (`VIDIOC_S_FMT`, `REQBUFS`, `QBUF`/`DQBUF`), `mmap` buffers  (b) `cv::VideoCapture` with the V4L2 backend
Decision: (a)
Why: We get the kernel's per-buffer timestamp and full control over buffer count and format, so latency is measured correctly. It also shows the Linux interfaces the course is about. (b) is ~10 lines but hides the buffers and timestamps.
Consequences: ~150–200 lines of capture code. MJPEG frames are decoded with `cv::imdecode` (imgcodecs + jpeg). OpenCV's `v4l support` stays off. We still need to check whether the V4L2 buffer timestamp is CLOCK_MONOTONIC (flag `V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC`).

## D-023: Our own rootfs overlay in br2-external, added after the lecturer's
Date: 2026-12-24 · Stage: 1
Context: The product needs its own files in the image (`camera.conf` for uvcvideo, cron/rsyslog/logrotate configs, later the init script). The lecturer's overlay `board/raspberrypi/logtel-overlay` already provides Wi-Fi/network files.
Options: (a) put our files into the lecturer's overlay  (b) our own overlay folder, listed after the lecturer's in `BR2_ROOTFS_OVERLAY`  (c) a post-build script that writes the files
Decision: (b): `BR2_ROOTFS_OVERLAY="board/raspberrypi5/logtel-overlay $(BR2_EXTERNAL_FACETRACKER_PATH)/board/rootfs-overlay"`.
Why: (a) edits Buildroot's files (against C-01) and mixes our files with the lecturer's. (c) hides plain files inside a script. With (b), our files are visible in br2-external, and the `$(BR2_EXTERNAL_..._PATH)` variable keeps the path machine-independent.
Consequences: Overlays are copied in list order, so if both have the same file, ours wins (it's copied last). First file: `etc/modules-load.d/camera.conf` (`uvcvideo`), which replaces the by-hand fix on the Pi.

## D-024: Logs stay in RAM (/var/log → /tmp tmpfs)
Date: 2026-12-24 · Stage: 1
Context: In this image `/var/log` is a symlink to `/tmp`, which is a tmpfs (RAM).
Options: (a) keep the logs in RAM  (b) write them to the SD card (e.g. `/var/log-persist/`)
Decision: (a)
Why: No SD-card wear, fast writes, and no corrupted files after a power cut. Rotation (D-012) caps the size, so RAM use stays small. It's the Buildroot default, so there's nothing to change.
Consequences: Logs are lost on reboot. For the verification tests, copy `timing.csv`/`tracker.log` off with `scp` before rebooting. Boot-time measurements (NFR-03) are read in the same boot.

## D-025: Override Buildroot's /etc/logrotate.conf in our overlay
Date: 2026-12-24 · Stage: 1
Context: Buildroot's `package/logrotate/logrotate.conf` rotates `/var/log/messages` and then runs `killall -HUP syslogd`. With rsyslog there's no `syslogd` process, so rsyslogd would keep writing into the renamed file and `messages` would grow until RAM runs out.
Options: (a) our own copy in the overlay, signalling `rsyslogd`  (b) leave it and fix only our own log files
Decision: (a). Same content as Buildroot's file, with `syslogd` → `rsyslogd`. Our files are rotated by `etc/logrotate.d/facetracker` (1M × 5, gzip, HUP rsyslogd).
Why: A long-running device must not fill its RAM with logs. An overlay file replaces the package's file without editing Buildroot (C-01).
Consequences: If Buildroot's logrotate.conf changes in a future version, our copy won't follow it. Cron: BusyBox crond reads `/etc/cron/crontabs` (`CONFIG_FEATURE_CROND_DIR="/etc/cron"`, on the rootfs), so only `etc/cron/crontabs/root` is needed. The `/etc/default/crond` planned in CLAUDE.md §3 is unnecessary.
Fix found on the board (2026-12-24): logrotate skipped every log with "parent directory has insecure permissions", because `/var/log` → `/tmp` is world-writable (mode 1777). Both files now contain `su root root` (rotate as root:root; safe because only rsyslogd/root writes these logs). Verified on the Pi with `logrotate -d`.

## D-026: Our own config.txt with the Pi 5 PWM overlay
Date: 2026-12-24 · Stage: 1
Context: Hardware PWM on GPIO12/13 (D-005) must be switched on by a device-tree overlay in the firmware's `config.txt`. The Pi 5's GPIOs come from the RP1 chip, so Pi 4 instructions may not apply.
Options (file): (a) edit the course file `board/raspberrypi/config_5.txt`  (b) our own `br2-external/board/config.txt`, selected with `BR2_PACKAGE_RPI_FIRMWARE_CONFIG_FILE`
Options (overlay): (a) `pwm-2chan` with pins 12/13  (b) `pwm-pio` (RP1's programmable I/O block; any pin)  (c) software PWM (`pwm-gpio`)
Decision: (b) for the file, a copy of the course file plus one line; (a) for the overlay: `dtoverlay=pwm-2chan,pin=12,func=4,pin2=13,func2=4`.
Why: The course file itself says "You should override this file using BR2_PACKAGE_RPI_FIRMWARE_CONFIG_FILE", and C-01 keeps us out of Buildroot's files. On the Pi 5, `pwm-2chan` has no Pi 5 replacement in `overlay_map.dts`. Its `&pwm` target resolves to `rp1_pwm0` (bcm2712-rpi.dtsi), and its `&gpio` target to `rp1_gpio`. RP1's pinctrl driver (`pinctrl-rp1.c`) maps legacy function 4 (alt0) on GPIO12/13 to `pwm0`. The kernel has `CONFIG_PWM_RP1=y`, and `pwm-2chan.dtbo` is already installed in the boot partition's `overlays/`. It's a real hardware PWM, so there's no timing jitter from software, unlike (c). (b) is meant for pins without hardware PWM.
Consequences: Expected on the Pi: `/sys/class/pwm/pwmchipN` for RP1 PWM0 (4 channels: GPIO12 = channel 0, GPIO13 = channel 1). The exact N must be checked on the board, not assumed. The i2c line from the course exercise is kept (harmless; not used).

## D-027: Servo angles are signed around the centre; calibration is in microseconds
Date: 2026-12-26 · Stage: 2
Context: The servo layer turns an angle into a PWM pulse width. We need one angle convention for the whole program (PID, search positions, limits) and a unit for the calibration values.
Options (angles): (a) signed, −90° … 0° … +90°, 0 = straight ahead  (b) the servo's native 0° … 180°, centre = 90°
Options (units): (a) calibration in whole microseconds (e.g. 500 … 2500)  (b) nanoseconds everywhere (sysfs's unit)
Decision: (a) and (a).
Why: With signed angles, "centre the servos" is 0°, and the sign of the PID's correction maps directly to the direction of movement. Microseconds are the datasheet's unit (0.5–2.5 ms, ~11.1 µs/°) and the unit we'll read during calibration, so the numbers stay readable. The conversion to nanoseconds happens in one place, the sysfs layer.
Consequences: Each axis is calibrated with the pulse that gives −90° and the pulse that gives +90°, measured per servo. A reversed servo is simply calibrated with the two pulses swapped. Safe angle limits (bracket, C-05) are stored separately and every command is clamped to them.

## D-028: Unit tests with GoogleTest, run on the PC
Date: 2026-12-26 · Stage: 2
Context: Logic modules (mapping, clamping, later PID, state machine, target selection) need unit tests (D-015). They should run fast, without hardware.
Options: (a) GoogleTest, fetched by CMake (`FetchContent`)  (b) doctest (single header in the repo)  (c) plain `assert()` in a `main()`
Decision: (a). Tests run natively on the PC (`ctest`). The cross-compiled Pi build doesn't build them.
Why: GoogleTest is the industry standard, with named test cases, clear failure messages, and the rest of the tests still running after a failure. Testing on the PC catches logic bugs (e.g. a clamping bug that would send a 3 ms pulse) before any pulse reaches a servo, and the change → test loop takes seconds.
Consequences: The first test build needs internet (CMake downloads GoogleTest once into the build folder). Nothing from GoogleTest goes into the Pi image.

## D-029: sysfs PWM layer: PwmChannel class (find chip by path, RAII, exceptions in setup only, testable root)
Date: 2026-12-26 · Stage: 2
Context: The servo pulses are produced by RP1 PWM0 (GPIO12 = channel 0, GPIO13 = channel 1), controlled through `/sys/class/pwm` (kernel doc: `Documentation/driver-api/pwm.rst`). The class must be safe, cheap in the 20 ms loop, and testable without the Pi.
Options and decisions:
- Finding the chip: (a) search `/sys/class/pwm/pwmchip*` for the one whose device path contains `98000.pwm`  (b) hard-code `pwmchip0` → **(a)**: the number may change; the device address doesn't.
- On exit: (a) the destructor writes `enable = 0` (servo goes limp)  (b) keep the last pulse → **(a)**, using RAII: the destructor always runs when the object goes away, so the cleanup can't be forgotten.
- Errors: (a) setup failures throw `std::runtime_error` (with the errno text); `setPulseUs()` returns `bool`  (b) return codes everywhere → **(a)**: a constructor can't return an error code; the per-tick call stays simple, and the Control thread decides what to do.
- Testability: (a) the sysfs root folder is a constructor parameter (default `/sys/class/pwm`)  (b) fixed path → **(a)**: unit tests run against a fake sysfs tree in a temporary folder.
Why: As above. Plus: `duty_cycle` is opened once and rewritten with `pwrite()` (no open/close per tick, CLAUDE.md §8). The µs → ns conversion happens only here (D-027). An already exported channel is reused (no EBUSY after a crash). The duty cycle is set to 0 before the period, because the kernel rejects duty > period.
Consequences: After the program ends the servos are unpowered and the tilt axis may sag. The tests can't check that `export` creates `pwmN/` (only the kernel does that); that is checked on the Pi. RP1's PWM clock is 50 MHz (`assigned-clock-rates` in rp1.dtsi), so pulse widths are rounded to 20 ns steps, far below the servo's ~5 µs deadband.

## D-030: SG90 servos instead of MG90S (REVERTED, D-003 stands)
Date: 2026-12-27 · Stage: 2
**Reverted the same day:** the MG90S does fit the bracket after all. Both MG90S servos were wired and tested (centre hold, 1000 µs = clockwise). The text below is kept as history.
Context: During assembly the MG90S servos didn't fit the pan/tilt bracket. The SG90 (plastic gears) fits; spares are available.
Options: (a) SG90 in the current bracket  (b) a different bracket for the MG90S (order and wait)
Decision: (a)
Why: Same wiring (brown = GND, red = +5 V, orange = signal), same 50 Hz signal and a similar pulse range, so no code or wiring changes. It keeps the schedule (C-03). The camera is light enough for the SG90's torque.
Consequences: Plastic gears strip more easily when driven against an end stop. Calibration therefore creeps towards each limit in small steps and stops before the servo buzzes, and every command is clamped to the calibrated limits (D-027). A bit less current than the MG90S, so D-004 stays as it is.

## D-031: Angle signs: +pan = turn right, +tilt = look up
Date: 2026-12-27 · Stage: 2
Context: D-027 gives signed angles but not which way is positive. The first servo test showed that on our pan servo a smaller pulse (1000 µs) turns it clockwise seen from above.
Options: (a) +pan = turn right (seen from behind the camera), +tilt = up  (b) + = the servo's natural direction (larger pulse = +)
Decision: (a)
Why: Image x grows to the right, so a face right of centre (positive dx) needs a positive pan correction: the pan PID needs no hidden minus sign. "Up" is the natural meaning of +tilt for a person.
Consequences: Our pan servo is "reversed": it is calibrated with pulse_at_plus90_us < pulse_at_minus90_us (handled by D-027, covered by the ReversedServoSwapsThePulses test). Image y grows downward, so the tilt PID needs one sign flip (Stage 4). Checked on the MG90S servos (2026-12-27): on both axes a smaller pulse gives a + angle (1000 µs: pan turns right / clockwise from above, tilt looks up), so both axes are calibrated with pulse_at_plus90_us < pulse_at_minus90_us.

## D-032: Servo calibration values (MG90S, as assembled)
Date: 2026-12-27 · Stage: 2
Context: The program commands angles; `pulseForAngle()` needs, per axis, the pulses at −90° and +90° (the two ends of a straight line, D-027) and the allowed angle range. Measured with `servo_test` on the assembled bracket.
Measurements: Pan: centred at 1500 µs, 500…2500 µs moves freely (no contact, cable OK). Tilt: level at 1200 µs (the horn sits a tooth or two off), 500 µs ≈ looking almost straight up, 1850 µs = lowest possible (1800 taken as the safe end).
Options (scale): (a) the datasheet scale, ~11.1 µs/° (1000 µs per 90°), from the measured 0° point  (b) measure the pulse at ±45° on each axis with a protractor/level app
Decision: (a), with these values (stored as 0°/+45° pulses since D-034: pan 1500/1000 µs, tilt 1200/700 µs):
- Pan: pulse_at_plus90 = 500 µs, pulse_at_minus90 = 2500 µs, limits −85° … +85° (2444 … 556 µs).
- Tilt: pulse_at_plus90 = 200 µs, pulse_at_minus90 = 2200 µs (0° = 1200 µs), limits −30° (down) … +45° (up) (1533 … 700 µs).
Why: The exact scale barely matters: tracking corrects using the face's position in the image (the loop closes on pixels), and search positions are far apart compared with the 60° field of view. What protects the hardware is the limits, and those were measured. Pan ±85° keeps the gears off the end stops. Tilt uses a useful subset: above +45° there's only ceiling, below −30° only the table. Tilt's 200 µs is never sent; it's where the line reaches +90°, and the angle clamp keeps every command inside the limits.
Consequences: Angles may be off by a few degrees from true degrees; acceptable for the reasons above. If a horn is refitted, the 0° point must be measured again. The values must be changeable without recompiling (customer wish): where they are stored is decided separately.

## D-033: Calibration in a config file, /etc/facetracker.conf, with strict error handling
Date: 2026-12-27 · Stage: 2
Context: The customer must be able to change the servo calibration (D-032) without recompiling or rebuilding the image.
Options (where): (a) a text file `/etc/facetracker.conf`, `key = value` lines, `#` comments, our own small parser  (b) command-line options in the init script  (c) Buildroot package options (rebuild needed)  (d) JSON + a library
Options (bad file): (a) strict: a broken line, unknown key or unsafe value stops the program (Fault)  (b) lenient: skip bad lines and carry on
Decision: file (a), strict (a). File missing → built-in defaults (= D-032) plus a LOG_WARNING.
Why: `/etc/<name>.conf` is how Linux services are usually configured; editing one text file and restarting is easy for a customer, and the parser is small and unit-tested on the PC. Later settings (PID gain, dead zone…) fit in the same file. Strict, because a typo in a limit could drive a servo into the bracket: it's better not to start than to move somewhere dangerous.
Consequences: The file lives in the rootfs overlay (`br2-external/board/rootfs-overlay/etc/facetracker.conf`), so every image ships with our values. Values are checked at startup (for example: min < max, and the pulses at the angle limits stay within 500…2500 µs).

## D-034: Calibrate with the pulses at 0° and +45° instead of the ±90° line ends (changes D-027)
Date: 2026-12-27 · Stage: 2
Context: D-027 described each axis by the pulses at −90° and +90°. Because the tilt horn sits a tooth or two off (level = 1200 µs), the tilt line reaches +90° at 200 µs: a number outside the servo's 500…2500 µs range that appeared in the config file and confused a reader (Omer, and a customer would be too), even though it is never sent.
Options: (a) keep the ±90° ends and explain them in a comment  (b) the pulses at 0° (straight ahead / level) and at +45° (right / up)  (c) the pulse at 0° plus a signed µs-per-degree
Decision: (b)
Why: Every number in the config file is a real, reachable pulse that can be measured with `servo_test` by looking at the camera. Same straight-line model and the same pulses as before (pan 2444…556 µs, tilt 1533…700 µs, tilt level 1200 µs), so the behaviour doesn't change. (c) is shorter but its minus sign for the direction is easy to get wrong.
Consequences: `ServoCalibration` has `pulse_at_zero_us` and `pulse_at_plus45_us`; `pulseForAngle` = zero + angle × (plus45 − zero) / 45. Config keys renamed (`*.pulse_at_zero_us`, `*.pulse_at_plus45_us`). The two pulses must differ (otherwise the line is flat).

## D-035: Camera pixel format YUYV, MJPEG as the fallback
Date: 2026-12-27 · Stage: 3
Context: At 640×480 the camera offers MJPG, H264 and YUYV, each at 30 or 25 fps (`v4l2-ctl --list-formats-ext`). YuNet needs a BGR image. H264 is out: it's a video stream that needs a full video decoder.
Options: (a) YUYV: raw, uncompressed (2 bytes per pixel, ~614 KB per frame)  (b) MJPEG: every frame is a JPEG (~30–60 KB)
Decision: (a), with the format as a parameter of the capture code so MJPEG can be measured if YUYV causes trouble.
Why: Only a cheap colour conversion (YUYV → BGR) per frame instead of a JPEG decode: less CPU and less latency, and the CPU is the tightest resource (C-04, YuNet also runs on it). Exact pixels, no compression artefacts.
Consequences: ~18 MB/s over USB 2.0 at 30 fps: within what USB 2.0 can carry, but a large share of it. If frames are dropped or the camera lowers the fps (e.g. in low light), switch to MJPEG and compare the measured CPU time and latency.

## D-036: V4L2 capture design: 4 buffers with "newest only", poll() with a timeout, no OpenCV in capture, check the timestamp clock
Date: 2026-12-27 · Stage: 3
Context: The capture class (raw V4L2, D-022) must give Vision the newest frame with a trustworthy capture time, and must never hang.
Options and decisions:
- Buffers: (a) 4 mmap'ed buffers; when several frames are ready, keep the newest and give the older ones straight back  (b) 2 buffers  (c) read() copies → **(a)**: the driver always has an empty buffer to fill while we hold one (no frames lost), and we never work on an old frame (CLAUDE.md §7). mmap: the frame reaches us without a copy.
- Waiting: (a) `poll()` with a 1 s timeout, device opened `O_NONBLOCK`  (b) blocking `VIDIOC_DQBUF`  (c) busy loop → **(a)**: sleeps without using CPU, and an unplugged or stuck camera gives a timeout (→ Fault) instead of hanging forever; shutdown can stop the thread.
- Colour conversion: (a) outside the capture class (`cv::cvtColor` in Vision)  (b) inside → **(a)**: the class stays plain V4L2 with one job and no OpenCV.
- Timestamps: (a) read the buffer flags and report the clock (`V4L2_BUF_FLAG_TIMESTAMP_MONOTONIC`, start/end of frame)  (b) assume → **(a)**, as CLAUDE.md §13 asks. If it's not monotonic, we'd stamp frames ourselves with `clock_gettime(CLOCK_MONOTONIC)` on arrival.
Why: as above.
Consequences: A `Frame` points into a driver buffer and is valid only until the next `grabNewest()`; the capture thread must copy it before handing it to Vision. The driver may change the format silently, so the class checks and refuses anything but exactly what was asked (640×480 YUYV). V4L2 can't be unit-tested on the PC; it's tested on the Pi with `capture_test`.

## D-037: Keep the camera's 50 Hz anti-flicker; accept 25 fps in YUYV for now
Date: 2026-12-27 · Stage: 3
Context: `capture_test` measured 25.0 fps in YUYV although the driver accepted 30 fps. Camera setting: `power_line_frequency = 1 (50 Hz)`. Test with `v4l2-ctl --stream-mmap` in the same light: YUYV 640×480 = 25 fps, MJPEG 640×480 = 30 fps. So the sensor and anti-flicker can do 30; the camera's firmware delivers YUYV at 640×480 at most at 25 fps.
Options: (a) keep anti-flicker on (50 Hz, Israel's mains)  (b) turn it off or set 60 Hz
Decision: (a)
Why: Without it, indoor lights (flickering at 100 Hz) can put dark bands across the image and the face, which hurts detection more than a few extra frames per second would help. And it isn't what limits YUYV anyway.
Consequences: YUYV stays at 25 fps (40 ms between frames). FR-10 asks for ≥ 10 processed frames/s, and YuNet will probably be slower than 25 fps anyway, so this is enough for now. If the latency in Stage 4 (FR-11) needs it, measure MJPEG at 30 fps (smaller transfer, but a JPEG decode per frame) against YUYV before switching (D-035 fallback).

## D-038: YuNet detector: model in git, plain Face struct, threshold 0.9, input size chosen by measurement
Date: 2026-12-28 · Stage: 3
Context: Face detection with OpenCV's `cv::FaceDetectorYN` (YuNet, D-001). Decisions about the model file, the result type, the confidence threshold and the image size YuNet works at.
Options and decisions:
- Model file `face_detection_yunet_2023mar.onnx` (opencv_zoo, MIT licence, 232589 bytes, SHA-256 8f2383e4dd3cfbb4553ea8718107fc0423210dc964f9f4280604804ed2552fa4): (a) in git under `app/models/`  (b) downloaded during the build → **(a)**: clone + make works without internet (CLAUDE.md §2a), and the file is small.
- Result type: (a) our own `Face {x, y, width, height, score}` in `face.hpp`, without OpenCV types  (b) pass YuNet's `cv::Mat` table (N rows × 15 columns) on → **(a)**: the modules that use faces (target selection FR-05, the PID offset) can then be unit-tested on the PC, which has no OpenCV; and `face.score` is readable where `at<float>(i, 14)` is not. The 5 landmarks (eyes, nose, mouth) are dropped: nothing in the design uses them.
- Score threshold: **0.9** (YuNet's usual default): fewer false faces; check real scores in the tests.
- Input size: (a) 640×480  (b) 320×240 (4× fewer pixels, faster, but faces at 2 m only ~25 px)  (c) a parameter of `detect_test`, measure both → **(c)**; the final choice is recorded after the measurement.
Why: as above.
Consequences: `FaceDetector` is built for the Pi only (it needs OpenCV). Non-maximum suppression 0.3 and top-k 5000 are OpenCV's defaults. On the Pi the model sits in `/root` for now; the Buildroot package will install it (Stage 6).

## D-039: Face score threshold 0.8 instead of 0.9 (changes D-038)
Date: 2026-12-28 · Stage: 3
Context: With 0.9, clear faces were missed: a tilted head, a face seen from below, a face in front of a bright ceiling. Test with the camera at face height, 640×480, threshold 0.5 (so every candidate is shown): real faces scored 0.89–0.94 (a tilted head 0.89); no box at all on anything that isn't a face (curtains, picture, door handle, chair). The threshold doesn't change the scores, it only decides which are kept: real faces score around 0.9, so a 0.9 threshold cut right through them.
Options: (a) keep 0.9  (b) 0.8  (c) 0.5
Decision: (b)
Why: Leaves a margin below the typical real-face scores, so slightly harder faces (tilted, from the side) are still found, while non-faces scored far lower (< 0.5). 0.5 would leave no margin against false faces in other rooms (posters, photos, patterns).
Consequences: Default in `FaceDetector` and `detect_test` is 0.8. Only one room tested so far: the threshold should become a setting in `/etc/facetracker.conf` (D-033) so it can be tuned on site; watch for false faces in later tests.

## D-040: Detector input size and threshold are settings in /etc/facetracker.conf; default 320×240
Date: 2026-12-28 · Stage: 3
Context: Measured on the Pi (threshold 0.8): YuNet at 640×480 takes 42 ms per frame (~23 frames/s processed, frames skipped); at 320×240 it takes 9.0 ms (p99 9.2 ms), keeps up with all 25 camera frames/s, and still found a face ~62 px wide in the full frame (~1.5–2 m away) with score 0.90. 640 finds smaller, more distant faces. The final choice depends on the whole system (CPU left for the other threads, distance in the real setting).
Options: (a) fix 320 in the code  (b) fix 640 in the code  (c) settings in the config file (D-033) with a default, final value chosen in the system test
Decision: (c), keys `detector.input_width` (default **320**) and `detector.score_threshold` (default **0.8**, D-039).
Why: Changing one line in the config file is enough to switch, without recompiling, both for us in Stage 7 and for a customer on site. 320 as the default: ~5× less CPU, every frame processed, ~34 ms from capture to a detected face (24 ms USB transfer + 9.4 ms).
Consequences: Strict checks (D-033): input_width 160…640 and a multiple of 4 (height = width × 3/4), threshold in (0, 1]. `detect_test` keeps its own arguments for comparisons; the real program reads the config. The measured distance test (0.5/1/2 m, NFR-01) must confirm 320 at 2 m; otherwise switch the default to 640. **Result (2026-12-28):** at 320×240 a face was found in 250/250 frames while walking back to the end of the room, down to a box 32–34 px wide (≈ 2.5 m, estimated from the pixel size: ~554 px focal length for 60° over 640 px, ~15 cm face), scores 0.88–0.91, even in front of a bright window. 320 stays the default. The tape-measured NFR-01 test (printed face photo) is part of Stage 7.

## D-041: Target selection: "same target" = nearest centre within 1.5 face widths; stay loyal when the target is missing
Date: 2026-12-28 · Stage: 4
Context: FR-05 / D-011: keep tracking the current target, else take the largest face. Open points: when is a face "the same target", and what happens when the target is missing in a frame while other faces are visible (we saw scores dip below the threshold for single frames).
Options (same target): (a) nearest centre, only if closer than 1.5 × the target's width  (b) nearest centre, no limit  (c) position + size (box overlap)
Options (target missing): (a) stay loyal: report "no target" (→ Lost, wait up to 2 s); only without a current target take the largest  (b) switch to the largest remaining face at once
Decision: (a) and (a).
Why: Between two frames (40 ms) a face moves only a little; another person is usually farther away. The limit scales with the face's size, so a near (large) face may move more pixels than a far one. (b) would jump to whoever is left as soon as the target leaves. Staying loyal avoids switching people because of a one-frame detection miss; it matches "keep tracking the same target" (FR-05) and uses the same 2 s as FR-07.
Consequences: Pure functions on `Face` (`selectTarget`, `findSameTarget`, `largestFace`), 8 unit tests on the PC. The state (current target, Lost timer) belongs to the state machine (Stage 4/5), not to these functions. The 1.5 is a constant to check in the hardware test: fast head movements near the camera may need more.

## D-042: Control math: hard dead zone per axis, Kp 0.04 deg/px, rate limit 2 deg per tick
Date: 2026-12-28 · Stage: 4
Context: D-007/D-008/D-009 fix the structure (P-only on new offsets, 50 Hz interpolation, ±10% dead zone). Open: how the dead zone behaves, the starting Kp, and the rate limit per 20 ms tick.
Options (dead zone): (a) "hard": 0 inside, Kp × the full offset outside  (b) "soft": Kp × only the part beyond the zone edge
Options (rate limit): 1 deg/tick (50 deg/s), 2 deg/tick (100 deg/s), 4 deg/tick (200 deg/s); the MG90S can do ~12 deg/tick
Decision: (a), checked per axis (±64 px in x, ±48 px in y at 640×480); Kp **0.04 deg/px**; **2 deg/tick**.
Why: The goal is a centred face (FR-06); (b) only pushes the face to the zone's edge. The jump at the edge (0 → ~2.5 deg) is smoothed by the rate limit. Per axis, so pan and tilt each decide on their own. Kp 0.04 corrects ~43% of the error per detection (the camera's scale is ~0.094 deg/px); a full correction would overshoot because of the capture → move delay. 2 deg/tick is smooth (less motion blur) and still follows a person walking at 1–2 m.
Consequences: Signs follow D-031: pan = +Kp·dx, tilt = −Kp·dy (image y grows downward). Pure functions `offsetFromCentre`, `correctionFor`, `stepToward` in `controller.hpp`, 11 unit tests on the PC. All three values are starting points: tuned in the hardware test (Stage 4 step 6), then moved into `/etc/facetracker.conf`.

## D-043: Buildroot changes are submitted as one patch made with git diff (BR2_EXTERNAL included)
Date: 2026-12-28 · Stage: submission
Context: The submission instructions ask for the Buildroot changes as a patch against the Buildroot package we received, without build output (`output/`, `dl/`), only build instructions (overlays, board, package, configs), and a readme naming the patch's base. Our changes live in `br2-external/` (D-017) plus the top-level `Makefile`; the vendored tree also has the course's i2c and dropbear exercise changes (commit 28365c88). The unmodified tarball is commit 23c32637.
Options: (a) `git diff 23c32637 HEAD -- rpi-buildroot-2026.08 br2-external Makefile`, applied with `patch -p1` next to the extracted tarball  (b) move our files into the Buildroot tree (`configs/`, `board/facetracker/`, `package/facetracker/`) and diff only that tree
Decision: (a). Confirmed with Omer that BR2_EXTERNAL inside the patch is fine; the exercise changes are included because they are in the image we run.
Why: Keeps the BR2_EXTERNAL design (D-017) and still gives a real patch against the course tarball. `output/` and `dl/` are git-ignored, so they can't end up in it.
Consequences: The patch is generated at the end (after the app package and the last rebuild). The README states: base = the course's `rpi-buildroot-2026.08.tar.gz`, extract, `patch -p1 < facetracker.patch`, `make`.

## D-044: Keep our own PwmChannel instead of c-periphery
Date: 2026-12-28 · Stage: submission
Context: The submission instructions recommend off-the-shelf tools, e.g. c-periphery for PWM (a recommendation, not a requirement).
Options: (a) keep `PwmChannel` (sysfs PWM, D-029)  (b) switch to c-periphery (Buildroot package)
Decision: (a)
Why: `PwmChannel` is done, unit-tested and tested on the hardware; it does the same thing c-periphery does (writes the sysfs PWM files), in ~100 lines with RAII cleanup. Switching costs time and adds a package without a gain.
Consequences: Be ready to explain the choice in the presentation.

## D-045: Start at boot with an /etc/init.d start script; monit only if time is left
Date: 2026-12-28 · Stage: submission
Context: The instructions ask for a start script in `/etc/init.d/` for programs that run at power-on, and recommend monit (process supervision and restart; such processes need no start script).
Options: (a) `S90facetracker` init script  (b) monit
Decision: (a) first; (b) at the end if there is time.
Why: The init script is simple, fits the existing BusyBox init (`rcS` runs `S??*`), and is what the instructions name first. monit would restart the program after a crash or a Fault exit, but it is another package to configure and explain.
Consequences: After a Fault exit the program stays stopped until reboot (visible in syslog).

## D-046: Thread hand-off slots: one template, condition variable, priority-inheritance mutex
Date: 2026-12-28 · Stage: 4
Context: Capture → Vision passes the newest frame, Vision → Control the newest face offset (D-006, D-007). Control runs with SCHED_FIFO; Vision with normal priority. Open: separate Capture thread or not, how to build the slots, how Vision waits, how Control reads without risking its deadline.
Options (Capture thread): (a) keep it (D-006), Capture copies each frame into the slot  (b) Vision calls `grabNewest()` itself
Options (slot code): (a) one template `LatestValue<T>`  (b) two hand-written classes
Options (Vision waits): (a) condition variable  (b) polling with sleep
Options (Control reads): (a) plain `std::mutex`  (b) pthread mutex with `PTHREAD_PRIO_INHERIT`  (c) `try_lock`, keep the old target when busy  (d) lock-free atomics
Decision: (a), (a), (a), (b).
Why: Capture: buffers go back to the kernel at once, so the newest frame stays fresh even when detection is slow; the copy is needed anyway (the mmap buffer is reused by the camera) and should be ~0.1 ms, small next to detection (9–42 ms); to be measured in step 4, revisit if it isn't small. Template: the same logic written and tested once. Condition variable: Vision sleeps without CPU and wakes at once. Priority inheritance (Omer's choice): it bounds Control's wait to the short critical section even when Vision is preempted while holding the lock; `try_lock` would keep the loop on time but leave the target's freshness unbounded in that case, and FR-11 is about freshness. Real-time means a bounded worst case.
Consequences: `PiMutex` wraps `pthread_mutex_*` (std::mutex has no protocol setting) in RAII style; `std::condition_variable_any` is used because the plain one only accepts std::mutex. The glibc toolchain supports PTHREAD_PRIO_INHERIT (checked in staging's pthread.h). Priority inheritance only matters once Control runs with SCHED_FIFO; its effect is shown in the stress-ng test. 9 unit tests with real threads (wake-up, timeout, close, 100 000 values without a torn or older read).

## D-047: The Control thread: one loop function, SCHED_FIFO 80, Fault without RT, skip missed ticks, status slot back to Vision
Date: 2026-12-29 · Stage: 4
Context: FR-12 (20 ms loop), D-007 (correct only on new offsets), D-013 (Control never calls syslog()). Kernel checked: `CONFIG_PREEMPT=y` (low-latency, not PREEMPT_RT), `CONFIG_HIGH_RES_TIMERS=y` (µs-precise `clock_nanosleep`), HZ 250.
Options and decisions:
- Code structure: (a) a pure `ControlCore` class (PC-tested) + thin thread shell  (b) **one loop function**, tested on the assembled Pi. → (b): the math is already PC-tested (`controller`, D-042); the loop itself is about timing and real movement, which only the Pi can show.
- SCHED_FIFO priority: 99 / **80** / 50. → 80: above every normal thread, below the kernel's critical threads at 99; a runaway loop at 99 could freeze the Pi.
- If SCHED_FIFO or mlockall fails: (a) **Fault and exit**  (b) warn and run without. → (a): FR-12 can't be promised without them; a silent fallback would hide it.
- `mlockall(MCL_CURRENT | MCL_FUTURE)` once at startup: no page fault can stall Control (costs ~100–200 MB locked of 4 GB).
- Woken more than a period late: (a) **skip the missed ticks**, count an overrun  (b) run them back to back. → (a): a burst of servo steps has no benefit.
- Timing data for the log: (a) **a status slot `LatestValue<ControlStatus>` back to Vision, which writes the syslog line**  (b) Control calls `syslog()` itself  (c) Control fills an array, printed at exit. → (a).
Why (a) for logging, and why Omer's two other ideas were not chosen:
- *"Control calls syslog() and the time is subtracted from its sleep":* the subtraction already happens (`TIMER_ABSTIME` sleeps until the mark, not for 20 ms). The problem is the worst case, not the average: `syslog()` blocks when rsyslogd's socket buffer is full (rsyslogd busy or restarted by logrotate), glibc's syslog has an internal lock without priority inheritance (the same priority inversion PiMutex solves), and it allocates memory. Unbounded → rejected.
- *"A separate low-priority logger thread":* for Control exactly as real-time as (a) (one bounded publish either way). But it adds a 4th thread and two input slots (capture/detection times from Vision, command times from Control), while Vision already has its part of each frame's line. Its only advantage: if rsyslogd blocks, Vision isn't held up (tracking would pause; Control still holds the servos on time). And the lecturer's PDR note was explicitly "no logger thread".
Consequences: the timing line is written one frame late (as in D-013). The loop writes a pulse only when it changed. Write errors are counted in the status (no syslog in the loop); Vision logs them. Ctrl+C during the sleep (EINTR) just sleeps again to the same mark. `control_test` measures the period on the Pi (p99/max, overruns), also under stress-ng.
**Result (2026-12-29, Pi, 60 s each):** idle: period p99 20.002 ms, max 20.003 ms, wake-up delay p99 6 µs, max 7 µs, 0 overruns. Under `stress-ng --cpu 4` (all cores 100 %): period p99 20.013 ms, max 20.078 ms, wake-up delay p99 17 µs, max 81 µs, 0 overruns. `steps` mode: pan +8° right and back, tilt −4° (down) and back, confirmed in sysfs (tilt 1200000 ↔ 1244000 ns, mid-move samples show the 2° steps); the 4° tilt move is small to the eye (1289 µs = 8° is clearly visible). The formal 10-minute FR-12 test is part of the final measurements.

## D-048: The facetracker program: signals with sigwait in main, forget the target after 2 s, timing CSV, model path argument
Date: 2026-12-29 · Stage: 4
Context: Step 5 connects Capture, Vision and Control into one program (`facetracker`). Open: how signals reach a multi-threaded program, when Vision stops being loyal to a missing target (before the Stage 5 state machine), what one timing line contains, where the model path comes from.
Options and decisions:
- Signals: (a) a handler that sets a flag (like `control_test`)  (b) **block SIGINT/SIGTERM/SIGHUP in every thread (mask set before any thread exists, inherited), main waits with `sigwait()`**. → (b): no worker is ever interrupted by EINTR, and shutdown runs as normal code in main (stop flag, close the frame slot, join). A thread that fails reports it with `kill(getpid(), SIGUSR1)`, which main also waits for → one shutdown path for signals and Faults.
- Missing target: (a) **forget it after 2 s without it (FR-07)**, log "face lost"; the next face found becomes the target (largest)  (b) never forget. → (a); in Stage 5 this becomes Lost → Search.
- Timing line (local1 → `/var/log/timing.csv`, FR-08): `frame_seq, capture_ms, detect_ms, faces, dx, dy, cmd_capture_ms, cmd_ms, latency_ms, period_ms, overruns, copy_ms`. The cmd_* columns come from Control's status slot (D-047): latency = cmd_ms − cmd_capture_ms (FR-11), one frame late (D-013). `detect_ms` includes the YUYV→BGR conversion. `copy_ms` (added for D-046) is the Capture thread's copy out of the driver's buffer; publish() copies once more, so the total is about twice that.
- Model path: (a) **optional command-line argument, default `/usr/share/facetracker/face_detection_yunet_2023mar.onnx`** (where the Buildroot package will install it)  (b) a config key. → (a): a customer never needs to change it.
Why: as above.
Consequences: Init failures (config, mlockall, model, camera, PWM) and thread exceptions are logged with LOG_ERR and the program exits with 1; the destructors still disable the PWM and close the camera. No frame for 3 s at start / 1 s later is a Fault. Events (found, lost, started, stopped, faults) go to syslog local0 and to stderr; timing lines only to syslog. Without Search (Stage 5) the camera holds still until a face appears.

## D-049: Correct from the commanded angle, not from the old target (windup fix); field of view measured
Date: 2026-12-29 · Stage: 4
Context: First live tracking runs (45 s each, the camera followed Omer but oscillated a lot). The timing log showed the face jumping from one edge to the other: dx ≈ +275 → −269 → +276 px, later dy ±200 px, about once a second; only 15 % of the frames had the face inside the dead zone. Cause: each new offset was added to the TARGET (`target += Kp·dx`). The camera moves at most 2° per tick = 4° per frame, while one frame's correction can be ~11°; so while the camera was still on its way, every new frame added its correction again → the target piled up (integrator windup), the camera swung past the face, and the same happened in the other direction.
Options: (a) correct from the commanded angle: `target = commanded + Kp·dx`  (b) correct from the commanded angle at the frame's capture time (a short history of commanded angles)  (c) lower Kp or the rate limit
Decision: (a) now; (b) next, measured before/after.
Why: (a) removes the cause with one line: each frame's correction replaces the plan instead of adding to it, so Kp really is 0.04 again. (c) only weakens the symptom.
Consequences: Result (45 s, Omer moving): face in 94 % of the frames (76 % and 44 % before), average |dx| 47 px / |dy| 47 px (99/77 and 122/72 before), face inside the dead zone 63 % of the frames (15 % and 12 % before), latency p99 41.8 ms. FR-05 seen live: with a second person in view it stayed on Omer; when the other person blocked him, it switched after 2 s (D-048). Some overshoot remains: the frame is ~43 ms old when Control uses it (24 ms USB transfer + ~0.2 ms copy + 9.3 ms detection + 0–20 ms until the next tick, matching the measured latency), and at full speed the camera has moved ~4° (~45 px) more by then → fix (b).
Field of view measured in our mode (640×480 YUYV, photos from `capture_test` of a tape measure): vertical ≈ 41° (95 cm visible at 126 cm), horizontal ≈ 56° (39 cm visible at 36.5 cm; the edges are compressed by the lens's barrel distortion). Near the image centre both axes give ≈ 0.09°/px (square pixels). The camera crops the sides of its 16:9 sensor in the 4:3 mode (the PC viewer showed a wider picture with the same height). So Kp 0.04 corrects ~44 % of the error per frame; C-07's "≈ 60°" was close.

## D-050: Latency compensation: subtract what the camera already moved since the frame was captured
Date: 2026-12-29 · Stage: 4
Context: After D-049 the camera still oscillated after quick moves and sometimes while Omer stood still (run 4: pan swinging dx ≈ +130 ↔ −120 px every ~0.4 s for several seconds). The offset is ~43 ms old when Control uses it; at full speed the camera has turned ~4° (~45 px) more by then, so correcting from the current angle with the old offset still overshoots.
Options: (a) keep D-049 only  (b) keep a short history of commanded angles; for each new target take the angles at the frame's capture time and subtract the movement since then from the offset  (c) lower Kp / the rate limit
Decision: (b)
Why: It removes the delay error itself instead of slowing the camera down. `remaining dx = dx − (pan now − pan at capture) / 0.09`, `remaining dy = dy + (tilt now − tilt at capture) / 0.09` (image y points down; 0.09°/px measured, D-049); the dead zone and Kp are applied to what is left now.
Consequences: `AngleHistory`: a fixed ring buffer of 32 ticks (640 ms, no allocation, safe in the RT loop), recorded every tick after the PWM write; if the capture time is older than the history, the offset is used as it is. `remainingOffset()` in the control math. 8 unit tests (70 in total). Same step test (stepping ~1 m left ↔ right 5 times, 45 s), run 4 (D-049 only) → run 5 (with D-050): overshoots pan 58 → **1**, tilt 15 → **4**; face in the dead zone 43 % → **79 %** of the frames; average |dx| 74 → 38 px; latency p99 43 ms, 0 overruns. After each step the face is back near the centre in ~0.5 s and stays there. Assumes the servo follows the commanded angle quickly (2° per tick is far below the MG90S's speed).

## D-051: The allowed target jump grows while the target is missing
Date: 2026-12-29 · Stage: 4
Context: Run 5 (D-050): from 17.2 to 21.2 s Omer's face was visible but rejected as "not the same target" in 93 frames; the camera froze and logged "face lost" twice. Likely cause: during a fast step close to the camera YuNet missed a few frames (motion blur); the remembered target stays at its last position while the person keeps moving, so when found again it is more than 1.5 widths away (D-041) and stays rejected until the 2 s timeout.
Options: (a) the allowed jump grows with the number of frames the target has been missing  (b) if only one face is visible, take it  (c) forget the target sooner (2 s → 0.5 s)
Decision: (a): 1.5 widths + 0.5 width per missed frame, at most 3 widths.
Why: (b) breaks FR-05: with two people in view, a one-frame miss of the target would switch to the other person at once (Omer's point). (c) still freezes and switches people more easily. (a) stays strict while the target is seen every frame and only widens while it is missing; the cap keeps a neighbour (~3 widths away, shoulder to shoulder) from being taken in most cases.
Consequences: `allowedJumpInWidths(frames_missed)`; Vision counts missed frames. Shoulder-to-shoulder people with the target missing for 3+ frames can still be confused (no identity recognition, D-011). 0.5 and 3 are starting values to check in tests. The timing log gets two more columns, `target_w` (the target's box width, px) and `missed`, so a freeze can be explained from the data. 3 more unit tests (73 in total). Run 6 (two people in view on purpose, 45 s): at the start it took the larger face; when that face disappeared it stayed loyal for 2 s instead of jumping to the other person (FR-05 as designed); the target was found again 38 times after 1+ missed frames (growth working). The remaining losses were frames where YuNet found no face at all (fast moves, turning, very close), a detection limit, not selection.

## D-052: Search and the state machine: one command slot (Track/GoTo), arrival + timed settle, positions from the limits and the field of view
Date: 2026-12-29 · Stage: 5
Context: Stage 5 adds Search (FR-02, NFR-02), settling before analysis (FR-03) and Lost → Search after 2 s (FR-07). Vision decides, Control executes (§7). Open: how Vision sends "go to angle X", how it knows the camera has arrived and settled, where the 8 positions come from, how many frames to analyse per position, where to restart the sweep.
Options and decisions:
- Commands: (a) **one slot with two kinds, `Track{offset, capture_ns}` and `GoTo{pan, tilt, id}`**  (b) two slots. → (a): one sequence number, the newest command always wins; a search move can't race a stale track offset.
- Arrival and settle: Control reports `arrived_goto_id` and `arrived_ns` when both axes reach a GoTo; Vision analyses only frames **captured** at least **0.2 s after `arrived_ns`** (timestamps, so the analysed photo is really taken after the camera stopped).
- Positions: (a) **computed from the calibrated limits and the measured field of view (56° × 41°, D-049)**, spread evenly so the views cover the whole range  (b) a fixed list in the config. → (a): a customer who changes the limits gets a matching sweep. Our calibration gives pan −57, −19, +19, +57° and tilt −9.5, +24.5°, in **snake order** (row 1 left → right, row 2 right → left).
- Frames per position: (a) 1  (b) **up to 3** (~0.12 s); a face in any → Track. → (b): one missed detection doesn't skip a person. Estimated ≈ 0.4 s move + 0.2 s settle + 0.12 s ≈ 0.7 s per position, ≈ 6 s per sweep (NFR-02 ≤ 10 s, to be measured).
- After Lost (2 s): (a) **restart at the position nearest to where the camera points, then continue the snake**  (b) always from position 1. → (a): the person was probably lost nearby.
Why: as above.
Consequences: `StateMachine` (pure, 12 unit tests; 85 in total) owns the target memory (D-041/D-051); Vision feeds it once per frame and logs its events (FR-09); the timing log gets a `state` column. Init and Fault stay in `main`. In Detect the largest face is taken (no current target). Faces seen while the camera is still moving are ignored (FR-03). Track ↔ Lost changes are logged each time (can be a few per second when detections flicker).

## D-053: Enter Lost only after the target is missing for 0.2 s (debounce)
Date: 2026-12-29 · Stage: 5
Context: First Stage 5 hardware run: Search worked (≈ 0.7 s per position, face found at position 6), but every single missed frame switched Track → Lost → Track: ~60 log lines like "found again after 80 ms" in 60 s. Those are detection flickers of 1–3 frames, not losses; the log became useless for FR-09.
Options: (a) enter Lost only after the target is missing for ≥ 0.2 s (5 frames); shorter gaps stay Track  (b) keep the states, log Lost only if it lasts > 0.5 s  (c) leave it
Decision: (a)
Why: The state then means what it says, the log shows only real losses, and the camera's behaviour is unchanged (it holds still for missed frames either way: no command is sent).
Consequences: `lost_after_ns` = 0.2 s in `StateMachineSettings`; the 2 s FR-07 timeout still counts from the last time the target was seen. 1 new unit test, 1 updated (86 in total).

## D-054: No cap on the target jump limit while the target is missing
Date: 2026-12-29 · Stage: 5
Context: In the 90 s Stage 5 run, a lone face (40 px wide, ~2 m) was visible for 1.3 s in Lost
but rejected in 145 frames: it had moved more than the 3-width cap of D-051 (120 px) from where
it was last seen. The camera only re-found it through the 2 s timeout and Search.
Options: (a) remove the cap: +0.5 width per missed frame forever (after ~1 s any face qualifies,
nearest first)  (b) after 0.5 s in Lost take the largest face  (c) leave it (Search finds it after 2 s)
Decision: (a)
Why: loyalty only matters during short misses, and those behave as before (≤ 0.2 s: ≤ 4 widths).
After a long miss, holding on can't keep the target anyway: 2 s later Search -> Detect takes the
largest face. (a) keeps "nearest face first", which (b) would lose. One-line change.
Consequences: if the target leaves and another person is in view, the camera switches to them
after roughly 1 s instead of 2 s. Tests: 88.

## D-055: The app package builds from the repo's own app/ folder (SITE_METHOD = local)
Date: 2026-12-31 · Stage: 6
Context: Buildroot needs to know where to get the source of our package `face-tracker`.
Options: (a) `local`: copy `app/` from the repo  (b) `git`: clone a tagged version from GitHub
Decision: (a)
Why: the repo already contains everything (Buildroot included), so the code in the repo is the
product; no network and no release tags needed during the build.
Consequences: Buildroot doesn't notice later changes in `app/`: run `make face-tracker-rebuild`,
then `make`, after a code change (documented in the README).

## D-056: The package installs facetracker, the model and the service tools
Date: 2026-12-31 · Stage: 6
Context: what goes into the image besides the program itself.
Options: (a) only `facetracker` + the YuNet model  (b) also `servo_test`, `control_test`,
`detect_test`, `capture_test`
Decision: (b)
Why: a technician needs `servo_test` to calibrate a new servo; the round 2 verification needs
`control_test` (FR-12) and `detect_test` (NFR-01) on the final image. About 300 KB.
Consequences: binaries in `/usr/bin`, the model in `/usr/share/facetracker/`. `/etc/facetracker.conf`
stays in the rootfs overlay (a product setting, D-033).

## D-057: The package installs the start script S90facetracker
Date: 2026-12-31 · Stage: 6
Context: the init script can come from the package or from the rootfs overlay.
Options: (a) the package (`FACE_TRACKER_INSTALL_INIT_SYSV`, Buildroot's convention)  (b) the overlay
Decision: (a)
Why: the script belongs to the program: with the package disabled, no script is left behind that
starts a program that doesn't exist.
Consequences: the script lives in `br2-external/package/face-tracker/`.

## D-058: The start script restarts the program after a fault (restart loop)
Date: 2026-12-31 · Stage: 6
Context: test 7b: after a camera unplug the program exits with code 1 and nothing starts it again;
the device stays dead until a reboot.
Options: (a) start once (start-stop-daemon)  (b) a small restart loop in the start script
(c) BusyBox inittab `respawn`  (d) monit
Decision: (b)
Why: the device recovers by itself from a bumped USB cable, a rare crash or a slow camera at boot,
with no one logged in. (c) means replacing the whole inittab and restarts with no pause; (d) is an
extra package and config. Same idea as systemd's `Restart=on-failure`.
Consequences: exit code 0 (stopped by SIGTERM/SIGHUP/SIGINT) → no restart; anything else (fault 1,
a crash 128+N, even `kill -9`) → `logger` a warning, wait 5 s, start again. The right way to stop
the service is `/etc/init.d/S90facetracker stop`: it kills the loop first, then sends SIGTERM to
facetracker and waits for its clean shutdown. A first version passed the stop signal *through* the
loop (trap + background `wait`); Omer chose this simpler form, where every line does one obvious
thing, with the same behaviour. A permanent problem
(e.g. a broken config) retries every 5 s, each time with one clear error line.

## D-059: Warnings and errors also go to the serial console, through rsyslog
Date: 2026-12-31 · Stage: 6
Context: under the start script the program's own stderr goes to /dev/null; problems (camera
missing, restarts) were only visible in /var/log/tracker.log.
Options: (a) syslog only (`tail -f /var/log/tracker.log`)  (b) the program's stderr to /dev/console
(c) an rsyslog rule: local0 warnings and errors also to /dev/console
Decision: (c), plus the `tail -f` hint in the README
Why: someone with a serial cable sees faults and restarts at once, normal Search/Track lines stay
out of the console. A serial write can block (115 200 baud); with (c) only rsyslogd waits, never our
threads (the same reason Control never calls syslog(), D-013). (b) would flood the console and could
block the Vision thread.
Consequences: one line in the overlay's /etc/rsyslog.d/facetracker.conf. SSH sessions don't get these
lines (`tail -f` there).

## D-060: The patch also contains the program's source code (app/), except the model file
Date: 2026-12-31 · Stage: submission
Context: D-043's patch covered `rpi-buildroot-2026.08`, `br2-external` and the `Makefile`. But our
package builds from `app/` (D-055), so the patch alone couldn't build the image. `app/` is text, except
the YuNet model (binary), which a text patch can't contain.
Options: (a) no `app/` in the patch; copy `app/` from the repo  (b) `app/`'s text files in the patch,
only the model copied separately  (c) everything with `git diff --binary`, applied with `git apply`
Decision: (b)
Why: the graders get all source code in the patch (they may ask about any code), it still applies with
the classic `patch -p1`, and only one documented file is missing. The repo link has everything anyway.
Consequences: `git diff 23c32637 HEAD -- rpi-buildroot-2026.08 br2-external Makefile app
':(exclude)app/models' ':(exclude)*.gitkeep'`; the `.gitkeep` placeholders of the repo's first commit
are excluded because the real tarball doesn't have them. Tested: applied to the tarball's tree alone,
cleanly; the result is identical to the repo after copying the model.
