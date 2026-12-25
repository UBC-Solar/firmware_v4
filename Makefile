# Top level makefile used to make building from the command line simple.

.PHONY: all mdi tel drd hvc mst str bootloader clean help debug release utest hooks

debug release Debug Release:
	@:

BUILD_DIR := build
MODE := Debug  # default

help:
	@echo "Solar v4 Firmware Build"
	@echo "Targets:"
	@echo "  make all debug      - Build all modules (Debug)"
	@echo "  make all release    - Build all modules (Release)"
	@echo "  make mdi debug      - Build MDI in Debug"
	@echo "  make mdi release    - Build MDI in Release"
	@echo "  make bootloader     - Build the bootloader (Debug)"
	@echo "  make utest          - Run all unit tests"
	@echo "  make utest mdi      - Run unit tests for MDI only"
	@echo "  make clean          - Remove all build directories"
	@echo "  make hooks          - Install git hooks (branch naming checks)"

# Mode words are accepted in either case (debug/Debug, release/Release); the last one wins
MODE_GOALS := $(filter debug release Debug Release,$(MAKECMDGOALS))
ifeq (,$(MODE_GOALS))
    MODE := Debug
else ifneq (,$(filter release Release,$(lastword $(MODE_GOALS))))
    MODE := Release
else
    MODE := Debug
endif


FILTERED_GOALS := $(filter-out debug release Debug Release,$(MAKECMDGOALS))

all: mdi tel drd hvc mst str bootloader

mdi:
	@echo "=== Building MDI ($(MODE)) ==="
	cmake --preset $(MODE) \
		-S firmware/components/mdi \
		-B firmware/components/mdi/$(BUILD_DIR)
	cmake --build firmware/components/mdi/$(BUILD_DIR)

tel:
	@echo "=== Building TEL ($(MODE)) ==="
	cmake --preset $(MODE) \
		-S firmware/components/tel \
		-B firmware/components/tel/$(BUILD_DIR)
	cmake --build firmware/components/tel/$(BUILD_DIR)

drd:
	@echo "=== Building DRD ($(MODE)) ==="
	cmake --preset $(MODE) \
		-S firmware/components/drd \
		-B firmware/components/drd/$(BUILD_DIR)
	cmake --build firmware/components/drd/$(BUILD_DIR)

hvc:
	@echo "=== Building HVC ($(MODE)) ==="
	cmake --preset $(MODE) \
		-S firmware/components/hvc \
		-B firmware/components/hvc/$(BUILD_DIR)
	cmake --build firmware/components/hvc/$(BUILD_DIR)

mst:
	@echo "=== Building Masterboard ($(MODE)) ==="
	cmake --preset $(MODE) \
		-S firmware/components/mst \
		-B firmware/components/mst/$(BUILD_DIR)
	cmake --build firmware/components/mst/$(BUILD_DIR)

str:
	@echo "=== Building Masterboard ($(MODE)) ==="
	cmake --preset $(MODE) \
		-S firmware/components/str \
		-B firmware/components/str/$(BUILD_DIR)
	cmake --build firmware/components/str/$(BUILD_DIR)

bootloader:
	@echo "=== Building Bootloader ($(MODE)) ==="
	cmake --preset $(MODE) \
		-S firmware/components/bootloader \
		-B firmware/components/bootloader/$(BUILD_DIR)
	cmake --build firmware/components/bootloader/$(BUILD_DIR)

utest:
	@echo "=== Running all unit tests ==="
# 	cd firmware/components/mdi/ && ./ceedling test:all


clean:
	@echo "Cleaning all build folders..."
	rm -rf firmware/components/mdi/$(BUILD_DIR)
	rm -rf firmware/components/tel/$(BUILD_DIR)
	rm -rf firmware/components/drd/$(BUILD_DIR)
	rm -rf firmware/components/hvc/$(BUILD_DIR)
	rm -rf firmware/components/mst/$(BUILD_DIR)
	rm -rf firmware/components/str/$(BUILD_DIR)
	rm -rf firmware/components/bootloader/$(BUILD_DIR)
# 	cd firmware/components/mdi/ && ./ceedling clean
	@echo "Clean complete."
hooks:
	git config core.hooksPath .githooks
	@echo "Git hooks installed from .githooks/"
