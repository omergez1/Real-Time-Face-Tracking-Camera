# Verification (system tests)

The requirements, how each one was checked, and the result.
Methods (V-model): **T** = Test (measured), **D** = Demonstration (shown working), **I** = Inspection
(code, logs or configuration read).

Timing requirements are judged on **p99** (max is reported too): Linux is soft real-time.

**Round 1** (2026-12-31): development build (cross-compiled, copied to the Pi, started over SSH).
**Round 2** (Stage 7): the same tests repeated on the final image (Buildroot package, started at boot).

## Requirements

### Functional: "The system shall…"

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

| ID | Requirement | Level | Reason |
|---|---|---|---|
| NFR-01 | Frontal face detected at 0.5–2 m in indoor lighting | SHALL | A face is ~50 px wide at 2 m; too small beyond ~3 m |
| NFR-02 | One full search sweep ≤ 10 s | SHALL | ~8 positions × ~1 s (move, settle, detect) |
| NFR-03 | Running ≤ 30 s after power-on | SHOULD | A standalone device should be ready soon after plug-in |

FR-02: 180° and 90°–120° were the values planned before the hardware was assembled. Calibration set the
real limits to 170° of pan (−85…+85°) and 75° of tilt (−30…+45°); the sweep covers that range.

## Summary

| ID | Requirement | Method | Round 1 result | Pass |
|---|---|---|---|---|
| FR-12 | Control loop every 20 ms | T | p99 20.014 ms, max 20.127 ms, 0 overruns in 10 min under full CPU load; **round 2 (final image): p99 20.011, max 20.083 ms, 0 overruns** | ✅ |
| FR-01 | Capture 640×480 frames | T | 300/300 frames received with `capture_test`, 0 lost, 0 corrupted; the program's start line in the log shows `camera 640x480 YUYV 25 fps` | ✅ |
| FR-02 | Sweep the calibrated range | I | Positions pan ±19/±57°, tilt −9.5/+24.5° with a 56°×41° view cover pan −85…+85°, tilt −30…+45° (the calibrated limits) | ✅ |
| FR-03 | Settle before analysing a search frame | I + T | Code: frames captured before "arrived + 0.2 s" are ignored; log: ~0.7 s per position | ✅ |
| FR-04 | Detect faces in the frames | T | YuNet at 320×240, about 9 ms per frame; distances and scores: see NFR-01 | ✅ |
| FR-05 | Largest face, then stay on the same target | T (unit) + D | Unit tests pass. Live with two people: the larger face was picked; the target was kept in one run, but **switched to the other person** in another, after 4 missed frames (see below) | ⚠️ partly |
| FR-06 | Keep the face centred | D | Target found in 1430/1430 tracking frames; inside the dead zone 80 % of the time while walking | ✅ |
| FR-08 | Per-frame timing via syslog | I | `/var/log/timing.csv`, one CSV line per frame (1502 lines in 60 s) | ✅ |
| FR-10 | ≥ 10 frames/s in Track | T | 25.0 frames/s (every camera frame), worst second 24; round 2: 25.0 | ✅ |
| FR-11 | Command ≤ 150 ms after capture | T | p99 44.5 ms, max 44.8 ms; round 2: p99 58.3, max 58.8 ms | ✅ |
| FR-12 | Control loop every 20 ms (in the real program) | T | p99 19.999 ms, max 20.019 ms, 0 overruns while tracking | ✅ |
| FR-07 | Search after 2 s without a face | T | Lost → Search 2.0 s after the last sighting (several runs) | ✅ |
| FR-09 | State changes and errors via syslog | I | Every Search/Detect/Track/Lost change in `/var/log/tracker.log`; errors: see the fault tests | ✅ |
| NFR-01 | Frontal face at 0.5–2 m | T | Found in every frame at ~0.5 m (114–159 px) and in every sampled frame from ~1.2 m to 3.5 m (backlit) | ✅ |
| NFR-02 | One full sweep ≤ 10 s | T | 5.7 s for all 8 positions (syslog timestamps) | ✅ |
| NFR-03 | Running ≤ 30 s after power-on | T | Final image: first camera move 23.0–23.2 s after power-on (log + stopwatch, 2 boots) | ✅ |

## Test details

### FR-12: control-loop period under load
- Setup: `stress-ng --cpu 4 --timeout 610s` (all 4 cores at 100 %), then `control_test 600 hold`
  (the real `runControlLoop()`, SCHED_FIFO 80, `mlockall`, `clock_nanosleep` TIMER_ABSTIME).
  Every tick's period is recorded.
- Result: 30 005 ticks, 0 overruns, 0 PWM write errors.
  Period min 19.881, avg 20.000, **p99 20.014**, max 20.127 ms.
  Wake-up delay avg 5 µs, p99 21 µs, max 139 µs.
- Round 2 (final image, `/usr/bin/control_test` built by Buildroot, tracker stopped with
  `S90facetracker stop`): 30 002 ticks, 0 overruns, 0 PWM write errors. Period min 19.918, avg 20.000,
  **p99 20.011**, max 20.083 ms. Wake-up delay avg 5 µs, p99 16 µs, max 87 µs.

### NFR-01: detection distance
- Setup: the camera held still at pan 0°/tilt 0°; `detect_test 320 1500 0.8` (YuNet at 320×240,
  threshold 0.8, as in the product); Omer (own face, looking at the camera) at steps of increasing
  distance, ~10 s each. The farthest point was 3.5 m (Omer), in front of a bright window. `stress-ng` was still running for the
  first part, so the detection *times* of this run are not used (see FR-10/11).
- Result: a face in 700 of the first ~710 processed frames (all sampled frames while Omer was in view).

| Approx. distance | Face width (in 640×480) | Score |
|---|---|---|
| ~1.2 m | 80–89 px | 0.87–0.91 |
| ~1.5 m | 64–66 px | 0.89–0.90 |
| ~2.3 m | 43 px | 0.85–0.87 |
| ~2.8 m | 34–37 px | 0.86–0.89 |
| **3.5 m** (measured), backlit by a window | 27–30 px | 0.85–0.88 |

Distances other than 3.5 m are estimated from the face width (width ∝ 1/distance, scaled to the
3.5 m point), so they are approximate.

### FR-06, FR-08, FR-10, FR-11, FR-12: 60 s of live tracking
- Setup: `facetracker` (no extra load); Omer ~0.5 m from the camera for ~20 s, then walking slowly
  from side to side at ~1.5–3 m, crouching once, standing still at the end. Analysed from `timing.csv`.
- Result: 1430 frames in Track over 57.2 s = 25.0 frames/s; target found in all of them.
  Latency (capture → servo command, 1429 commands): avg 42.1, p99 44.5, max 44.8 ms.
  Detection avg 9.2, p99 9.7 ms. Control period p99 19.999, max 20.019 ms, 0 overruns.
  Face inside the dead zone (±64/±48 px) in 80 % of the frames. Face width 114–159 px at ~0.5 m,
  36–55 px at the far end of the walk.
- Where the latency goes: ~24 ms USB transfer of the frame, ~9 ms detection, 0–20 ms waiting for the
  next control tick.

- Round 2 (final image, started with `/etc/init.d/S90facetracker start`, 60 s): 1439 frames in
  Track/Lost over 57.5 s = 25.0 frames/s; target found in 97 %. Latency avg 39.8, **p99 58.3**, max 58.8 ms.
  Detection avg 9.2, p99 11.0 ms. Control period p99 20.025, max 20.042 ms, 0 overruns.
- Why the latency differs between runs and within a run: frames come about every 40 ms and Control ticks
  every 20 ms, from two different clocks (the camera's and the Pi's). Where a frame lands between two ticks
  is set by chance at start-up and then drifts slowly (~0.06 ms per second in our logs). A frame that is
  ready just before a tick waits almost nothing; one that just misses it waits for the next one, up to
  20 ms more. In round 2 the latency was mostly 35–38 ms, with jumps to 57–58 ms for frames that just missed
  a tick (mostly 20–30 s into the run); that is the p99 of 58.3 ms. The worst case is still far below 150 ms.
  (Corrected 2026-12-31: an earlier version said the wait is constant within a run.)

### FR-05 / FR-07: re-finding a target after a short miss (D-054 check)
- Setup: `facetracker` 60 s; Omer hides his face ~1 s and takes one step sideways, several times.
- Result: re-found after 0.9–1.5 s with jumps of up to 5.0 face widths (refused before D-054);
  0 frames with a visible face refused; with no face for 2 s, Lost → Search exactly 2.0 s after the
  last sighting.

### NFR-02, FR-02, FR-03, FR-07: search (from the D-054 runs' syslog)
- Sweep: position 1 at 00:12:20.075, position 1 again at 00:12:25.755 → **5.7 s** for 8 positions
  (~0.71 s each: move, 0.2 s settle, 3 analysed frames).
- Lost → Search: Lost at 00:16:22.498 (0.2 s after the last sighting), Search at 00:16:24.298 → 2.0 s.
- Search starts again from the position nearest to where the camera is ("Search: position 7/8
  (target lost for 2 s)").

### FR-05: several faces
- Unit tests (`test_target_selector`): the largest face is chosen without a target; with a target the
  nearest face within the jump limit is kept, even when a bigger face is visible; the limit grows
  while the target is missing (D-051, D-054).
- 2026-12-29 run 6 (before D-051/D-054): with a second person in view the camera stayed on Omer, and
  followed the other person only after he stepped in front of Omer (Omer's face hidden).
- 2026-12-31: a face photo on a phone screen as the second face was **never detected** (always
  1 face). A phone face is ~3–4 cm wide: at 1.5 m that is ~15 px in the image, ~7 px in YuNet's
  320×240 input, far below the ~27 px smallest face seen working; closer, glare likely stopped it.
- 2026-12-31, live with a second person (final image; the recorded runs used a test build that also saves
  pictures). Distances are approximate.
  - Run A (40 s): two faces visible at the pick; the larger one (~1.5 m against ~2.5 m) was picked and kept
    until that person turned away (observed; the log can't tell who a face belongs to). Then no face was
    found for 2 s, so it went back to Search (FR-07).
  - Recorded run (20 s): only one face was detected at the pick, so that person became the target. The camera
    turned towards them, the picture blurred, and no face was found in 4 frames. The next face found belonged
    to the **other person**, 166 px away and inside the grown limit (~217 px), so the target switched.
  - Another 20 s run (no pictures) probably also switched: for 3 frames only face(s) outside the limit were
    found and refused, then the limit had grown enough and a face 127 px away was accepted (width 47 -> 77 px).
- One person, room light off, 3 recorded starts of 12 s: in both starts where the face was near the edge, it
  was lost within 0.25 s of the pick (2 and 6 frames) while the camera turned, and found again. In the start
  where it was near the centre, it was not lost during the first second.
- All logs together (24 starts, before these 3): the face was lost for 3 or more frames in a row within 1 s in
  6 of 12 starts near the edge, and in 4 of 12 other starts. In some older runs the person was moving or
  hiding on purpose, so these numbers only show a tendency.
- Causes:
  1. Motion blur: the camera turns up to 100°/s, and the pictures taken during the turn are blurred. Low light
     probably makes it worse (the camera also dropped from 25 to ~20 frames/s in two of the dark starts).
  2. The target's last position is kept in image pixels and is not corrected for the camera's own turn. So
     during a turn the right face can be refused as "too far" (seen in the pictures), and another person's
     face can be nearer to the old position.
- **Known limitation**, not fixed in this version. Planned, one at a time with the same recording: correct the
  last position with the angle history (D-050), let the limit grow later, turn more slowly, better light.

### Faults and shutdown (Fault state, FR-09)
Expected for every fault: a `LOG_ERR` line in `/var/log/tracker.log` (and on stderr), exit code 1,
PWM disabled. An init fault must happen before the PWM is opened, so the servos never move.

| Test | Result | Exit | PWM after | Pass |
|---|---|---|---|---|
| 7c: model file missing | `fault during init: OpenCV(4.13.0) …: Can't read ONNX file: /root/no_such_model.onnx` | 1 | 0 0 | ✅ |
| 7d-1: `pan.max_angle_deg = abc` | `fault during init: /etc/facetracker.conf: line 17: 'abc' is not a number` | 1 | 0 0 | ✅ |
| 7d-2: `pan.max_angle_deg = 120` (pulse beyond the servo's range) | `fault during init: …: pan: angle limits must be within -90 ... 90` | 1 | 0 0 | ✅ |
| 7a: `kill -TERM` while tracking (how the init script stops it) | `stopped by signal 15 (Terminated)` | 0 | 0 0 | ✅ |
| 7a: `kill -HUP` while tracking (an SSH session dropping) | `stopped by signal 1 (Hangup)` | 0 | 0 0 | ✅ |
| 7b: camera USB cable pulled while tracking | Kernel: `uvcvideo … Failed to resubmit video URB (-19)` (ENODEV); program at once: `fault: capture: camera: VIDIOC_DQBUF: No such device` | 1 | 0 0 | ✅ |

7b: plugged back in, the kernel re-enumerated the camera and devtmpfs created `/dev/video0` and
`/dev/video1` again by itself (~1–3 s). The program does not restart by itself: that is a Stage 6
decision (init script restart loop or inittab `respawn`).

The config file was backed up and restored after 7d (same md5 before and after).
Small improvement for later: 7c shows OpenCV's own message (with the build machine's path); a check
that the file exists before loading would give a clearer "model file not found".

## Known limitations

### Loss of the servo power supply is not detected
- Why: the servos are open-loop from the Pi's side. We write a pulse width, nothing comes back; the
  PWM pin works the same with or without the 5 V supply. "Arrived" in Search is the *commanded* angle
  reaching its target, not a measured position.
- Test 7e (2026-12-31): servo power unplugged at the supply while tracking. **No error or warning was
  logged.** The camera froze, Omer's face left the image → Lost → Search after 2 s; the search then
  "visited" all 8 positions three times (22 s) without the camera moving, because "arrived" only means
  the command reached its target. Stopped with SIGTERM: exit 0, PWM off. In a second run the power was plugged back
  in: the servos jumped straight to the current search position (Omer was out of view, so Vision was
  searching), as expected.
- Effect (expected): while the face is off-centre, the commanded angle
  walks to a calibrated limit; when the power returns, each servo jumps at full speed to the commanded
  angle (inside the limits, so no end stop).
- Planned fix: a voltage divider from the 5 V servo rail to a GPIO (e.g. 10 kΩ / 15 kΩ → 3.0 V; the
  15 kΩ also pulls the pin to 0 V when the supply is gone, so it never floats). Read the pin through
  the GPIO character device every control tick, with debouncing (the 470 µF capacitor makes the rail
  fall over ~80 ms through the servos, passing the undefined zone between ~0.8 and ~2 V). On loss:
  `LOG_WARNING`, freeze the commanded angle; on return: only a small move back, then Search.
  Measuring the voltage itself (brown-outs) would need an ADC, e.g. an ADS1115 on I2C.

### Pan swings after a large first correction (known issue, to analyse after the submission)
- Seen: right after "Track: face found" with the face ~207 px (~19°) off-centre, the pan swung about
  2.5 times (−207 → +132 → −121 → +144 → −89 px) over ~2 s, then settled at −10 px. Smaller swings
  appear after some re-finds (e.g. −129 → +54 px). Normal tracking (small errors) does not swing:
  80 % of the frames inside the dead zone in the 60 s walking run.
- Likely cause: latency compensation (D-050) assumes the camera was at the *commanded* angle when the
  frame was captured, but the servo lags its command. During a fast move (100°/s at the rate limit)
  the face looks further off-centre than it is, so every frame adds too much correction
  (error ≈ speed × lag; ~6° at 60 ms). The frame timestamp (start of frame, ~20 ms before the face rows
  are read) works the other way, so the net lag is unknown.
- How to analyse: log the commanded pan angle per frame; with a still face, find the lag L for which
  commanded(t − L) + dx × 0.09°/px stays constant; then look up the angle history at capture − L.
  Other options: a lower Kp for large errors, or a smaller rate limit.

### NFR-03: power-on → running (final image, 2026-12-31)
- Setup: the final image (Buildroot package + `S90facetracker`, D-055…D-058), SD card already flashed.
  Power cable pulled and plugged back in; Omer timed it with a stopwatch up to the camera's first move.
- Clock: the Pi 5's RTC (`rpi-rtc`, no battery) starts at 0 when power arrives, and the kernel sets the
  system clock from it at boot. So syslog timestamps are seconds since power-on (±1 s, the RTC counts
  whole seconds); the kernel's own clock (dmesg) starts ~11 s later.

| Since power-on | Boot 1 (no Wi-Fi config) | Boot 2 (Wi-Fi configured) |
|---|---|---|
| Kernel starts (RTC read at kernel time 0.22 s) | ~11 s | ~11 s |
| `Run /sbin/init` | ~13.6 s | ~13.9 s |
| Camera driver ready (`Found UVC … webcam`) | ~13.9 s | ~14.2 s |
| **`facetracker: started` / first search move** | **23.15 s** | **23.04 s** |
| Stopwatch (power plug → first move) | – | **~23 s** |

- Where the time goes: ~11 s Pi 5 firmware/bootloader (before Linux, not part of our image), ~2.6–2.9 s
  kernel, ~9 s init scripts (mostly the Wi-Fi driver/firmware and the network script), < 1 s our Init.
- Possible improvement (not needed): start `S90facetracker` before the network scripts (e.g. `S30`); the
  camera doesn't need the network.
