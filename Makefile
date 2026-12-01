# Budgetd build. Works with GNU make 3.81 (macOS) and the make shipped with
# the QNX SDP 8.0 on Windows.
#
#   make test        every Mac-side test: C unit and simulator suites (plain and
#                    under ASan/UBSan), the host tools, and the Python suites
#   make check-qnx   syntax-check probes/, target/qnx/ and the QNX tools against
#                    tests/qnx_shim, our own transcription of the documented
#                    QNX 8.0 prototypes
#   make qnx         cross-build probes, budgetd and the tools with qcc
#                    (Windows, SDP sourced)
#   make clean
#
# Partial builds (used while several people work at once): every list below
# can be overridden on the command line, e.g.
#   make test-c BUILD=build/a CORE_SRC="target/core/bound.c target/core/group.c" \
#        TEST_FILES="tests/test_bound.c tests/test_group.c"

ifeq ($(origin CC),default)
CC      := clang
endif
CFLAGS  := -std=c11 -Wall -Wextra -Werror -O1 -g
SANFLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer -fno-sanitize-recover=all
BUILD   := build
PYTHON  ?= python3
INC     := -Itarget/include -Itarget/core -Itarget/tools -Ihost/sim -Itests

CORE_SRC   := $(wildcard target/core/*.c)
CORE_H     := $(wildcard target/core/*.h) $(wildcard target/include/*.h) $(wildcard target/tools/*.h)
# The portable half of the target tools (no QNX headers).
TOOLS_PORTABLE := $(wildcard target/tools/cli.c)
# Simulator library: everything in host/sim except the simrun entry point.
SIM_SRC    := $(filter-out host/sim/simrun.c,$(wildcard host/sim/*.c))
SIM_H      := $(wildcard host/sim/*.h)
TEST_HELPERS := $(wildcard tests/plat_fake.c)
TEST_FILES := $(wildcard tests/test_*.c) $(wildcard tests/sim/test_*.c)
TEST_NAMES  = $(patsubst test_%,%,$(basename $(notdir $(TEST_FILES))))
TT_SUITES   = $(foreach n,$(TEST_NAMES),X($(n)))
TEST_SRC    = $(CORE_SRC) $(TOOLS_PORTABLE) $(SIM_SRC) $(TEST_HELPERS) $(TEST_FILES) tests/run_tests.c
TEST_DEPS   = $(TEST_SRC) $(CORE_H) $(SIM_H) $(wildcard tests/*.h) $(wildcard tests/sim/*.scn) \
              $(wildcard tests/attacks/*.hog)

# Code that only compiles on QNX. check-qnx parses it on the Mac.
QNX_TOOLS := $(wildcard target/tools/budget.c target/tools/loop.c target/tools/hog_main.c target/tools/srv.c target/tools/canary.c)
QNX_SRC   := $(wildcard probes/*.c) $(wildcard target/qnx/*.c) $(QNX_TOOLS)
SHIM      := tests/qnx_shim
SHIMFLAGS := -std=c11 -Wall -Wextra -Werror -fsyntax-only -nostdlibinc \
             -isystem $(SHIM) -D__QNXNTO__ -D_QNX_SOURCE

# QNX cross-compiler (Windows phase). qcc comes from the sourced SDP environment.
QCC       ?= qcc
QCCFLAGS  := -Vgcc_ntox86_64 -std=gnu11 -Wall -Wextra -Werror -O2 -D_QNX_SOURCE
QNX_OUT   := $(BUILD)/qnx

.PHONY: all test test-c test-asan test-sim test-py tools check-qnx check-sh qnx clean

all: test

$(BUILD):
	mkdir -p $(BUILD)

$(BUILD)/run_tests: $(TEST_DEPS) | $(BUILD)
	$(CC) $(CFLAGS) $(INC) -DTT_SUITES='$(TT_SUITES)' -o $@ $(TEST_SRC)

$(BUILD)/run_tests_asan: $(TEST_DEPS) | $(BUILD)
	$(CC) $(CFLAGS) $(SANFLAGS) $(INC) -DTT_SUITES='$(TT_SUITES)' -o $@ $(TEST_SRC)

# Host tools the red-team pre-screen calls.
$(BUILD)/hogcheck: target/tools/hogcheck.c target/core/hog.c target/core/hog.h | $(BUILD)
	$(CC) $(CFLAGS) $(INC) -o $@ target/tools/hogcheck.c target/core/hog.c

$(BUILD)/simrun: host/sim/simrun.c $(SIM_SRC) $(SIM_H) $(CORE_SRC) $(CORE_H) | $(BUILD)
	$(CC) $(CFLAGS) $(INC) -o $@ host/sim/simrun.c $(SIM_SRC) $(CORE_SRC)

TOOLS := $(if $(wildcard target/tools/hogcheck.c),$(BUILD)/hogcheck) \
         $(if $(wildcard host/sim/simrun.c),$(BUILD)/simrun)

tools: $(TOOLS)

# Tests run from the repo root so suites can open tests/sim/*.scn and
# tests/attacks/*.hog by relative path.
test-c: $(BUILD)/run_tests
	@echo "== C suites"
	./$(BUILD)/run_tests

test-asan: $(BUILD)/run_tests_asan
	@echo "== C suites under ASan/UBSan"
	./$(BUILD)/run_tests_asan

test-py: tools
	@echo "== Python suites"
	BUDGETD_BUILD=$(BUILD) $(PYTHON) -m unittest discover -s tests/py -p 'test_*.py'

check-sh:
	@for f in $(wildcard scripts/qnx/*.sh); do sh -n $$f || exit 1; done
	@for f in $(wildcard scripts/host/*.sh); do bash -n $$f || exit 1; done
	@echo "check-sh: $(words $(wildcard scripts/qnx/*.sh)) scripts parsed by sh -n"

test: test-c test-asan test-py check-sh

check-qnx:
	@for f in $(QNX_SRC); do \
		echo "check-qnx $$f"; \
		$(CC) $(SHIMFLAGS) $(INC) -Iprobes $$f || exit 1; \
	done
	@echo "check-qnx: $(words $(QNX_SRC)) files parsed against the QNX 8.0 shim"

$(QNX_OUT):
	mkdir -p $(QNX_OUT)

PROBES := p1_cputimer p2_schedset p3_ipcflood p4_timergrid p5_kill p6_sporadic p7_tickcost p8_tickphase p9_clockstep p10_watch p11_procfs_latency p12_traceloop p13_inheritset p14_tracectl
QINC   := -Itarget/include -Itarget/core -Itarget/tools

qnx: | $(QNX_OUT)
	@for p in $(PROBES); do \
		echo "qcc probes/$$p.c"; \
		$(QCC) $(QCCFLAGS) -Iprobes -o $(QNX_OUT)/$$p probes/$$p.c || exit 1; \
	done
	$(QCC) $(QCCFLAGS) $(QINC) -o $(QNX_OUT)/budgetd $(wildcard target/qnx/*.c) $(CORE_SRC)
	$(QCC) $(QCCFLAGS) $(QINC) -o $(QNX_OUT)/budget target/tools/budget.c target/tools/cli.c $(CORE_SRC)
	$(QCC) $(QCCFLAGS) $(QINC) -o $(QNX_OUT)/loop target/tools/loop.c
	$(QCC) $(QCCFLAGS) $(QINC) -o $(QNX_OUT)/hog target/tools/hog_main.c target/core/hog.c
	$(QCC) $(QCCFLAGS) $(QINC) -o $(QNX_OUT)/srv target/tools/srv.c
	$(QCC) $(QCCFLAGS) $(QINC) -o $(QNX_OUT)/canary target/tools/canary.c

clean:
	rm -rf build
