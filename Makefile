# Makefile for QNX 8.0 Vehicle-Health Supervisor
# Supports both local POSIX host builds (gcc) and QNX SDP 8.0 cross-builds (qcc).

SRC         := supervisor.c
BIN_GCC     := supervisor
BIN_QCC     := supervisor_qnx

GCC         ?= gcc
QCC         ?= qcc
# QNX SDP 8.0 target architecture:
#   gcc_ntox86_64    (x86_64 QEMU / VM / x86 target)
#   gcc_ntoaarch64le (ARM64 / Raspberry Pi 4 target)
QCC_TARGET  ?= gcc_ntox86_64

COMMON_FLAGS := -std=c11 -O2 -Wall -Wextra -Wpedantic -Werror
GCC_FLAGS    := $(COMMON_FLAGS)
QCC_FLAGS    := -V$(QCC_TARGET) $(COMMON_FLAGS)

.PHONY: all gcc qcc qcc-aarch64 test demo clean

all: gcc

gcc: $(BIN_GCC)

$(BIN_GCC): $(SRC)
	$(GCC) $(GCC_FLAGS) -o $@ $<

qcc: $(SRC)
	@command -v $(QCC) >/dev/null 2>&1 || { \
		echo "Error: '$(QCC)' not found on PATH. Source your QNX SDP 8.0 environment first (e.g. 'source ~/qnx800/qnxsdp-env.sh')." >&2; \
		exit 1; \
	}
	$(QCC) $(QCC_FLAGS) -o $(BIN_QCC) $(SRC)

qcc-aarch64:
	$(MAKE) qcc QCC_TARGET=gcc_ntoaarch64le

test: gcc
	./$(BIN_GCC) --self-test

demo: gcc
	./demo.sh

clean:
	rm -f $(BIN_GCC) $(BIN_QCC) anomalies.log demo_anomalies.log
