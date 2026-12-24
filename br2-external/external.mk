# Included by Buildroot's main Makefile.
# Pulls in the .mk files of our own packages (none yet; Phase C adds package/face-tracker).
include $(sort $(wildcard $(BR2_EXTERNAL_FACETRACKER_PATH)/package/*/*.mk))
