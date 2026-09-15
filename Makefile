# ink-wall — thin wrapper over PlatformIO.
#
# The targets exist so the safe form of each command is the short one. There is no `monitor`
# target shelling out to `pio device monitor`: it needs a TTY on stdin and leaves an orphan
# holding the port when it does not have one (platformio-core#5113). `make log` runs
# tools/serial_log.py instead, which always exits.
#
# There is deliberately no `erase` target. Erasing flash wipes the NVS refresh ledger, which
# is the panel's only service record and the only thing a rate limiter can survive a reboot
# on. See RULE 1 in CLAUDE.md.

.DEFAULT_GOAL := help
SHELL := /bin/bash

PORT ?=                                   # override: make upload PORT=/dev/cu.usbmodem1101
SECONDS ?= 8
# Resolved here because esptool 5 opens an upload_port glob literally instead of expanding it.
# `make log` does not use it: a capture given a fixed path cannot follow a board that comes back
# under another usbmodem number after a reset, so it only gets --port when PORT is set by hand.
UPLOAD_PORT := $(or $(PORT),$(firstword $(wildcard /dev/cu.usbmodem* /dev/ttyACM*)))
PIOFLAGS := $(if $(UPLOAD_PORT),--upload-port $(UPLOAD_PORT),)

.PHONY: help build test upload ota run log ports compiledb clean check stamp

help:  ## Show this help
	@echo "ink-wall — make targets"
	@echo
	@# Greedy .* is deliberate: BSD sed has no non-greedy operator, and '## ' occurs once.
	@grep -E '^[a-z-]+:.*## ' $(MAKEFILE_LIST) \
		| sed -E 's/^([a-z-]+):.*## /  \1\t/' \
		| expand -t 14
	@echo
	@echo "Variables:  PORT=/dev/cu.usbmodemN   SECONDS=<n>   OTA_HOST=<host>"

# The build stamp is __DATE__ __TIME__ in one translation unit, and nothing recompiles it on an
# incremental build — so the banner would identify the image by whenever that file last happened
# to change. Touching it is not enough: SCons decides by content hash, not mtime. Dropping the
# object is. See include/build_info.h.
stamp:
	@rm -f .pio/build/*/src/build_info.cpp.o

build: stamp ## Compile the firmware
	pio run -e photopainter

test:   ## Run the desktop unit tests — the guardian, without touching glass
	pio test -e native

upload: stamp ## Compile and flash over USB
	@test -n "$(UPLOAD_PORT)" || { echo "error: no board at /dev/cu.usbmodem* or /dev/ttyACM*"; exit 1; }
	@lsof $(UPLOAD_PORT) >/dev/null 2>&1 \
		&& { echo "error: something is holding the serial port:"; lsof $(UPLOAD_PORT); \
		     echo "stop it first — PlatformIO will not, and the upload will fail with Errno 35"; \
		     exit 1; } || true
	pio run -e photopainter -t upload $(PIOFLAGS)

ota: stamp ## Flash over WiFi: make ota OTA_HOST=<hostname-or-ip>
	@test -n "$(OTA_HOST)" || { echo "error: set OTA_HOST=<hostname-or-ip>"; exit 1; }
	@test -f include/secrets.h || { echo "error: include/secrets.h missing"; exit 1; }
	OTA_HOST="$(OTA_HOST)" \
	OTA_PASSWORD="$$(sed -n 's/^#define OTA_PASSWORD[[:space:]]*"\(.*\)".*/\1/p' include/secrets.h)" \
	pio run -e photopainter-ota -t upload

run: upload  ## Flash, then capture the boot banner — the usual edit/verify loop
	@$(MAKE) --no-print-directory log

log:    ## Capture serial at 115200 for SECONDS seconds (safe from a script)
	tools/serial_log.py $(if $(PORT),--port $(PORT),) --seconds $(SECONDS) --timestamp

ports:  ## List candidate serial ports
	pio device list

compiledb: ## Regenerate compile_commands.json for clangd
	pio run -e photopainter -t compiledb

clean:  ## Remove build artefacts
	pio run -t clean

check:  ## RULE 0 scan: look for site-specific values in tracked files
	tools/check_secrets.sh
