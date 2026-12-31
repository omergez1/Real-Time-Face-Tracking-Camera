# br2-external/: our Buildroot additions (BR2_EXTERNAL tree "FACETRACKER")

Everything we added to the course's Buildroot is in this folder: the configuration, our app
package, its start script and the files copied into the root filesystem. The Buildroot tree itself
(`rpi-buildroot-2026.08/`) only has configuration changes (course rule C-01, decision D-017).

Buildroot uses this folder through `BR2_EXTERNAL=<this folder>`; the top-level `Makefile` always
passes it. `external.desc` gives the tree its name, so Buildroot defines
`$(BR2_EXTERNAL_FACETRACKER_PATH)`. The defconfig uses that variable instead of `/home/...` paths, so
the build works wherever the repo is cloned.

## Contents

| Path | What |
|---|---|
| `external.desc` | the tree's name (`FACETRACKER`) |
| `Config.in` | adds our packages to `make menuconfig` (under *External options*) |
| `external.mk` | includes our packages' `.mk` files |
| `configs/facetracker_rpi5_defconfig` | **the product configuration**: the lecturer's Pi 5 setup + our packages and options |
| `package/face-tracker/` | **our app as a Buildroot CMake package** + the start script `S90facetracker` |
| `board/config.txt` | the Pi's boot config, with the PWM overlay for GPIO12/13 |
| `board/rootfs-overlay/` | files copied into the image's root filesystem (below) |

## What the defconfig adds to the lecturer's configuration

- **Packages:** OpenCV 4 (with dnn, objdetect, imgproc, imgcodecs), libv4l + v4l-utils, rsyslog,
  logrotate, rt-tests, stress-ng, nano, and our `face-tracker`.
- **Root filesystem** raised to 512 MB (OpenCV is big).
- **Our `config.txt`** and our rootfs overlay (next to the lecturer's overlay).

## `package/face-tracker/` (D-055 … D-058)

- `Config.in`: the menu entry. It depends on OpenCV 4 and a C++/thread toolchain, and switches on
  the four OpenCV modules the program needs.
- `face-tracker.mk`: `SITE_METHOD = local` builds from the repo's `app/` folder, and
  `$(eval $(cmake-package))` does configure → build → install with Buildroot's toolchain. The
  install puts the programs in `/usr/bin` and the model in `/usr/share/facetracker/`.
- `S90facetracker`: the start script (BusyBox init runs it last at boot).
  - It runs a small restart loop: if the program exits with code 0 (stopped by a signal), there's
    no restart. Any other exit (a fault, a crash) gives a warning, a 5 s pause, and a new start.
  - `stop` kills the loop first, then sends SIGTERM to the program and waits for its clean
    shutdown (PWM off).

After a change in `app/`, Buildroot doesn't notice it by itself: run `make face-tracker-rebuild`,
then `make`.

## `board/rootfs-overlay/`

| File in the image | Why |
|---|---|
| `/etc/modules-load.d/camera.conf` | loads `uvcvideo` at boot (read by `S11modules`) → `/dev/video0` |
| `/etc/facetracker.conf` | the product settings: servo calibration, detector (D-033, D-040) |
| `/etc/rsyslog.d/facetracker.conf` | `local0` → `/var/log/tracker.log` (events), `local1` → `/var/log/timing.csv` (only the message: plain CSV), warnings and errors also to the serial console (D-059) |
| `/etc/logrotate.conf`, `/etc/logrotate.d/facetracker` | rotate the logs at 1 MB × 5 files, gzip (`/var/log` is in RAM) |
| `/etc/cron/crontabs/root` | runs logrotate every hour (BusyBox `crond`) |

## Changing the configuration

```sh
make menuconfig          # (from the repo root) change something
make savedefconfig       # saves it into configs/facetracker_rpi5_defconfig (never inside Buildroot)
make                     # rebuild the image (adding packages works incrementally;
                         #  removing a package needs a clean build)
```
