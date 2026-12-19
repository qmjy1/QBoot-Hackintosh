.DEFAULT_GOAL := help

.PHONY: help check bios-image bios-test clean

help:
	@printf '%s\n' \
	  'QBoot-Hackintosh' \
	  '  make check       - validate repository scaffold' \
	  '  make bios-image  - build the Legacy BIOS floppy image (requires NASM)' \
	  '  make bios-test   - boot the image in QEMU and verify its menu' \
	  '  make clean       - remove generated outputs'

check:
	@python3 tools/check_scaffold.py

bios-image:
	@python3 tools/build_bios.py

bios-test: bios-image
	@python3 tools/test_bios_qemu.py

clean:
	rm -rf build dist out
