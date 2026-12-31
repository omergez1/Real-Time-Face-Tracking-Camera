# Included by Buildroot's main Makefile.
# Pulls in the .mk files of our own packages (package/face-tracker, D-055).
include $(sort $(wildcard $(BR2_EXTERNAL_FACETRACKER_PATH)/package/*/*.mk))
