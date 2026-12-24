# c66/ow/kernel/Makefile -- rebuild the one remoteproc module that needs the patch in this
# directory, on the board, against the running kernel's headers.
#
#     make -C c66/ow/kernel            fetch the driver source for the running kernel, patch, build
#     make -C c66/ow/kernel install    install as .../updates/ti_k3_common.ko (the stock module stays)
#     make -C c66/ow/kernel uninstall  remove it again
#     make -C c66/ow/kernel dkms-install    register with DKMS instead (needs the dkms package):
#                                           rebuilt automatically for every newly installed kernel
#     make -C c66/ow/kernel dkms-uninstall  remove the DKMS registration
# A reboot loads the installed module. Needs the linux-headers package of the kernel built for.

KVER  ?= $(shell uname -r)
KDIR  ?= /lib/modules/$(KVER)/build
TAG   ?= v$(KVER)
RAW   ?= https://raw.githubusercontent.com/beagleboard/linux/$(TAG)/drivers/remoteproc
HERE  := $(patsubst %/,%,$(dir $(abspath $(lastword $(MAKEFILE_LIST)))))
BUILD := $(HERE)/build
FILES := ti_k3_common.c ti_k3_common.h ti_sci_proc.h omap_remoteproc.h remoteproc_internal.h
PATCH := $(HERE)/0001-remoteproc-k3-reset-a-C66x-after-its-shutdown-ack.patch
# sha256 of the unpatched ti_k3_common.c the patch was written against (v6.12.57-ti-arm64-r64).
# A different upstream file is reported even when the patch still applies.
KNOWN := 69bdb0717b4cda90b0aa4a9c48d801cb0109ad0a588149d7f3cb722a9b5f834c
DEST  := /lib/modules/$(KVER)/updates

DKMS_NAME := ow-k3-common
DKMS_VER  := 1.0
DKMS_SRC  := /usr/src/$(DKMS_NAME)-$(DKMS_VER)

.PHONY: all install uninstall clean dkms-install dkms-uninstall
all: $(BUILD)/ti_k3_common.ko

$(BUILD)/.patched: $(PATCH)
	mkdir -p $(BUILD)
	for f in $(FILES); do curl -sfL -o $(BUILD)/$$f $(RAW)/$$f || { echo "ERROR: cannot fetch $$f for kernel tag $(TAG)"; exit 1; }; done
	@got=$$(sha256sum $(BUILD)/ti_k3_common.c | cut -d' ' -f1); \
	if [ "$$got" != "$(KNOWN)" ]; then \
	  echo "NOTE: ti_k3_common.c of $(TAG) differs from the version this patch was written for."; \
	  echo "      If it still applies below, read k3_rproc_stop() in the new file before trusting it."; \
	fi
	cd $(BUILD) && patch -p3 < $(PATCH) || { echo "ERROR: the patch no longer applies to $(TAG): the driver changed, the patch needs rework"; exit 1; }
	printf 'obj-m := ti_k3_common.o\n' > $(BUILD)/Makefile
	touch $@

$(BUILD)/ti_k3_common.ko: $(BUILD)/.patched
	$(MAKE) -C $(KDIR) M=$(BUILD) modules

install: all
	install -D -m 644 $(BUILD)/ti_k3_common.ko $(DEST)/ti_k3_common.ko
	depmod -a $(KVER)
	@modinfo -F filename ti_k3_common

uninstall:
	rm -f $(DEST)/ti_k3_common.ko
	depmod -a $(KVER)

clean:
	rm -rf $(BUILD)

# DKMS: one registration, then every kernel install rebuilds the module by itself.
dkms-install:
	rm -f $(DEST)/ti_k3_common.ko
	mkdir -p $(DKMS_SRC)
	cp $(HERE)/Makefile $(HERE)/dkms.conf $(PATCH) $(DKMS_SRC)/
	dkms add -m $(DKMS_NAME) -v $(DKMS_VER) 2>/dev/null || true
	dkms build -m $(DKMS_NAME) -v $(DKMS_VER) -k $(KVER)
	dkms install -m $(DKMS_NAME) -v $(DKMS_VER) -k $(KVER) --force
	@dkms status $(DKMS_NAME); modinfo -F filename ti_k3_common

dkms-uninstall:
	dkms remove -m $(DKMS_NAME) -v $(DKMS_VER) --all || true
	rm -rf $(DKMS_SRC)
	depmod -a $(KVER)
