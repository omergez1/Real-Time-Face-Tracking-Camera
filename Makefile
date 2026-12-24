# Top-level Makefile: the product's entry point.
# Clone the repo, run `make`, and get rpi-buildroot-2026.08/output/images/sdcard.img.
# This file only drives Buildroot. The real configuration lives in br2-external/ (D-017).

BUILDROOT_DIR := $(CURDIR)/rpi-buildroot-2026.08
EXTERNAL_DIR  := $(CURDIR)/br2-external
DEFCONFIG     := facetracker_rpi5_defconfig

# Run Buildroot's make inside its own folder, always with our external tree.
BR_MAKE := $(MAKE) -C $(BUILDROOT_DIR) BR2_EXTERNAL=$(EXTERNAL_DIR)

.PHONY: all savedefconfig

# Default target: build the complete SD-card image.
all: $(BUILDROOT_DIR)/.config
	$(BR_MAKE)

# Load our defconfig only when there is no .config yet (fresh clone), decision (a).
# An existing .config is kept, so menuconfig changes survive until savedefconfig.
$(BUILDROOT_DIR)/.config:
	$(BR_MAKE) $(DEFCONFIG)

# Always save into our tree. Never trust BR2_DEFCONFIG inside .config (D-017).
savedefconfig:
	$(BR_MAKE) savedefconfig BR2_DEFCONFIG=$(EXTERNAL_DIR)/configs/$(DEFCONFIG)

# Stop the catch-all below from trying to "rebuild" this Makefile itself.
Makefile: ;

# Anything else (menuconfig, linux-menuconfig, help, ...) goes straight to Buildroot.
%:
	$(BR_MAKE) $@
