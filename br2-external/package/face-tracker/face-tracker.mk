################################################################################
#
# face-tracker
#
################################################################################

# Our own application, built from the repo's app/ folder (D-055).
# After a change in app/: `make face-tracker-rebuild`, then `make` for the image.
FACE_TRACKER_VERSION = 1.0
FACE_TRACKER_SITE = $(BR2_EXTERNAL_FACETRACKER_PATH)/../app
FACE_TRACKER_SITE_METHOD = local

# Don't copy our PC build folders into Buildroot's build directory.
FACE_TRACKER_OVERRIDE_SRCDIR_RSYNC_EXCLUSIONS = --exclude /build --exclude /build-pi

FACE_TRACKER_DEPENDENCIES = opencv4

# Buildroot's cmake-package already passes -DCMAKE_INSTALL_PREFIX=/usr,
# -DBUILD_TESTING=OFF (no unit tests on the target) and its toolchain file.
# The install rules in app/CMakeLists.txt (D-056) put the programs in /usr/bin
# and the model in /usr/share/facetracker/.

$(eval $(cmake-package))
