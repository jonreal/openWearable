# template -- the starting point for a new app: copy this directory and change APP_NAME.
# This file says what the app is made of; the build rules are in ../app.mk, which also
# lists every variable an app may set.

APP_NAME = template

# A72 sources in this directory
APP_CPU_SRC = format.c uiloop.c cpuloop.c nnloop.c dsploop.c

# PRU and R5F hook sources
APP_PRU_SRC = pruloop.c
APP_R5F_SRC = r5floop.c

# Drivers from library/common/src linked into the R5F firmware,
# e.g. R5F_DRIVERS = mcspi_j721e.c gpio_j721e.c
R5F_DRIVERS =

# The memory layout is this directory's PRU0_j721e.cmd, PRU1_j721e.cmd and R5F0_j721e.ld
# together with state.h; to use other linker scripts set PRU0_CMD, PRU1_CMD or R5F0_LD.

include ../app.mk
