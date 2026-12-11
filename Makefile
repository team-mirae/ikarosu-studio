# ikarosu-studio, clean-room build (REENGINEER.md Phase 2). Reference builds live in scripts/build-reference.sh.
#   make            host tools, firmware image, host tests
#   make test       host tests for every spec test vector that runs without hardware
#   make qemu       QEMU smoke tests of start-up and the exits (needs qemu-system-arm)
all: host firmware test

host:
	$(MAKE) -C host

firmware: host
	$(MAKE) -C firmware

test:
	$(MAKE) -C tests

qemu: firmware
	tests/qemu/run.sh

clean:
	$(MAKE) -C host clean
	$(MAKE) -C firmware clean
	$(MAKE) -C tests clean
	rm -rf tests/qemu/build

.PHONY: all host firmware test qemu clean
