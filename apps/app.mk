# Build rules shared by every app. An app's own Makefile names the app and its sources,
# then ends with `include ../app.mk`; apps/template/Makefile is the model.
#
# What an app Makefile may set (anything left out takes the default shown):
#
#   APP_NAME      the app's name: the binary in apps/bin and the firmware suffix (required)
#   APP_CPU_SRC   A72 sources in the app directory     (format.c uiloop.c cpuloop.c nnloop.c)
#   APP_PRU_SRC   PRU hook sources                     (pruloop.c)
#   APP_R5F_SRC   R5F hook sources                     (r5floop.c)
#   R5F_DRIVERS   drivers from library/common/src linked into the R5F firmware   (none)
#   PRU0_CMD, PRU1_CMD, R5F0_LD   linker scripts, i.e. the app's memory layout
#                                 (PRU0_$(ARCH).cmd, PRU1_$(ARCH).cmd, R5F0_$(ARCH).ld)
#   ARCH          platform                             (j721e)
#
# An app that needs more adds its own variables or rules after the include.
#
# Targets: `make` builds the A72 binary and the PRU and R5F firmware and installs them;
# `make clean` removes this app's outputs only; `make debug` prints the source lists.

# Colors
RED=\033[2;31m
C1=\033[2;32m
C2=\033[2;34m
RESET=\033[0m

ifndef APP_NAME
$(error APP_NAME is not set: set it in the app Makefile before including app.mk)
endif

# Platform identity: drives the -D<ARCH> define and the PRUx_<ARCH>.cmd / R5F0_<ARCH>.ld linkers
ARCH ?= j721e

# PSSP ICSSG header dir. The PRU subsystem (ICSSG) is shared across K3 devices; in this
# PSSP version the complete header set lives under am64x/ (j721e/ is incomplete), so the
# j721e build uses the am64x headers. Other archs use their own dir.
ifeq ($(ARCH),j721e)
PSSP_ARCH = am64x
else
PSSP_ARCH = $(ARCH)
endif

# openWearable path: the directory above this file
ifndef OW_DIR
OW_DIR := $(abspath $(dir $(lastword $(MAKEFILE_LIST)))/..)
endif

# TI pru software support package
PSSP_DIR ?= /root/pru-software-support-package
CGT_DIR ?= /usr/share/ti/cgt-pru

# Build Directories
BUILD_DIR = ./build
TARGET_DIR = $(OW_DIR)/apps/bin

# Library Directories
LIB_DIR = $(OW_DIR)/library
LIBOWPRU = $(LIB_DIR)/lib/libow_pru.a

# Source Directories
CSRC_DIR = $(OW_DIR)/library/a72/src
PRU_CSRC_DIR = $(OW_DIR)/library/pru/src
R5F_CSRC_DIR = $(OW_DIR)/library/r5f/src
COMMON_CSRC_DIR = $(OW_DIR)/library/common/src
CJSON_DIR = $(OW_DIR)/third_party/cjson

# Main targets (PRU pair + one lockstep R5F core)
TARGET = main
PRU0_TARGET = pru0_main
PRU1_TARGET = pru1_main
R5F0_TARGET = r5f0_main

# Firmware image names -- convention j7-<proc>-<app>-fw.ow (.ow = openWearable)
PRU0_FW = j7-pru0-$(APP_NAME)-fw.ow
PRU1_FW = j7-pru1-$(APP_NAME)-fw.ow
R5F0_FW = j7-r5f0-$(APP_NAME)-fw.ow

# Linker scripts: the app's memory layout, kept in the app directory
PRU0_CMD ?= ./PRU0_$(ARCH).cmd
PRU1_CMD ?= ./PRU1_$(ARCH).cmd
R5F0_LD ?= R5F0_$(ARCH).ld

# Include Directories
CINC_DIR = $(OW_DIR)/library/common/include \
	-I$(OW_DIR)/library/a72/include \
	-I$(PSSP_DIR)/include/$(PSSP_ARCH) \
	-I$(PSSP_DIR)/include \
	-I$(CJSON_DIR) \
	-I./

PRU_CINC_DIR = -I$(OW_DIR)/library/common/include \
	-I$(OW_DIR)/library/pru/include \
	-I$(PSSP_DIR)/include/$(PSSP_ARCH) \
	-I$(PSSP_DIR)/include \
	-I$(CGT_DIR)/include \
	-I./

R5F_CINC_DIR = -I$(OW_DIR)/library/r5f/include \
	-I$(OW_DIR)/library/common/include \
	-I./

# Library dependencies
CLIB = -lpthread -lm
PRU_CLIB = -l$(CGT_DIR)/lib/libc.a

# CPU source files (excluding main.c)
CPU_SRC = $(filter-out $(CSRC_DIR)/$(TARGET).c, $(wildcard $(CSRC_DIR)/*.c))
CPU_OBJ = $(patsubst $(CSRC_DIR)/%,$(BUILD_DIR)/%,$(CPU_SRC:.c=.o)) $(BUILD_DIR)/cJSON.o

# App specific CPU source files
APP_CPU_SRC ?= format.c uiloop.c cpuloop.c nnloop.c
APP_CPU_OBJ = $(patsubst %.c,$(BUILD_DIR)/%.o,$(APP_CPU_SRC))

# App specific PRU source files
APP_PRU_SRC ?= pruloop.c
APP_PRU_OBJ = $(patsubst %.c,$(BUILD_DIR)/%.po,$(APP_PRU_SRC))

# App specific R5F source files (the hooks, like pruloop.c for the PRU)
APP_R5F_SRC ?= r5floop.c

# Peripheral drivers linked into the R5F firmware, by file name in library/common/src
R5F_DRIVERS ?=
R5F_DRV_SRC = $(addprefix $(COMMON_CSRC_DIR)/,$(R5F_DRIVERS))

# Everything that goes into the R5F firmware, in link order
R5F_SRC = $(R5F_CSRC_DIR)/$(R5F0_TARGET).c $(R5F_CSRC_DIR)/r5f_start.S \
	$(COMMON_CSRC_DIR)/error.c $(R5F_DRV_SRC) $(APP_R5F_SRC)

# Main object (for main.c)
MAIN_OBJ = $(BUILD_DIR)/$(TARGET).o

# Header dependencies: rebuild every core's objects and firmware when one of the app's
# headers changes. state.h is the shared-memory contract (PRU, R5F and A72 all include
# it); a core built against an old copy disagrees with the others on the memory layout.
# The same goes for the library's headers: an object built against an old struct
# layout links without complaint and then misbehaves.
APP_HDRS = $(wildcard *.h)
LIB_HDRS = $(wildcard $(OW_DIR)/library/*/include/*.h)
$(CPU_OBJ) $(APP_CPU_OBJ) $(MAIN_OBJ) $(APP_PRU_OBJ) \
$(BUILD_DIR)/$(PRU0_TARGET).po $(BUILD_DIR)/$(PRU1_TARGET).po \
$(BUILD_DIR)/$(R5F0_FW): $(APP_HDRS) $(LIB_HDRS)

# Compiler settings
CC = gcc
ifeq ($(ARCH),am335x)
CFLAGS = \
	-std=gnu99 -Wall -g -O4 -mtune=cortex-a8 -march=armv7-a+fp \
	-D$(shell echo $(ARCH) | tr a-z A-Z)
else
CFLAGS = \
	-std=gnu99 -Wall -g -O4 -mtune=cortex-a72 -march=armv8-a \
	-D$(shell echo $(ARCH) | tr a-z A-Z)
endif

PRU_CC = clpru
PRU_CFLAGS = \
	-q --c99 -v3 -O4 \
	-D$(shell echo $(ARCH) | tr a-z A-Z) -DFIXMATH_NO_CACHE -DPRU\
	--hardware_mac=on --gen_func_subsections=on

# R5F: Cortex-R5F bare-metal (arm-none-eabi-gcc); code in ATCM, MPU off, OW crt0
R5F_CC = arm-none-eabi-gcc
R5F_CFLAGS = \
	-mcpu=cortex-r5 -marm -mfloat-abi=soft -ffreestanding -nostdlib \
	-nostartfiles -O2 -Wall $(R5F_CINC_DIR)

# Install stuff
INSTALL = install -m 755
INSTALLDIR = install -d -m 755
INSTALLNONEXEC = install -m 644

# Build targets
.DEFAULT_GOAL := all
.PHONY: all clean install check_libs debug

all: check_libs $(TARGET_DIR)/$(APP_NAME) $(BUILD_DIR)/$(PRU0_TARGET).elf $(BUILD_DIR)/$(PRU1_TARGET).elf $(BUILD_DIR)/$(R5F0_FW) install

# Check if required libraries exist
check_libs:
	@if [ ! -f $(LIBOWPRU) ]; then \
		echo "$(RED) \n ERROR: $(LIBOWPRU) not found. $(RESET)"; \
		echo "$(C1) \n Please build PRU library first with 'make' in $(LIB_DIR) directory. $(RESET)"; \
		exit 1; \
	fi

# Clean this app: its build directory, its binary and its firmware. Other apps are untouched.
clean:
	@echo "$(C1) \n Cleaning $(APP_NAME)... $(RESET)"
	@echo "$(C2) $(RM) -r ./build $(RESET)"; $(RM) -r ./build
	@echo "$(C2) $(RM) $(TARGET_DIR)/$(APP_NAME) $(RESET)"; $(RM) $(TARGET_DIR)/$(APP_NAME)
	@echo "$(C2) $(RM) firmware $(RESET)"; $(RM) /lib/firmware/$(PRU0_FW) /lib/firmware/$(PRU1_FW) /lib/firmware/$(R5F0_FW)

# Install firmware
install: $(BUILD_DIR)/$(PRU0_TARGET).elf $(BUILD_DIR)/$(PRU1_TARGET).elf $(BUILD_DIR)/$(R5F0_FW)
	@echo "$(C1) \n Installing firmware... $(RESET)"
	$(INSTALLNONEXEC) $(BUILD_DIR)/$(PRU0_TARGET).elf /lib/firmware/$(PRU0_FW)
	$(INSTALLNONEXEC) $(BUILD_DIR)/$(PRU1_TARGET).elf /lib/firmware/$(PRU1_FW)
	$(INSTALLNONEXEC) $(BUILD_DIR)/$(R5F0_FW) /lib/firmware/$(R5F0_FW)
	@# The app's own C66x images, if it has any. They are built off-board (the C66x compiler
	@# is x86-only): make -C c66/ow APP=<this directory> writes c66_1.out and c66_2.out here.
	@for n in 1 2; do \
	  if [ -f c66_$$n.out ]; then \
	    echo "$(INSTALLNONEXEC) c66_$$n.out /lib/firmware/j7-c66_$$((n - 1))-$(APP_NAME)-fw.ow"; \
	    $(INSTALLNONEXEC) c66_$$n.out /lib/firmware/j7-c66_$$((n - 1))-$(APP_NAME)-fw.ow; \
	  fi; \
	done

# Link arm main app executable
$(TARGET_DIR)/$(APP_NAME): $(CPU_OBJ) $(APP_CPU_OBJ) $(MAIN_OBJ)
	@echo "$(C1) \n Linking cpu... $(RESET)"
	@mkdir -p $(TARGET_DIR)
	$(CC) -Wl,-rpath,$(BUILD_DIR) -L$(BUILD_DIR) $(CFLAGS) $^ -o $@ $(CLIB) -lm -DFWSUFFIX=\"$(APP_NAME)\"

# Build rule for main.c
$(BUILD_DIR)/$(TARGET).o: $(CSRC_DIR)/$(TARGET).c
	@echo "$(C1) \n Building main... $(RESET)"
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(CINC_DIR) -c -o $@ $< $(CLIB) -DFWSUFFIX=\"$(APP_NAME)\" -DAPP_DIR=\"$(CURDIR)\"

# Build PRU0 firmware
$(BUILD_DIR)/$(PRU0_TARGET).elf: $(BUILD_DIR)/$(PRU0_TARGET).po $(APP_PRU_OBJ) $(LIBOWPRU) $(PRU0_CMD)
	@echo "$(C1) \n Linking pru0... $(RESET)"
	$(PRU_CC) $(PRU_CFLAGS) -z --heap_size=1024 $(BUILD_DIR)/$(PRU0_TARGET).po $(APP_PRU_OBJ) $(LIBOWPRU) $(PRU_CLIB) -m $(BUILD_DIR)/$(PRU0_TARGET).map -o $@ $(PRU0_CMD)

# Build PRU1 firmware
$(BUILD_DIR)/$(PRU1_TARGET).elf: $(BUILD_DIR)/$(PRU1_TARGET).po $(APP_PRU_OBJ) $(LIBOWPRU) $(PRU1_CMD)
	@echo "$(C1) \n Linking pru1... $(RESET)"
	$(PRU_CC) $(PRU_CFLAGS) -z --heap_size=1024 $(BUILD_DIR)/$(PRU1_TARGET).po $(APP_PRU_OBJ) $(LIBOWPRU) $(PRU_CLIB) -m $(BUILD_DIR)/$(PRU1_TARGET).map -o $@ $(PRU1_CMD)

# Build R5F0 firmware (lockstep core: r5f0_main + crt0 + fault code + drivers + app hooks; single GNU ld step)
$(BUILD_DIR)/$(R5F0_FW): $(R5F_SRC) $(R5F0_LD)
	@echo "$(C1) \n Linking r5f0... $(RESET)"
	@mkdir -p $(BUILD_DIR)
	$(R5F_CC) $(R5F_CFLAGS) -T $(R5F0_LD) $(R5F_SRC) -o $@

# Build CPU objects
$(BUILD_DIR)/%.o: $(CSRC_DIR)/%.c
	@echo "$(C1) \n Building core dependencies... $(RESET)"
	@mkdir -p $(BUILD_DIR)
	$(CC) -Wl,-rpath,$(BUILD_DIR) -L$(BUILD_DIR) $(CFLAGS) -I$(CINC_DIR) -c -o $@ $< $(CLIB)

# Build the JSON reader (third_party/cjson) used for config files
$(BUILD_DIR)/cJSON.o: $(CJSON_DIR)/cJSON.c
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(CJSON_DIR) -c -o $@ $<

# Build app CPU objects
$(BUILD_DIR)/%.o: %.c
	@echo "$(C1) \n Building app specific dependencies... $(RESET)"
	@mkdir -p $(BUILD_DIR)
	$(CC) $(CFLAGS) -I$(CINC_DIR) -c -o $@ $< $(CLIB)

# Build PRU main objects
$(BUILD_DIR)/$(PRU0_TARGET).po: $(PRU_CSRC_DIR)/$(PRU0_TARGET).c
	@echo "$(C1) \n Building pru dependencies... $(RESET)"
	@mkdir -p $(BUILD_DIR)
	$(PRU_CC) $(PRU_CFLAGS) $(PRU_CINC_DIR) -c -fe $@ $<

$(BUILD_DIR)/$(PRU1_TARGET).po: $(PRU_CSRC_DIR)/$(PRU1_TARGET).c
	@echo "$(C1) \n Building pru dependencies... $(RESET)"
	@mkdir -p $(BUILD_DIR)
	$(PRU_CC) $(PRU_CFLAGS) $(PRU_CINC_DIR) -c -fe $@ $<

# Build app PRU objects
$(BUILD_DIR)/%.po: %.c
	@echo "$(C1) \n Building app specific pru dependencies... $(RESET)"
	@mkdir -p $(BUILD_DIR)
	$(PRU_CC) $(PRU_CFLAGS) $(PRU_CINC_DIR) -c -fe $@ $<

# Helper for debugging
debug:
	@echo "$(C1) CPU_SRC = $(CPU_SRC) $(RESET)"
	@echo "$(C1) APP_CPU_SRC = $(APP_CPU_SRC) $(RESET)"
	@echo "$(C1) APP_PRU_SRC = $(APP_PRU_SRC) $(RESET)"
	@echo "$(C1) R5F_SRC = $(R5F_SRC) $(RESET)"
	@echo "$(C1) linker scripts = $(PRU0_CMD) $(PRU1_CMD) $(R5F0_LD) $(RESET)"
	@echo "$(C1) firmware = $(PRU0_FW) $(PRU1_FW) $(R5F0_FW) $(RESET)"
