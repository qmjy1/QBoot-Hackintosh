.DEFAULT_GOAL := help

.PHONY: help check bios-image bios-test bios-chainload-test uefi-build uefi-test core-test test clean

help:
	@printf '%s\n' \
	  'QBoot-Hackintosh' \
	  '  make check               - validate source and project layout' \
	  '  make bios-image          - build the two-stage Legacy BIOS image (NASM)' \
	  '  make bios-test           - boot Stage 1 and Stage 2 in QEMU' \
	  '  make bios-chainload-test - test MBR partition chainloading in QEMU' \
	  '  make uefi-build          - build UEFI IA32 and x86_64 applications' \
	  '  make uefi-test           - run IA32 and x86_64 EFI apps under OVMF/QEMU' \
	  '  make core-test           - run portable filesystem and partition tests' \
	  '  make test                - run all available validation targets' \
	  '  make clean               - remove generated outputs'

check:
	@python3 tools/check_scaffold.py
	@python3 tools/gen_hfsplus_unicode.py --check

bios-image:
	@python3 tools/build_bios.py

bios-test: bios-image
	@python3 tools/test_bios_qemu.py

bios-chainload-test:
	@python3 tools/test_bios_chainload.py

uefi-build:
	@python3 tools/build_uefi.py

uefi-test: uefi-build
	@python3 tools/test_uefi_qemu.py
	@python3 tools/test_uefi_ia32_qemu.py

core-test:
	@python3 tools/test_core.py

test: check core-test bios-test bios-chainload-test uefi-test

clean:
	rm -rf build dist out
