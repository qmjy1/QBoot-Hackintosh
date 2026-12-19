.DEFAULT_GOAL := help

.PHONY: help check bios-image bios-test uefi-build core-test test clean

help:
	@printf '%s\n' \
	  'QBoot-Hackintosh' \
	  '  make check       - validate source and project layout' \
	  '  make bios-image  - build the two-stage Legacy BIOS image (NASM)' \
	  '  make bios-test   - boot both BIOS stages in QEMU' \
	  '  make uefi-build  - build UEFI IA32 and x86_64 applications' \
	  '  make core-test   - run portable HFS+ catalog tests' \
	  '  make test        - run all available validation targets' \
	  '  make clean       - remove generated outputs'

check:
	@python3 tools/check_scaffold.py

bios-image:
	@python3 tools/build_bios.py

bios-test: bios-image
	@python3 tools/test_bios_qemu.py

uefi-build:
	@python3 tools/build_uefi.py

core-test:
	@python3 tools/test_core.py

test: check core-test bios-test uefi-build

clean:
	rm -rf build dist out
