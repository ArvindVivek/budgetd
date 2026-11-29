# Budgetd build. Works with GNU make 3.81 (macOS) and the make shipped with
# the QNX SDP 8.0 on Windows.
#
#   make test        every Mac-side test (portable core, simulator, host tools)
#   make check-qnx   syntax-check probes/ and target/qnx/ against tests/qnx_shim,
#                    our own transcription of the documented QNX 8.0 prototypes
#   make qnx         cross-build probes and budgetd with qcc (Windows, SDP sourced)
#   make clean

ifeq ($(origin CC),default)
CC      := clang
endif
CFLAGS  := -std=c11 -Wall -Wextra -Werror -O1 -g
BUILD   := build

CORE_SRC  := $(wildcard target/core/*.c)
TEST_SRC  := $(wildcard tests/test_*.c) tests/run_tests.c

# Code that only compiles on QNX. check-qnx parses it on the Mac.
QNX_SRC   := $(wildcard probes/*.c) $(wildcard target/qnx/*.c)
SHIM      := tests/qnx_shim
SHIMFLAGS := -std=c11 -Wall -Wextra -Werror -fsyntax-only -nostdlibinc \
             -isystem $(SHIM) -D__QNXNTO__ -D_QNX_SOURCE

# QNX cross-compiler (Windows phase). qcc comes from the sourced SDP environment.
QCC       ?= qcc
QCCFLAGS  := -Vgcc_ntox86_64 -std=gnu11 -Wall -Wextra -Werror -O2 -D_QNX_SOURCE
QNX_OUT   := $(BUILD)/qnx

.PHONY: all test check-qnx qnx clean

all: test

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/run_tests: $(CORE_SRC) $(TEST_SRC) $(wildcard target/core/*.h) $(wildcard target/include/*.h) tests/tt.h | $(BUILD)
	$(CC) $(CFLAGS) -Itarget/include -Itarget/core -o $@ $(CORE_SRC) $(TEST_SRC)

test: $(BUILD)/run_tests
	./$(BUILD)/run_tests

check-qnx:
	@for f in $(QNX_SRC); do \
		echo "check-qnx $$f"; \
		$(CC) $(SHIMFLAGS) -Itarget/include -Itarget/core -Iprobes $$f || exit 1; \
	done
	@echo "check-qnx: $(words $(QNX_SRC)) files parsed against the QNX 8.0 shim"

$(QNX_OUT):
	mkdir -p $(QNX_OUT)

PROBES := p1_cputimer p2_schedset p3_ipcflood

qnx: | $(QNX_OUT)
	@for p in $(PROBES); do \
		echo "qcc probes/$$p.c"; \
		$(QCC) $(QCCFLAGS) -Iprobes -o $(QNX_OUT)/$$p probes/$$p.c || exit 1; \
	done

clean:
	rm -rf build
