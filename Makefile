# QBoot-Hackintosh initial scaffold
.DEFAULT_GOAL := help

.PHONY: help check clean

help:
	@printf '%s\n' 'QBoot-Hackintosh' '  make check  - validate repository scaffold' '  make clean  - remove generated outputs'

check:
	@python3 tools/check_scaffold.py

clean:
	rm -rf build dist out
