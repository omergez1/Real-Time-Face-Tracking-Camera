# Real-Time Face Tracking Camera (Raspberry Pi 5, Buildroot)

A pan/tilt camera that finds a person and keeps their face in the centre of the image. On
power-up it **searches** its surroundings by moving two servos through 8 positions. When it
**detects** a face, it **tracks** it with a real-time control loop. If the face is gone for
2 s, it searches again.

Everything runs on a custom **Buildroot** Linux image for the Raspberry Pi 5:
- **C++17** for the program;
- **OpenCV 4 with the YuNet face detector** for vision;
- **raw V4L2** for the USB camera;
- **hardware PWM through sysfs** for the servos.

There is no cloud and no custom kernel driver.

Embedded Linux Bootcamp final project, Omer Gez (lecturer: Allon Herman).

## How it works

```
USB webcam ─► uvcvideo/V4L2 ─► [Capture thread] ─frame─► [Vision thread] ─command─► [Control thread] ─► PWM sysfs ─► servos
                                 newest frame only         YuNet + state machine      SCHED_FIFO, every 20 ms
```

- **Capture** takes the newest camera frame (25 fps, 640×480 YUYV) and passes it on. Old frames
  are dropped, never queued.
- **Vision** finds faces with YuNet (at 320×240, about 9 ms per frame), picks the target and runs
  the state machine (Search → Detect → Track → Lost). It sends Control either a pixel offset
  (Track) or an absolute angle (Search).
- **Control** is a real-time thread (`SCHED_FIFO`, `mlockall`, `clock_nanosleep`) that runs every
  20 ms. It converts the offset into an angle correction (P-control with latency compensation),
  limits the speed and the range, and writes the servo pulse widths.
- **Logging** goes through syslog: events go to `/var/log/tracker.log`, and one CSV line per
  frame (timing) goes to `/var/log/timing.csv`. rsyslog, logrotate and cron run as system services.

## Measured results (details in [docs/verification.md](docs/verification.md))

| Requirement | Result |
|---|---|
| ≥ 10 frames/s while tracking (FR-10) | 25 fps (every camera frame) |
| Servo command ≤ 150 ms after capture (FR-11) | p99 58.3 ms on the final image |
| Control loop every 20 ms (FR-12) | p99 20.014 ms, 0 overruns in 10 min with all 4 cores at 100 % |
| Face detected at 0.5–2 m (NFR-01) | from ~0.5 m to 3.5 m, also against a bright window |
| Full search sweep ≤ 10 s (NFR-02) | 5.7 s |
| Running ≤ 30 s after power-on (NFR-03) | 23 s |

## Build the SD-card image

You need a Linux PC with Buildroot's usual host packages (gcc, make, rsync, …). From the repo root:

```sh
make BR2_JLEVEL=4        # first build ~1 h; result: rpi-buildroot-2026.08/output/images/sdcard.img
```

The top-level [Makefile](Makefile) loads our product defconfig
(`br2-external/configs/facetracker_rpi5_defconfig`) with our BR2_EXTERNAL tree. Any other target goes
straight to Buildroot, for example `make menuconfig`. After a configuration change, run `make savedefconfig`
to save it back into `br2-external/`.

**Flash** (check the device name with `lsblk` before and after inserting the card: `dd` overwrites
the whole device):

```sh
sudo umount /dev/sdX?*
sudo dd if=rpi-buildroot-2026.08/output/images/sdcard.img of=/dev/sdX bs=4M conv=fsync status=progress
```

## Hardware

| Part | Connection |
|---|---|
| Raspberry Pi 5 (4 GB) | official 27 W USB-C supply |
| USB UVC webcam (640×480) | any USB port → `/dev/video0` |
| 2× MG90S servos on a pan/tilt bracket | pan signal → GPIO12 (pin 32), tilt signal → GPIO13 (pin 33) |
| Separate 5 V 3 A supply for the servos | + 470 µF capacitor across 5 V/GND; servo GND ↔ Pi GND (pin 34). The servo 5 V is **not** connected to the Pi. |

## Using the device

- **It starts by itself at boot** (`/etc/init.d/S90facetracker`). After a fault (for example, the
  camera was unplugged), it restarts after 5 s.
- Stop/start by hand: `/etc/init.d/S90facetracker stop | start | restart`.
- Follow the log live: `tail -f /var/log/tracker.log`. Warnings and errors also appear on the serial
  console (115200 baud).
- Settings (servo calibration, detector): `/etc/facetracker.conf` (edit with `nano`, then `restart`).
  A wrong value stops the program with an error that names the line, before any servo moves.
- Service tools in `/usr/bin`: `servo_test` (calibrate an axis), `control_test` (control-loop
  timing), `detect_test` (live detection), `capture_test` (camera check). See [app/README.md](app/README.md).
- Wi-Fi is not configured in the image on purpose (no passwords in a public repo): set it up once
  with `wpa_passphrase "<ssid>" "<password>" > /etc/wpa_supplicant.conf`, then `ifdown wlan0; ifup wlan0`.
  SSH: `ssh root@<ip>` (dropbear).

## Repository layout

| Folder | What | README |
|---|---|---|
| `app/` | the C++ program, the test tools, the unit tests, the YuNet model | [app/README.md](app/README.md) |
| `br2-external/` | everything we added to Buildroot: defconfig, app package, start script, rootfs overlay, `config.txt` | [br2-external/README.md](br2-external/README.md) |
| `docs/` | decision log (D-001…D-060) and verification results | [docs/README.md](docs/README.md) |
| `rpi-buildroot-2026.08/` | the course's Buildroot tree (only configuration changes) | |
| `Makefile` | entry point: `make` builds the image | |

## Buildroot changes as a patch

The base is the course's `rpi-buildroot-2026.08` tarball, which is the first commit of this repo,
`23c32637`. **[`facetracker.patch`](facetracker.patch)** contains all our changes against it: the
configuration in `rpi-buildroot-2026.08/` (including the course's earlier i2c and dropbear exercise
changes, because they are part of the image we run), our `br2-external/` tree, the top-level
`Makefile`, and the program's source code `app/` (D-043, D-060). It was made with:

```sh
git diff 23c32637 HEAD -- rpi-buildroot-2026.08 br2-external Makefile app \
    ':(exclude)app/models' ':(exclude)*.gitkeep' > facetracker.patch
```

To build from the tarball:

```sh
mkdir product && cd product
tar -xf rpi-buildroot-2026.08.tar.gz         # → rpi-buildroot-2026.08/
patch -p1 < facetracker.patch                 # adds br2-external/, app/, Makefile next to it
mkdir -p app/models                           # the one binary file a text patch can't contain:
cp <this repo>/app/models/face_detection_yunet_2023mar.onnx app/models/
make BR2_JLEVEL=4
```

The YuNet model can also be downloaded from the OpenCV model zoo
(`face_detection_yunet_2023mar.onnx`).

## Known limitations

- A loss of the servo power supply is not detected: the servos give no feedback. Planned fix: a
  voltage divider from the servo supply to a GPIO.
- The pan can swing 2–3 times after a large first correction (servo lag). To analyse after the submission.
- "Same target" with several faces is geometric continuity only (no face recognition).
