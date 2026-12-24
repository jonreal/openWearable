# openWearable -- build everything on the board.
#
#   make            the PRU library, then every app in apps/
#   make <app>      the library and one app, e.g. `make template`
#   make clean      clean the library and every app
#   make test       run the board self-test (test/README.md)
#
# Apps are found by their Makefile, so a new app needs no change here.

APPS := $(patsubst apps/%/Makefile,%,$(wildcard apps/*/Makefile))

.PHONY: all library clean test $(APPS)

all: $(APPS)

library:
	$(MAKE) -C library

$(APPS): library
	$(MAKE) -C apps/$@

clean:
	$(MAKE) -C library clean
	@for app in $(APPS); do $(MAKE) -C apps/$$app clean; done

test:
	python3 test/selftest.py
