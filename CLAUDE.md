# CLAUDE.md — Real-Time Face Tracking Camera (Raspberry Pi 5, Buildroot)

This file is the project brief for Claude Code. Read all of it before doing anything.
Section 1 is the most important part of this file.

---

## 1. How we work together (read this first)

I am **Omer**, the student and the **architect** of this project (Embedded Linux Bootcamp,
lecturer: Allon Herman). You write the code. I must understand **every** design and
architecture decision and **every** line of code well enough to explain and defend it
to the lecturer. A working project that I don't understand is a failed project.

### Rules

1. **Plan before you build.** For every step: explain what we're about to do and why,
   show the plan, and **wait for my OK** before writing code or changing configuration.
   Don't chain several steps on your own.
2. **Every decision comes with its reasoning.** When there is a choice (library, data
   structure, thread design, config option, file layout), tell me:
   - what we're deciding,
   - the options (usually 2–3),
   - the trade-offs of each,
   - what you recommend and **why**,
   then let me choose. If I don't understand, explain differently. Don't just repeat it.
3. **Small steps.** One module or one feature at a time, small enough that I can read the
   whole diff. No big rewrites in one go.
4. **Walk me through the code after writing it.** Go through it section by section:
   what each part does, why it's written that way, and what would break if it were
   done differently. Point out the Linux or C++ concepts it uses (e.g. `ioctl`,
   `mmap`, `clock_nanosleep`, `SCHED_FIFO`, condition variables, RAII).
5. **Check my understanding.** At the end of each stage, ask me 2–3 short questions
   about what we built (the kind the lecturer could ask). If my answer is wrong or weak,
   explain again.
6. **Keep a decision log** in `docs/decisions.md` (format in section 12). Add an entry
   for every real design decision, in plain words, at the moment we decide it.
7. **Code must be readable over clever.** Clear names, short functions, comments that
   explain *why* (not what). No tricks I can't explain.
8. **Ask when something is unclear.** Don't guess about hardware, wiring, or anything
   on the Pi. If you need me to run a command on the Pi (via serial/minicom or SSH),
   give me the exact command and tell me what output to expect and why.
9. **Respect the course rules** (constraint C-01, section 4): on the lecturer's Buildroot
   image I may only **add/remove packages and change kernel configuration**. No other
   changes to the Buildroot tree itself. No custom kernel drivers (C-02).
10. **Language:** explain in English. Code, comments and docs in English.
11. **Never do destructive things without asking:** writing to the SD card / block devices,
    `make clean` / `distclean` in Buildroot (a full rebuild takes long), deleting files,
    force-pushing git.
12. **Git workflow (D-019):** never commit directly on `main`. **One branch per stage or
    feature** (e.g. `stage2/servos`), with many small commits (docs included); **push often**
    as a backup (after each working piece, at least at the end of each session); **one Pull
    Request when the feature is done and tested**, merged with "Create a merge commit".
    Commits are made as **me** (my git identity, no Claude co-author line or Claude footer).
    I want to learn git: explain the git commands; run them yourself when I ask (I usually do).
    Ask before every push.

### When you start a session

- Read this file and `docs/decisions.md`.
- Tell me in 2–3 lines where we are (which stage, what's done, what's next).
- Propose the next small step and wait for my OK.

---

## 2. The project in one paragraph

A pan/tilt camera on a Raspberry Pi 5. On power-up it **searches** its surroundings for a
human face by sweeping two servos through a set of positions. When it **detects** a face
it **tracks** it: a real-time control loop moves the servos to keep the face centred in
the image while the person moves. If the face is lost for 2 s it goes back to searching.
Everything runs on the course's **Buildroot** Linux image, written in **C++**, with
**OpenCV 4 (YuNet face detector)** for vision, **V4L2** for the USB camera, and
**hardware PWM through sysfs** for the servos. No AI in the cloud, no custom kernel drivers.

The project began as an AI voice robot. The lecturer asked me to cut it down to face
tracking only, so ignore any older material about voice, LLMs, microphones or speakers.

---

## 2a. The end goal: a product, not just a working Pi

Think of it as if we sell this camera to a client. The **final deliverable is a ready-to-build
Buildroot configuration for the product**: the defconfig, package list, kernel options, rootfs
overlay (config files, init scripts), the device-tree/`config.txt` setup, and our app as a
Buildroot package. Anyone runs `make` and gets an SD-card image that boots straight into face
tracking, with no manual steps.

Consequences:
- **Everything must be reproducible from the project files.** A fix done by hand on the Pi
  (editing a file, running `modprobe`) is only an experiment. Once it works, it must go into
  the BR2_EXTERNAL tree / config, and I must be told where it went and why.
- The Pi currently runs the lecturer's Buildroot image, which may lack packages we need. We
  extend that configuration; we don't build from scratch.

## 3. Status

**Last updated: 2026-12-31.** Keep this section current at the end of every step, so a new
session (or a fresh clone after a VM crash) knows exactly where we are.

### Where we are: Stage 1 DONE ✅, Stage 2 DONE ✅, Stage 3 (Vision) DONE ✅, Stage 4 (Tracking) DONE ✅, Stage 5 (Search) DONE ✅, Stage 6 (Integration) DONE ✅ (branch `stage6/integration`)
- **PDR done** (lecturer's notes applied: FR-10..12 with numbers, no "start at boot" FR,
  syslog instead of a logger thread). **All hardware has arrived** and matches section 6
  (GPIO12/13 preferred, other PWM-capable pins acceptable). Pan/tilt bracket assembled with
  **MG90S** servos (D-030 reverted); servo horns stay loose until we can centre the servos with PWM.
- **Repo and workflow** (D-016…D-019): GitHub `omergez1/Real-Time-Face-Tracking-Camera`,
  Buildroot vendored in the repo, branch → PR → merge commit.
- **Product configuration, all in git** (`br2-external/`, D-017…D-026):
  - BR2_EXTERNAL tree `FACETRACKER`, product defconfig `facetracker_rpi5_defconfig`,
    top-level `Makefile` (`make` = build the image; `make savedefconfig` = save into br2-external).
  - Packages: rootfs 512M (86 MB used), OpenCV 4.13 (objdetect/dnn, imgcodecs+jpeg),
    libv4l + v4l-utils, rsyslog, logrotate, rt-tests, stress-ng.
  - Rootfs overlay: `camera.conf` (uvcvideo at boot), rsyslog/logrotate (`su root root`)/cron.
  - Our `config.txt` with `dtoverlay=pwm-2chan,pin=12,func=4,pin2=13,func2=4`.
- **First clean build from git succeeded (2026-12-24, ~1 h, `make BR2_JLEVEL=4`) and is flashed.**
  - The VM crashed several times before (VMware; RAM re-seated, no crash since).
    **After any crash during a build: `make clean`, then `make` again.** A crash can leave
    truncated files that Buildroot thinks are finished (seen: 0-byte `Makefile.in` in host-m4).
- **Stage 1 verified on the Pi (2026-12-24):**
  - `uvcvideo` loaded by `S11modules` at 2.9 s → `/dev/video0` (+ `/dev/video1` metadata).
  - PWM: `pwmchip0` → `…/1000120000.pcie/1f00098000.pwm` = **RP1 PWM0**, `npwm=4`
    (GPIO12 = channel 0, GPIO13 = channel 1). Find the chip by the `98000.pwm` path at runtime,
    don't hard-code "0".
  - Only `rsyslogd` + `crond` run; `/dev/log` is a socket. `logger -p local1.info "1,2,3"` →
    `timing.csv` is exactly `1,2,3\n` (checked with `od -c`); `tracker.log` has µs timestamps;
    nothing leaks into `/var/log/messages`. `logrotate -d` OK after the `su root root` fix.
  - `KernelPageSize: 4 kB` (`getconf` isn't in the image; use `/proc/self/smaps`).

### Submission (instructions: `~/Downloads/SubmissionInstructions.pdf`)
- Deadline **31/12/2026 17:00** (work may continue after it). 2 slides (project description; tools used and why)
  to Ziv and Eli by **1/1/2027 08:00**. Presentation: 30 min (description, HW/SW interaction, architecture,
  tools and why, development process, difficulties, **demo**); they may ask about any code.
- Repo link to both of them (Omer sends it). A **readme.md in every main folder** (root, `app/`, `br2-external/`,
  `docs/`): done 2026-12-31.
- Buildroot changes as a **patch** (D-043, D-060): `facetracker.patch` in the repo root, includes `app/` except the
  model; README names the base (the course tarball) and how to apply it. Regenerate after any change (command in README).
- Start at boot via `/etc/init.d/S90facetracker` (D-045); monit only if time is left. Keep `PwmChannel` (D-044).
- Tools to justify (not taught): C++17 (OpenCV 4 has no C API; YuNet is C++ only), CMake, GoogleTest,
  OpenCV/YuNet, raw V4L2, rt-tests/stress-ng. syslog/rsyslog/logrotate/cron and BR2_EXTERNAL: recommended/taught by Allon.
- **After submission (Omer asked):** explain how our CMake works (targets, find_package, toolchain file,
  FetchContent), RAII in depth, and the deep walkthrough of the capture code.

### Camera (checked with `v4l2-ctl --list-formats-ext`)
"HD 2MP WEBCAM", USB ID `1d6c:0103`, UVC 1.00, USB 2.0. At **640×480: MJPG, H264 and YUYV,
each at 30 or 25 fps** (also 1280×720 and 1920×1080). Leaning to **YUYV** for Stage 3: no JPEG
decoding on the Pi (less CPU, less latency); ~18 MB/s over USB 2.0 is fine. Decide in Stage 3.

### Development setup (Pi access)
- Pi on Wi-Fi; the PC must be on the **same Wi-Fi** (the PC's wired network `192.168.1.x` is a
  different router than the Wi-Fi `192.168.68.x`). Pi IP is DHCP: read it in minicom with
  `ip addr show wlan0` (last seen `192.168.68.105`, 2026-12-31, new image).
- Serial console: `sudo minicom -D /dev/ttyUSB0 -b 115200`. Login `root` / `root`.
- SSH: key login from the VM (`ssh root@<pi-ip>`). Claude runs read-only checks over SSH; anything
  that changes the Pi is announced first.
- **After every reflash** (not in the image on purpose; keep passwords/keys out of the public repo):
  1. Wi-Fi: `wpa_passphrase "<ssid>" "<password>" > /etc/wpa_supplicant.conf`,
     `sed -i '/#psk/d' /etc/wpa_supplicant.conf`, `sed -i '1i country=IL' /etc/wpa_supplicant.conf`,
     `ifdown wlan0; ifup wlan0`.
  2. On the PC: `ssh-keygen -R <pi-ip>`, then `ssh-copy-id -i ~/.ssh/id_ed25519.pub root@<pi-ip>`.
- The lecturer's `logtel-overlay/etc/wpa_supplicant.conf` (someone else's network) is in the
  public repo since D-018; Omer said to leave it.
- Pi clock starts at 1970 (no RTC, no time sync). Timing uses `CLOCK_MONOTONIC`, so it doesn't matter.

### Development loop (no rebuild per change)
- App: cross-compile with Buildroot's toolchain (`output/host/`), `scp` the binary to the Pi.
- Config files: test by copying to the Pi; the real version goes into the overlay in git.
- Rebuild + reflash only at milestones (new packages, kernel, `config.txt`, app package).

### Next steps
1. **Stage 2 (servos) DONE (2026-12-27), branch `stage2/servos`:**
   - Code (`app/`, C++17): `servo_mapping` (angle ↔ pulse, D-027/D-034), `PwmChannel` (sysfs PWM, RAII,
     D-029), `config` (`/etc/facetracker.conf`, strict errors, D-033), `servo_test` tool (pulse mode for
     calibration, `a <deg>` angle mode through the config). 30 GoogleTest tests on the PC (D-028).
   - Cross-compile: `cmake -S app -B app/build-pi -DCMAKE_TOOLCHAIN_FILE=rpi-buildroot-2026.08/output/host/share/buildroot/toolchainfile.cmake -DBUILD_TESTING=OFF`,
     then `scp app/build-pi/servo_test root@<pi-ip>:/root/`.
   - Hardware: MG90S servos (D-030 reverted), +pan = right, +tilt = up, smaller pulse = + on both (D-031).
     Calibration (D-032/D-034): pan 0°/+45° = 1500/1000 µs, ±85°; tilt 0°/+45° = 1200/700 µs, −30°…+45°.
   - Integration test passed: both axes move to commanded angles, clamps hold, a broken config stops the
     tool before anything moves.
   - Lessons: shared GND is pin 34 (not 31; a missing ground makes the servo twitch by itself). One servo
     was briefly powered with reversed polarity: replaced, marked "suspect". A faint hum while holding is normal.
   - Known gap: `servo_test` doesn't catch SIGHUP (SSH drop) → PWM stays enabled. The real program's
     signal handling (Stage 4/6) must cover SIGHUP too, or the service has no terminal anyway.
2. **Stage 3 (vision) DONE (2026-12-28), branch `stage3/vision`:**
   - Done: YUYV chosen (D-035). `V4L2Capture` class (raw V4L2, 4 mmap buffers, newest frame only, poll() with
     timeout, D-036) and `capture_test` (Pi only: it needs OpenCV, which is only in Buildroot's staging).
   - Measured on the Pi (2026-12-27): 300/300 frames, 0 lost, 0 corrupted; **timestamps are CLOCK_MONOTONIC,
     start of frame** (use the kernel timestamp for FR-11); frame age 24 ms (USB transfer of 614400 bytes);
     **25 fps in YUYV** (MJPEG gives 30; anti-flicker 50 Hz kept, D-037); the camera needs **~2 s after
     STREAMON** before the first frame (Init needs a longer first timeout, e.g. 3 s). frame.jpg looks right.
   - Planned: a separate session for a deep walkthrough of the capture code (only explaining, no changes).
   - YuNet (2026-12-28): `FaceDetector` (plain `Face` struct, D-038), model in `app/models/` (in git),
     `detect_test [input_width] [frames] [threshold]` saves every 25th frame with boxes in `frames/`.
     Threshold **0.8** (D-039: real faces score 0.89–0.94, no false faces even at 0.5). 640×480: 42 ms/frame;
     **320×240: 9.0 ms/frame, all 25 fps processed**, face found at ~1.5–2 m. Both are config settings
     (`detector.input_width` = 320, `detector.score_threshold` = 0.8, D-040), 34 unit tests.
     Misses seen: faces from steeply below, tilted heads, a face in front of a bright window (backlight).
   - Note: the Pi still has the *old* `/etc/facetracker.conf` and `servo_test`. The new config keys would be
     "unknown" to the old `servo_test`, so always copy the new config **and** rebuilt tools together.
   - Ideas if real-time problems show up later (lecturer's tips; measure first, then check they help):
     keep data in cache (320×240 frames fit in L2), limit OpenCV to 2 threads (`cv::setNumThreads`) and pin
     threads to cores (CPU affinity), so capture/control get their own core.
   - Distance test at 320: face found in 250/250 frames down to ~32 px wide (≈ 2.5 m, estimated from pixels),
     scores 0.88–0.91, even against a bright window → NFR-01 looks met; tape-measured proof in Stage 7.
   - **Next: Stage 4 (tracking):** threads (capture / vision / control), newest-frame hand-off, target selection
     (FR-05, unit-tested on the PC), P-controller on new offsets + 50 Hz interpolation, SCHED_FIFO control loop.
3. **Stage 4 (tracking), branch `stage4/tracking` (in progress, 2026-12-28):**
   - Done (PC-tested, 62 tests): step 1 target selection (`target_selector`, D-041); step 2 control math
     (`controller`: offset, hard dead zone per axis, Kp 0.04, `stepToward` 2 deg/tick, D-042); step 3 thread
     slots (`latest_value.hpp` template + `pi_mutex.hpp` with PTHREAD_PRIO_INHERIT, condition variable, D-046).
   - **2026-12-29:** step 4 control loop (`control_loop`, `control_test`, D-047): FR-12 idle p99 20.002 ms, under
     stress-ng p99 20.013 / max 20.078 ms, 0 overruns. Step 5 `facetracker` (main + capture/vision/control, sigwait,
     syslog, D-048). Live tracking works: 25 fps, latency p99 42–57 ms, frame copy 0.1 ms. Windup bug fixed (D-049); latency compensation (D-050: overshoots 58 → 1 in the step test, face centred 79 %); target jump limit grows while missing (D-051);
     field of view measured (≈56°×41°, 0.09°/px at the centre). Stage 4 merged (PR #10).
     BusyBox has no `timeout`/`pgrep`: use `cmd & sleep N; kill -INT $(pidof cmd)`.
   - (done) **Start of 2026-12-29 session:** remind Omer to go over `pi_mutex.hpp` and `latest_value.hpp` with
     him, and ask him the two open questions: (1) why `waitNewer` needs the condition `seq_ > last_seq` inside
     `wait_for` (spurious wake-ups; data may already be there); (2) what goes wrong if `takeNewer` returned the
     value even when `seq_` hadn't changed (the same offset corrected twice → overshoot).
   - Plan 29/12: step 4 control thread (SCHED_FIFO, mlockall, clock_nanosleep TIMER_ABSTIME, period measured;
     measure the frame copy time too, D-046); step 5 `main` (3 threads, `/etc/facetracker.conf`, SIGINT/SIGTERM/
     SIGHUP, basic syslog); step 6 live tracking test on the Pi + rough Kp check; if time: minimal Search/state machine.
   - Plan 30/12: Buildroot app package + `S90facetracker`, one rebuild (with nano), tests and measurements
     (FR-10/11/12), bug fixes, READMEs, the patch (D-043). Then PR.
4. **Stage 5 (search + state machine), branch `stage5/search` (2026-12-29):**
   - Done: state machine Search/Detect/Track/Lost with GoTo/Track commands (D-052), Lost debounce 0.2 s
     (D-053), no cap on the target jump limit while missing (D-054, 88 tests; live check 2026-12-31: re-finds
     at 4.0 and 5.0 widths, 0 visible faces refused). 90 s run: full sweep 5.7 s (NFR-02), Lost -> Search
     exactly 2 s after the last sighting (FR-07), latency p99 46.7 ms, PWM off at the end.
   - All commits pushed (branch `stage5/search` on GitHub). PR + Stage 5 questions after today's tests.
   - **2026-12-31 (submission day):** tuning moved to after the submission. Today: all system tests on the
     development build (results in `docs/verification.md`), then Stage 6 build. (done) live check of D-054: start `facetracker` for 60 s, Omer
     steps out of view and comes back ~1 m to the side; expect re-acquire within ~1 s instead of 2 s.
     Then commit D-054, push, Stage 5 questions, PR.
   - **Agreed plan after that:** (2) move tuning parameters (Kp, dead zone, search timings) into
     `/etc/facetracker.conf`; harder tests (two people crossing, fast motion, backlight, near/far) and
     tuning with before/after numbers from timing.csv; a trial run of every formal measurement.
     (3) Stage 6: Buildroot package + `S90facetracker` + nano, one rebuild; top-down code walkthrough
     (main -> capture -> vision + state machine -> control) during the build. (4) Stage 7: official
     measurements repeated on the final image + verification table. (5) READMEs, patch (D-043), slides.
5. **Stage 6 (integration) DONE (2026-12-31), branch `stage6/integration`:** app package `face-tracker`
   (SITE_METHOD local, D-055), installs facetracker + tools + model (D-056), `S90facetracker` with a simple
   restart loop (D-057, D-058), warnings/errors to the serial console via rsyslog (D-059), nano. Incremental
   build ~10 min, flashed. Power-on → first move **23 s** (log via the Pi 5 RTC + stopwatch, NFR-03). Round 2
   on the final image: FR-12 p99 20.011 ms, FR-10 25 fps, FR-11 p99 58.3 ms. READMEs in root, app/,
   br2-external/, docs/. `facetracker.patch` (D-043 + D-060: includes app/ text, the model copied separately).
   Pi IP now 192.168.68.105 (new image, Wi-Fi configured on the card).
   - **Still open:** FR-05 with a second person; the 2 slides (Ziv, Eli, 1/1 08:00); Stage 5/6 understanding
     questions (the two main.cpp walkthrough questions: SIGUSR1 vs exit(1); no try/catch in startThread);
     the rest of the top-down walkthrough (main() → vision → state machine → control).
   - **After submission:** analyse the pan swing (log the commanded angle, measure the servo lag); servo
     power detection (divider → GPIO); tuning parameters into the config file; a clearer "model file not
     found" message; maybe start S90 before the network; CMake / RAII / capture-code explanations.
5. Later product items: Wi-Fi setup in the build without the password in the repo; `auto eth0`
   only if Ethernet is used; maybe mDNS (`facetracker.local`); decide on the `root` password.

### Facts about the board and image (checked)
- Kernel **6.12.61-v8-16k**: "16k" is only the name (`CONFIG_LOCALVERSION` from the Pi's
  bcm2712 defconfig). The lecturer's fragment sets **4 KB pages** (`CONFIG_ARM64_4K_PAGES=y`).
- Camera: USB ID `1d6c:0103`, "webcam", **UVC 1.00**, USB 2.0 high-speed. Plugged in →
  `/dev/video0` (video) + `/dev/video1` (metadata). Formats not yet checked.
- **Init: BusyBox init** (`/sbin/init -> ../bin/busybox`); `rcS` runs `/etc/init.d/S??*` in name
  order. Our app will get `S90facetracker` (Stage 6). No udev/mdev.
  - `S11modules` (Buildroot `initscripts`): `modprobe` for every non-comment line of
    `/etc/modules-load.d/*.conf`. Modules are xz-compressed; `modprobe` is **kmod** (keep
    `BR2_PACKAGE_KMOD*`, they come from the lecturer). `i2c.conf` is from my i2c exercise.
  - Syslog: with rsyslog enabled, Buildroot's `busybox.mk` no longer installs `S01syslogd`/
    `S02klogd`; rsyslog installs `S01rsyslogd`. Default `/etc/rsyslog.conf` is rsyslog's Red Hat
    sample; it includes `/etc/rsyslog.d/*.conf` *before* its rules.
  - `S50crond`: BusyBox crond reads `/etc/cron/crontabs/` (`CONFIG_FEATURE_CROND_DIR="/etc/cron"`,
    on the rootfs), so only `/etc/cron/crontabs/root` is needed (D-025).
  - `/var/log` → `/tmp` (tmpfs, RAM): logs are lost on reboot (D-024).
  - `S35wlanModules`: the lecturer's Wi-Fi script. Don't touch it.
  - `S50dropbear`: SSH server; scp/ssh deploys work.
- Buildroot quirk: `BR2_PACKAGE_FREESWITCH_OPENCV4` forces OpenCV `highgui`/`objdetect`
  (+ `imgcodecs`, `videoio`) whenever OpenCV is on (D-021).

---

## 4. Constraints

| ID | Constraint |
|---|---|
| C-01 | Course platform: Raspberry Pi 5 (4 GB), the lecturer's Buildroot image, C/C++. Changes limited to packages and kernel configuration. |
| C-02 | No custom kernel drivers. Hardware is accessed only through existing kernel interfaces (V4L2, PWM sysfs). |
| C-03 | Schedule: about 6 weeks, one developer. |
| C-04 | CPU-only processing: no neural accelerator; face detection runs on the CPU within 4 GB RAM. |
| C-05 | Servo range: pan ≈ 180°, tilt ≈ 90–120° (limited by the bracket); exact limits measured in calibration. |
| C-06 | Payload: the bracket fits small camera boards (≈ 28×28 mm); servo torque limits camera weight; the cable must bend with the movement. |
| C-07 | Camera: at most 30 frames/s, ≈ 60° horizontal field of view. |
| C-08 | Electrical: the servos need their own 5 V 3 A supply (not from the Pi). 3.3 V PWM logic. |

---

## 5. Requirements

### Functional — "The system shall…"

| ID | Requirement |
|---|---|
| FR-01 | Capture 640×480 frames from the USB camera |
| FR-02 | Search: sweep the calibrated pan (180°) and tilt (90°–120°) range |
| FR-03 | Wait for the servos to settle before analysing a search frame |
| FR-04 | Detect human faces in the analysed frames |
| FR-05 | Track the largest face when several are visible, and keep tracking the same target |
| FR-06 | Track: move the servos to keep the face centred |
| FR-07 | Return to Search after 2 s without a face |
| FR-08 | Log per-frame timing (capture, detection, command) through syslog |
| FR-09 | Log every state change and error through syslog |
| FR-10 | Process at least 10 frames/s in Track mode |
| FR-11 | Send the servo command ≤ 150 ms after frame capture |
| FR-12 | Run the servo control loop every 20 ms |

### Non-functional

| ID | Requirement | Level | Rationale |
|---|---|---|---|
| NFR-01 | Frontal face detected at 0.5–2 m in indoor lighting | SHALL | A face is ~50 px wide at 2 m; too small beyond ~3 m |
| NFR-02 | One full search sweep ≤ 10 s | SHALL | ~8 positions × ~1 s (move, settle, detect) |
| NFR-03 | Running ≤ 30 s after power-on | SHOULD | A standalone device should be ready soon after plug-in |

Notes:
- Timing requirements (FR-10/11/12) are measured as **p99** (99th percentile of the
  samples), not max: this is soft real-time on Linux, so a rare outlier is reported
  (we also report max) but doesn't fail the requirement.
- Auto-start at boot is still part of the final product (the deck says "it starts
  automatically on power-up"), it's just not a numbered FR anymore.

---

## 6. Hardware

| Part | Details |
|---|---|
| Board | Raspberry Pi 5, 4 GB (Cortex-A76 ×4, 2.4 GHz; RP1 I/O chip). Official 27 W USB-C supply. Active cooler (optional). microSD 32 GB. |
| Camera | USB HD webcam, 2 MP, **UVC** class → kernel driver `uvcvideo` → V4L2 `/dev/video0`. Used at 640×480. Probably delivers **MJPEG** at that size (check with `v4l2-ctl --list-formats-ext`). |
| Servos | 2× **MG90S** (metal gear) on a pan/tilt bracket, plus spares (SG90 spares too). Wires: brown = GND, red = +5 V, orange = signal. |
| Servo power | Separate **5 V 3 A** supply, 5.5×2.1 barrel → screw-terminal adapter → breadboard rail with a **470 µF 10 V** electrolytic capacitor across 5 V/GND. |
| Wiring | Pan signal → **GPIO12 (pin 32)**; tilt signal → **GPIO13 (pin 33)**; servo GND ↔ Pi GND (**shared ground is required** so the signal has a reference). Servo 5 V is **not** connected to the Pi. |
| Console | USB-serial cable + **minicom** (already working). **SSH to the Pi works**, which we use for development (scp deploys, running commands). |

### MG90S facts we rely on
- 4.8–6 V, 1.8 kg·cm at 4.8 V, 0.1 s/60°, 13.4 g, ~180° travel (±90°).
  Never drive it into an end stop (a buzzing servo is stalled); calibrate in small steps.
- Control: 50 Hz PWM (20 ms period). Pulse width ≈ **0.5–2.5 ms** sets an **absolute angle**
  → ≈ **11.1 µs per degree**. Deadband ≈ 5 µs.
- It's an analog servo with its own internal position loop (potentiometer + P-controller).
  So our software loop sits **on top** of the servo's own loop (cascade control): we
  command angles, the servo does the motor control.
- Real limits differ per servo and per bracket → **calibrate** min/max pulse for each axis
  and **clamp** every command to them (protects the gears and the bracket).
- Datasheet: https://w3.braude.ac.il/wp-content/uploads/2021/03/MG90.pdf

### Why the capacitor (be able to explain it)
When a servo starts moving it draws a current spike (~1 A for short moments). The
supply reacts within ~100 µs; until then the voltage would dip and could reset or
jitter the servos. The capacitor is a local energy store (a bulk/reservoir capacitor)
that supplies the spike: C = I·Δt/ΔV ≈ 1 A · 100 µs / 0.25 V ≈ 400 µF → 470 µF.

---

## 7. Software architecture

One multi-threaded C++ program. **Key idea: slow, variable face detection is separated
from the fixed-rate control loop.** Vision decides, Control moves.

```
USB webcam ─► uvcvideo/V4L2 ─► [Capture thread] ─frame─► [Vision thread] ─target─► [Control thread] ─► PWM sysfs ─► servos
                                  newest frame only        YuNet + state machine      SCHED_FIFO, 20 ms
```

### Threads

| Thread | Runs | Priority | Job |
|---|---|---|---|
| Capture | On each new frame (~30 fps) | Normal | Dequeue the V4L2 buffer, record the capture timestamp, publish the **newest** frame (old frames are dropped, never queued). |
| Vision | On each new frame | Normal | Run YuNet, choose the target face, run the state machine, send a target to Control; log timing samples and state changes via syslog. |
| Control | Every 20 ms | Real-time (`SCHED_FIFO`) | Run the PID when a **new** face offset arrives; every tick move the servos smoothly (rate-limited) toward the current target, clamp to calibrated limits, write pulse widths to sysfs. |

There is **no Logger thread** (section 9).

### Data passed between threads
- Capture → Vision: "latest frame" slot (frame + `CLOCK_MONOTONIC` capture time + sequence number). Overwrite-only; Vision always takes the newest.
- Vision → Control: the target. Either
  - **Track:** face offset from the image centre in pixels (dx, dy) + frame timestamp + a "new data" sequence number, or
  - **Search:** an absolute pan/tilt angle (no PID). Control reports back "arrived".
- Keep these as small structs behind a mutex (or atomics where it's clearly safe). Discuss the choice with me.

### Why the control loop runs at 20 ms when detection gives only ~10–15 results/s
- The servos accept a new pulse every 20 ms (50 Hz) anyway.
- **Multi-rate design:** the PID runs **only when a new offset arrives**, so the same
  error is never corrected twice. Between detections, the 50 Hz loop just moves the
  servo smoothly toward the latest target (setpoint interpolation / rate limiting)
  instead of one big jump every 100 ms. Smoother motion means less motion blur, which
  means better detection.

### Control design (PID)
- The method is image-based visual servoing (IBVS): the error is measured in the image
  (pixels), and the output is an angle change: `θ_cmd += Kp·e (+ Ki, Kd if needed)`.
- The plant already contains an **integrator** (we add Δθ to the commanded angle), so
  **P-only gives zero steady-state error** for a still face. I is probably unnecessary.
  D amplifies bounding-box noise, so avoid it unless tests show a need.
- Physical scale: ~60° FOV / 640 px ≈ **0.094°/px**. Kp = 0.094 would correct the whole
  error in one step. Start much lower, **0.03–0.05**, because of the delay
  (capture → detect → move): delay reduces phase margin, and too high a gain oscillates.
- **Dead zone:** if the face is within ±10% of the image centre, don't move (stops
  hunting/jitter).
- Rate-limit the angle change per tick; clamp to calibrated limits.
- Optional later: an alpha-beta or Kalman filter to predict the face motion. Not in the base design.

### State machine (Vision thread decides; Control executes)
States: **Init → Search → Detect → Track → Lost**, plus **Fault**, with a final state on SIGTERM.
- **Init:** open the camera, load the model, open PWM, center the servos. Any failure → Fault.
- **Search:** go to the next of **8 positions (4 pan × 2 tilt)** in **snake order**, wrapping
  around. Control moves there and reports "arrived".
- **Detect:** wait **~0.2 s settle** (FR-03), then analyse a frame. Face → Track; none → Search (next position).
- **Track:** PID keeps the face centred. No face → Lost.
- **Lost:** hold position, keep looking for **2 s**; face → Track; timeout → Search (FR-07).
- **Fault:** log the error (syslog `LOG_ERR`), put the servos in a safe state, exit non-zero
  (so the init system or a person can see it).
- **SIGTERM/SIGINT:** clean shutdown: stop threads, disable PWM, close the camera.
- A full sweep must be ≤ 10 s (NFR-02): 8 × (move + settle + detect) ≈ 8 × ~1 s.

### Several faces (FR-05)
YuNet returns **all** faces with boxes and scores. Rule: **keep the current target** (the
face closest to the previous target's position/size); if there's no current target, take
the **largest** face. We do **not** recognise identity (no SFace); "same target" is
geometric continuity only.

### Face detector: YuNet (only)
- OpenCV `cv::FaceDetectorYN` (objdetect module, uses the dnn module) with the YuNet ONNX
  model from opencv_zoo (`face_detection_yunet_2023mar.onnx`, ~230 KB), copied into the rootfs.
- Why YuNet: a small CNN that is fast on a CPU (C-04), better than Haar on angle and
  lighting, built into OpenCV (no extra framework).
- Fallback, only if YuNet can't meet FR-10: Haar cascade (`cv::CascadeClassifier`). It's
  not in the design, so discuss it with me before using it.

### Libraries
- **OpenCV 4** (core, imgproc, dnn, objdetect, + whatever is needed to decode MJPEG)
- **V4L2 / libv4l2** (camera capture; libv4l can convert/decode formats)
- **C++ standard library + POSIX threads** (`std::thread`/`pthread`, `SCHED_FIFO`,
  `clock_nanosleep`, `mlockall`)
- **syslog** (libc `syslog()`), with **rsyslog** and **logrotate** as system services
- Servo output is plain file I/O to `/sys/class/pwm/...`. No library.

Discuss with me whether capture uses raw V4L2 (`ioctl` + `mmap` buffers, full control of
timestamps) or `cv::VideoCapture` with the V4L2 backend (less code). I lean to raw V4L2
for learning value and timestamp control, but I want the trade-off explained.

---

## 8. Servo layer (PWM through sysfs)

- Hardware PWM on GPIO12/13 is enabled with a **device-tree overlay** in the Pi's
  `config.txt`. Then the kernel exposes it as `/sys/class/pwm/pwmchipN/`.
- Usage pattern: `echo <ch> > export` → `pwmN/period = 20000000` (ns) → `pwmN/duty_cycle = <pulse ns>` → `pwmN/enable = 1`.
- The Pi 5 has hardware PWM on GPIO12/13; that is not in question. But its GPIOs come from the
  **RP1** chip, and most tutorials are for the Pi 4, so the exact `config.txt` overlay line and
  the `pwmchipN` number (e.g. `pwmchip0` vs `pwmchip2`, depending on kernel version) may differ.
  **Verify on the board** (e.g.
  `ls /sys/class/pwm`, `cat /sys/kernel/debug/pwm` if debugfs is mounted,
  `pinctrl get 12,13` if the tool exists) before hard-coding anything. Explain what you
  find.
- Keep the PWM file descriptors open and write with `write()`/`pwrite()` (not
  open/close per write) so the real-time loop stays cheap.
- Angle ↔ pulse: linear map using the **calibrated** min/max pulse per axis; clamp.

---

## 9. Logging: standard Linux syslog (lecturer's requirement)

The lecturer's note: don't build a logging thread; use the standard Linux logging service.

### Concepts (I'm new to these, so explain them if I ask)
- **syslog** is the standard Linux logging system. A program calls `syslog()` (libc), which
  sends the message to the Unix socket **`/dev/log`** and returns. It doesn't open files.
- A **syslog daemon** listens on `/dev/log`, adds timestamp and program name, and writes
  messages to files according to rules. Each message has a **severity**
  (`LOG_EMERG … LOG_ERR, LOG_WARNING, LOG_NOTICE, LOG_INFO, LOG_DEBUG`) and a **facility**
  (`kern`, `daemon`, … and `local0`–`local7` free for our own use).
- **rsyslog** and **syslog-ng** are two competing syslog daemons that do the same job.
  We chose **rsyslog**: it's the most common (default on Debian/Ubuntu/RHEL) and its config
  is simple. BusyBox's tiny `syslogd`, which the image may already have, is replaced by it.
- **logrotate** keeps log files from growing forever: when a file hits a limit it
  renames, compresses, and deletes the oldest copies. It is **not** a daemon. It runs once
  and exits, so **cron** (BusyBox `crond`) must run it periodically. This matters because
  `/var/log` on Buildroot is usually in RAM (tmpfs).

### Our design
```
our program ─syslog()─► /dev/log ─► rsyslogd ─► /var/log/tracker.log   (local0: states, errors)
                                              └► /var/log/timing.csv    (local1: per-frame timing)
                         crond (hourly) ─► logrotate: 1 MB × 5 files, gzip
```
- `openlog("facetracker", LOG_PID, LOG_LOCAL0);`
- State changes and errors: `syslog(LOG_INFO | LOG_WARNING | LOG_ERR, ...)` on `local0`.
- Timing samples (one CSV line per frame: capture time, detection time, command time,
  latency): `syslog(LOG_LOCAL1 | LOG_INFO, "...")`. rsyslog writes them with a template
  that outputs **only the message**, so the file is plain CSV.
- **Real-time rule:** `syslog()` writes to a socket and **can block** if the daemon falls
  behind. So the **Control thread never calls `syslog()` inside its 20 ms loop** (only on
  a fault). Control publishes its timestamps; **Vision** logs the timing (~10–15 msg/s).
- Config files go in the rootfs overlay: `/etc/rsyslog.d/facetracker.conf` (or the main
  `rsyslog.conf`, depending on how Buildroot installs it) and `/etc/logrotate.d/facetracker`,
  plus a cron entry for logrotate.
- Verify on the Pi that rsyslog starts at boot, `/dev/log` exists, and nothing else (BusyBox
  syslogd) is competing for it.

---

## 10. Build and deploy workflow

### Phase A: Platform image (Buildroot), built once and changed rarely
1. Inspect the lecturer's image config first: init system (the first program the kernel
   starts, which starts all services: BusyBox init with `/etc/init.d/S??*` scripts, or
   systemd; it decides how we load `uvcvideo`, start rsyslog/crond, and auto-start our app),
   device manager (mdev/udev/none), existing packages, rootfs size, how `config.txt` and
   the overlay are handled. **Report to me before changing anything.**
2. Add packages (exact Kconfig symbols must be checked in `make menuconfig`; explain each one to me):
   - `opencv4` with the modules: core, imgproc, imgcodecs (if needed for JPEG), dnn, objdetect (+ V4L support if we use VideoCapture)
   - `libv4l` (+ utils → `v4l2-ctl`, JPEG support)
   - `rsyslog`, `logrotate` (BusyBox `crond` and `dropbear` are already in the image)
   - test tools: `stress-ng` (jitter test under load); suggested: `rt-tests` (`cyclictest`)
   - SSH already works on the image (dropbear); keep it
3. Kernel/boot: `uvcvideo` (already a module); load it at boot by adding it to the list read
   by the existing `S11modules` script (via the rootfs overlay, so it's part of the product);
   PWM overlay for GPIO12/13 in `config.txt`.
4. Raise rootfs size (OpenCV is big): ~**512 MB**.
5. Use a **BR2_EXTERNAL** tree for everything that's ours (rootfs overlay, config fragments,
   later the app package), so we don't scatter changes inside Buildroot. Explain
   BR2_EXTERNAL to me before setting it up.
6. `make` → flash the SD card (**I** run the `dd`/flash step; you give me the exact command
   and how to double-check the target device).

### Phase B: App development (fast loop)
- Cross-compile on the PC with **Buildroot's own toolchain** (`output/host/`; CMake toolchain
  file at `output/host/share/buildroot/toolchainfile.cmake`), so the app links against the
  exact same OpenCV and libc as the image.
- Copy only the binary (and model/config) to the Pi with `scp` and run it over SSH. No reflash per change.
- **Unit tests run natively on the PC** (PID, clamping, angle↔pulse mapping, state machine,
  target selection), with no hardware. Design these modules so they don't depend on
  V4L2/sysfs (pass interfaces/plain data in).

### Phase C: Product image
- Turn the app into a **Buildroot package** in the BR2_EXTERNAL tree (CMake package), install
  the model file, and add an **init script** so it starts at boot (NFR-03 ≤ 30 s).

### Layout (agreed, see D-016 → D-018)
GitHub: `git@github.com:omergez1/Real-Time-Face-Tracking-Camera.git` (public). The repo contains
**everything**, Buildroot included, so clone + `make` builds the product image.
```
final-project/                # git repo
├── CLAUDE.md
├── rpi-buildroot-2026.08/    # lecturer's Buildroot (only config changes, C-01); output/ dl/ ignored
├── docs/decisions.md
├── app/                      # C++ source, CMakeLists.txt
│   ├── src/ (capture, vision, control, servo, statemachine, pid, logging, main)
│   ├── tests/                # native unit tests
│   └── models/face_detection_yunet_2023mar.onnx
└── br2-external/             # BR2_EXTERNAL tree
    ├── external.desc, Config.in, external.mk
    ├── configs/              # defconfig / fragments
    ├── board/rootfs-overlay/ # init scripts, rsyslog/logrotate config, cron
    └── package/face-tracker/ # Phase C
```

---

## 11. Development plan (stages, each ends with a test on real hardware)

| # | Stage | Content | Done when |
|---|---|---|---|
| 1 | Bring-up | Packages, camera driver at boot, PWM overlay, rsyslog/logrotate/cron | Image boots; `/dev/video0` appears with no manual step; PWM chip visible; `logger test` shows up in `/var/log` |
| 2 | Servos | Servo layer (sysfs PWM), calibration of each axis, mechanical assembly | Both servos move to commanded angles within calibrated limits; limits recorded |
| 3 | Vision | V4L2 capture, YuNet face detection | Faces detected live at 0.5–2 m; fps and detection time measured |
| 4 | Tracking | Real-time Control thread, PID tuning | Camera follows a moving face; FR-10/11/12 measured |
| 5 | Search | Search pattern and full state machine | Finds a face from any direction; sweep ≤ 10 s; returns to Search after 2 s lost |
| 6 | Integration | Timing logs via syslog, start at boot (package + init script) | Power-on → running ≤ 30 s; timing CSV produced |
| 7 | Verification | System tests against every requirement, report, demo | All requirements checked (section 13) |

At the end of each stage: an integration test on the real hardware (the new part together with the earlier ones), a decision-log update, and understanding questions for me.

---

## 12. Decision log format (`docs/decisions.md`)

```
## D-007: Control thread never calls syslog()
Date: 2026-12-28 · Stage: 4
Context: syslog() sends to /dev/log and can block if rsyslogd is slow.
Options: (a) log from Control  (b) Control publishes timestamps, Vision logs  (c) lock-free ring buffer + reader
Decision: (b)
Why: keeps the 20 ms real-time loop free of blocking I/O with almost no extra code.
Consequences: timing lines are written one frame late; acceptable.
```

Decisions already made (record them as D-001… in the first session):
YuNet only (Haar is fallback); USB UVC camera instead of Camera Module 3 (flexible cable;
standard driver); MG90S metal gears (vs SG90 plastic); separate servo supply + 470 µF;
hardware PWM through sysfs (no custom driver); 3 threads with newest-frame-only handoff;
PID on new offsets only + 50 Hz interpolation; P-first tuning; ±10% dead zone; 8-position
snake search with ~0.2 s settle; keep-current-target-else-largest; syslog + rsyslog +
logrotate instead of a logger thread; p99 for timing requirements; V-model verification.

---

## 13. Verification (V-model)

- **Unit tests** (PC): PID, clamping, angle↔pulse, state machine transitions, target selection. These check the detailed design.
- **Integration tests** (end of every stage, real hardware). These check the architecture.
- **System tests**: the full system against every requirement. These check the requirements.
- Methods: **Inspection, Demonstration, Test**.

| Requirement | How it's measured |
|---|---|
| Frame rate, latency (FR-10, FR-11) | Timing log (`timing.csv`), 60 s of tracking; report p99 and max |
| Control-loop jitter (FR-12) | 10 min with all cores loaded (`stress-ng`); log the actual period; p99 and max |
| Detection distance (NFR-01) | Printed face photo at measured distances |
| Search sweep, boot time (NFR-02, NFR-03) | syslog timestamps |

Timestamps: always `CLOCK_MONOTONIC`. Latency = command written − frame capture time
(use the V4L2 buffer timestamp if it's monotonic. Check and explain).

---

## 14. Known risks

- OpenCV DNN too slow at 640×480 → run detection at a smaller input size or crop; measure first.
- Servo jitter or brown-outs → capacitor, shared ground, short power wires, check the supply.
- Real-time loop disturbed by load → `SCHED_FIFO`, `mlockall`, no blocking I/O in the loop; measure with stress-ng.
- Camera USB cable pulling on the bracket → route the cable with slack, test the full range.
- Pi 5 PWM differences from Pi 4 → verify the overlay/pwmchip early (stage 1).
- Rootfs too small / long build → raise size early; avoid unnecessary `make clean`.

---

## 15. Glossary (short)

- **UVC:** USB Video Class, the standard USB webcam protocol; driver `uvcvideo`.
- **V4L2:** Video4Linux2, the kernel's video API (`/dev/videoN`, `ioctl`).
- **sysfs PWM:** the kernel's file interface to PWM hardware, `/sys/class/pwm`.
- **SCHED_FIFO:** Linux real-time scheduling policy; a higher priority always runs first.
- **p99:** the value that 99% of samples are below.
- **BR2_EXTERNAL:** a Buildroot mechanism for keeping your own packages/configs outside the Buildroot tree.
- **Rootfs overlay:** a directory whose files are copied into the image's root filesystem.
- **IBVS:** image-based visual servoing, control using the error measured in the image.
