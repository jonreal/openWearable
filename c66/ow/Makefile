# c66/ow/Makefile -- standalone build of the openWearable C66x firmware (both cores).
#
# This is the whole build. It compiles, with cl6x only, the sources in src/ plus one SDK file
# (ipc_trace.c, the trace buffer named by the resource table), and links them against the SDK's
# prebuilt C66x libraries (OSAL, FreeRTOS kernel, CSL, sciclient). No vision_apps framework.
#
# USAGE (x86_64 Linux host with the TI PSDK RTOS J721E and the C6000 CGT installed):
#     make -C c66/ow PSDK=/path/to/ti-processor-sdk-rtos-j721e-evm-11_02_02_04 CGT=/path/to/ti-cgt-c6000_8.3.7
# Output: firmware/ow_c66_1.out and firmware/ow_c66_2.out (stripped), with the default hooks
# (src/c66loop.c).
#
# An app's own image:  make -C c66/ow APP=/path/to/apps/<app>
# builds the same framework with the hooks in <app>/c66loop.c and writes <app>/c66_1.out and
# <app>/c66_2.out, which the app's Makefile installs and the A72 loads when the app starts.
# On the board, 'make -C c66/ow install' links the committed images as j7-c66_0-fw / j7-c66_1-fw;
# they are loaded at the next boot.

PSDK ?= $(HOME)/ti-11.02/psdk-rtos/ti-processor-sdk-rtos-j721e-evm-11_02_02_04
CGT  ?= $(HOME)/ti/ti-cgt-c6000_8.3.7

HERE   := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
SRC    := $(HERE)/src
BUILD  := $(HERE)/build
FWDIR  := /lib/firmware
CL6X   := $(CGT)/bin/cl6x
STRIP  := $(CGT)/bin/strip6x

PDK    := $(PSDK)/pdk_jacinto_11_02_02_10/packages
VAPPS  := $(PSDK)/vision_apps/platform/j721e/rtos
FRTOS  := $(PDK)/ti/kernel/freertos

CFLAGS := --abi=eabi --gcc --gen_func_subsections --opt_level=3 --silicon_version=6600 \
          --emit_warnings_as_errors --diag_suppress=10063
DEFS   := -DSOC_J721E -DJ721E -DFREERTOS -DBUILD_C66X -DNDEBUG
IDIRS  := -I"$(SRC)" -I"$(CGT)/include" -I"$(PDK)" \
          -I"$(FRTOS)/FreeRTOS-LTS/FreeRTOS-Kernel/include" \
          -I"$(FRTOS)/config/j721e/c66" -I"$(FRTOS)/portable/TI_CGT/c66" \
          -I"$(VAPPS)" -I"$(VAPPS)/common_linux"

# default hooks, or an app's
ifdef APP
HOOKS  := $(abspath $(APP))/c66loop.c
OUTDIR := $(abspath $(APP))
OUTPRE := c66_
BUILD  := $(HERE)/build/$(notdir $(abspath $(APP)))
else
HOOKS  := $(SRC)/c66loop.c
OUTDIR := $(HERE)/firmware
OUTPRE := ow_c66_
endif

# The image carries a fingerprint of its sources (srchash.sh), reported in the mailbox.
SRCHASH := $(shell sh $(HERE)/srchash.sh $(APP))
DEFS += -DOW_SRC_HASH='"$(SRCHASH)"'
# ow_c66.c holds the fingerprint, so it is recompiled whenever any source changes.
$(BUILD)/srchash: FORCE
	@mkdir -p $(BUILD)
	@echo "$(SRCHASH)" | cmp -s - $@ || echo "$(SRCHASH)" > $@
FORCE:

SRCS := main.c ow_c66.c ow_sciclient_abi3.c ipc_trace.c
vpath %.c $(SRC) $(VAPPS)

# per-core pieces: N = 1 or 2
define CORE
OBJS_$(1) := $$(addprefix $$(BUILD)/c$(1)/, $$(SRCS:.c=.obj))
$$(BUILD)/c$(1)/%.obj: %.c
	@mkdir -p $$(dir $$@)
	$$(CL6X) $$(CFLAGS) $$(DEFS) -DCPU_c6x_$(1) -DBUILD_C66X_$(1) $$(IDIRS) --obj_directory=$$(dir $$@) -c $$<
$$(BUILD)/c$(1)/ow_c66.obj: $$(BUILD)/srchash
$$(BUILD)/c$(1)/c66loop.obj: $$(HOOKS) $$(SRC)/c66loop.h $$(SRC)/ow_c66.h
	@mkdir -p $$(dir $$@)
	$$(CL6X) $$(CFLAGS) $$(DEFS) -DCPU_c6x_$(1) -DBUILD_C66X_$(1) $$(IDIRS) --obj_directory=$$(dir $$@) -c $$<
$$(OUTDIR)/$$(OUTPRE)$(1).out: $$(OBJS_$(1)) $$(BUILD)/c$(1)/c66loop.obj $$(HERE)/linker/ow_c66_$(1).cmd
	@mkdir -p $$(dir $$@)
	$$(CL6X) $$(CFLAGS) -z --warn_sections --reread_libs --zero_init=on --rom_model \
	  -m $$(BUILD)/ow_c66_$(1).map -o $$@ $$(OBJS_$(1)) $$(BUILD)/c$(1)/c66loop.obj $$(HERE)/linker/ow_c66_$(1).cmd \
	  --search_path="$$(PDK)/ti/osal/lib/freertos/j721e/c66/release" \
	  --search_path="$$(PDK)/ti/kernel/lib/j721e/c66xdsp_$(1)/release" \
	  --search_path="$$(PDK)/ti/csl/lib/j721e/c66/release" \
	  --search_path="$$(PDK)/ti/drv/sciclient/lib/j721e/c66xdsp_$(1)/release" \
	  --search_path="$$(CGT)/lib" \
	  -l ti.osal.ae66 -l ti.kernel.freertos.ae66 -l sciclient.ae66 -l ti.csl.ae66 -l ti.csl.intc.ae66 \
	  -l rts6600_elf.lib
	$$(STRIP) $$@
endef
$(eval $(call CORE,1))
$(eval $(call CORE,2))

.PHONY: all clean install FORCE
.DEFAULT_GOAL := all
all: $(OUTDIR)/$(OUTPRE)1.out $(OUTDIR)/$(OUTPRE)2.out

clean:
	rm -rf $(BUILD)

# Board side: point the two remoteproc firmware names at the committed images. Takes effect at
# the next boot. The previous links are kept as *.before-ow.
install:
	for n in 1 2; do \
	  i=$$((n - 1)); \
	  install -m 644 $(HERE)/firmware/ow_c66_$$n.out $(FWDIR)/ow_c66_$$n.out; \
	  [ -e $(FWDIR)/j7-c66_$$i-fw.before-ow ] || cp -P $(FWDIR)/j7-c66_$$i-fw $(FWDIR)/j7-c66_$$i-fw.before-ow; \
	  ln -sf ow_c66_$$n.out $(FWDIR)/j7-c66_$$i-fw; \
	done
