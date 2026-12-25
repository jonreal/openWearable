# gesture -- EMG gesture recognition across the cores: R5F samples (or replays) eight EMG
# channels, a C66x core extracts envelopes, a transformer on the C7x picks the gesture.
# This file says what the app is made of; the build rules are in ../app.mk, which also
# lists every variable an app may set.

APP_NAME = gesture

APP_CPU_SRC = format.c uiloop.c cpuloop.c nnloop.c dsploop.c

include ../app.mk
