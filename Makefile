CC ?= cc
PYTHON ?= python3
NODE ?= node
PKG_CONFIG ?= pkg-config
CFLAGS ?= -std=c11 -O2 -Wall -Wextra -Werror
.DEFAULT_GOAL := all

# Pure host tools/tests. The production firmware uses tools/esp32-p4/build.sh.
# Reuse the SDK's authoritative cJSON source when no system package is present.
LOCAL_CJSON ?= .local/esp-idf/components/json/cJSON
CJSON_PKG := $(shell command -v $(PKG_CONFIG) >/dev/null 2>&1 && $(PKG_CONFIG) --exists libcjson && printf yes)
ifeq ($(CJSON_PKG),yes)
JSON_CFLAGS = $(shell $(PKG_CONFIG) --cflags libcjson)
JSON_LINK = $(shell $(PKG_CONFIG) --libs libcjson)
JSON_DEP =
else
JSON_CFLAGS = -Isrc/firmware/main/compat -I$(LOCAL_CJSON)
JSON_LINK = build/host-cjson.o
JSON_DEP = build/host-cjson.o
endif
OPENSSL_PREFIX ?= $(firstword $(wildcard /opt/homebrew/opt/openssl@3 /usr/local/opt/openssl@3))
ifneq ($(OPENSSL_PREFIX),)
SSL_CFLAGS = -I$(OPENSSL_PREFIX)/include
SSL_LINK = -L$(OPENSSL_PREFIX)/lib -lcrypto
else
SSL_CFLAGS = $(shell command -v $(PKG_CONFIG) >/dev/null 2>&1 && $(PKG_CONFIG) --cflags openssl)
SSL_LINK = -lcrypto
endif
MOTION_HEADERS = src/backend/ethercat/limits.h src/backend/ethercat/motion.h src/backend/ethercat/path.h src/backend/ethercat/trajectory.h src/backend/ethercat/program_events.h
PROGRAM_HEADERS = src/backend/programs.h src/backend/program_ir.h src/backend/diagnostic.h src/backend/diagnostic_json.h

.PHONY: all host-tools clean test test-native test-frontend test-python test-esp32-p4
all: host-tools
host-tools: build/program-cli build/trajectory-cli

build:
	mkdir -p build

build/host-cjson.o: $(LOCAL_CJSON)/cJSON.c $(LOCAL_CJSON)/cJSON.h | build
	$(CC) $(CFLAGS) -Wno-deprecated-declarations -I$(LOCAL_CJSON) -c $< -o $@
build/test-motion: tests/test_ethercat_motion.c src/backend/ethercat/motion.h src/backend/ethercat/limits.h | build
	$(CC) $(CFLAGS) $< -lm -o $@
build/test-home: tests/test_ethercat_homing.c src/backend/ethercat/homing.h src/backend/ethercat/motion.h src/backend/ethercat/limits.h | build
	$(CC) $(CFLAGS) $< -lm -o $@
build/test-path: tests/test_ethercat_path.c src/backend/ethercat/path.h src/backend/ethercat/limits.h | build
	$(CC) $(CFLAGS) $< -lm -o $@
build/test-trajectory: tests/native/test_trajectory.c $(MOTION_HEADERS) | build
	$(CC) $(CFLAGS) $< -lm -o $@
build/test-limits: tests/native/test_limits.c $(MOTION_HEADERS) | build
	$(CC) $(CFLAGS) $< -lm -o $@
build/test-program-events: tests/native/test_program_events.c src/backend/ethercat/program_events.h | build
	$(CC) $(CFLAGS) $< -lm -o $@
build/test-program-boundary: tests/native/test_program_boundary.c $(MOTION_HEADERS) | build
	$(CC) $(CFLAGS) $< -lm -o $@
build/test-trajectory-override: tests/native/test_trajectory_override.c $(MOTION_HEADERS) | build
	$(CC) $(CFLAGS) $< -lm -o $@
build/program-cli: tests/native/program_oracle_cli.c src/backend/programs.c $(PROGRAM_HEADERS) $(JSON_DEP) | build
	$(CC) $(CFLAGS) $(SSL_CFLAGS) $(JSON_CFLAGS) src/backend/programs.c $< $(JSON_LINK) $(SSL_LINK) -lm -o $@
build/trajectory-cli: tests/native/trajectory_cli.c $(MOTION_HEADERS) src/backend/json.h $(JSON_DEP) | build
	$(CC) $(CFLAGS) $(JSON_CFLAGS) $< $(JSON_LINK) -lm -o $@
build/test-program-ir: tests/native/test_program_ir.c src/backend/programs.c $(PROGRAM_HEADERS) $(JSON_DEP) | build
	$(CC) $(CFLAGS) $(SSL_CFLAGS) $(JSON_CFLAGS) $< $(JSON_LINK) $(SSL_LINK) -lm -o $@

test-native: build/test-motion build/test-home build/test-path build/test-trajectory build/test-limits build/test-program-events build/test-program-boundary build/test-trajectory-override build/test-program-ir
	./build/test-motion
	./build/test-home
	./build/test-path
	./build/test-trajectory
	./build/test-limits
	./build/test-program-events
	./build/test-program-boundary
	./build/test-trajectory-override
	./build/test-program-ir tests/native/fixtures/programs.jsonl
test-frontend:
	$(NODE) --test tests/frontend/*.mjs
test-python: host-tools
	$(PYTHON) tests/native/test_programs.py --command ./build/program-cli
	$(PYTHON) tests/native/test_program_events.py --command ./build/program-cli
	$(PYTHON) tests/native/test_program_planes.py --command ./build/program-cli
	$(PYTHON) tests/native/test_trajectory_program.py --compiler ./build/program-cli --planner ./build/trajectory-cli
test-esp32-p4:
	tools/esp32-p4/test.sh
test: test-native test-frontend test-python test-esp32-p4

clean:
	rm -rf build
