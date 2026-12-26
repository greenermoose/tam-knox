LUA ?= lua
TIMING ?= 1
export TIMING

# The timer needs Lua 5.5 with the bit and ffi modules that tam-moon installs.
# Without them, or with "make MAKE_TIMER=", the same stages run without
# progress lines, times, stall checks or the block on sudo and pkexec in tests.
ifneq ($(origin MAKE_TIMER),command line)
MAKE_TIMER  := $(LUA) $(CURDIR)/tools/make-timer.lua
ifneq ($(shell TAM_MAKE_STAGE_WAIT_FILE= $(MAKE_TIMER) wait true >/dev/null 2>&1 && echo yes),yes)
MAKE_TIMER  :=
ifeq ($(MAKELEVEL),0)
$(warning no timing, stall checks or root block: $(LUA) cannot load bit and ffi; install tam-moon)
endif
endif
endif
RUN_SESSION  = $(if $(MAKE_TIMER),$(MAKE_TIMER) session,sh -c 'shift; exec "$$@"' _)
RUN_STAGE    = $(if $(MAKE_TIMER),$(MAKE_TIMER) run,sh -c 'shift; exec "$$@"' _)
RUN_EACH     = $(if $(MAKE_TIMER),$(MAKE_TIMER) each,sh -c 'shift; for c; do sh -c "$$c" || exit 1; done' _)
# Build stages use every CPU, or share the jobs of an outer "make -j".
JOBS        ?= $(shell nproc)
PAR          = $(if $(findstring jobserver,$(MAKEFLAGS)),,-j$(JOBS))

PREFIX ?= $(HOME)/.local
BINDIR ?= $(PREFIX)/bin
LIBTAM_PREFIX ?= $(HOME)/.local
BUILD ?= build
VERSION := $(shell cat VERSION)

ifneq ($(wildcard $(LIBTAM_PREFIX)/include/tam.h),)
LIBTAM_INC ?= $(LIBTAM_PREFIX)/include
LIBTAM ?= $(LIBTAM_PREFIX)/lib/libtam-render.a $(LIBTAM_PREFIX)/lib/libtam.a
else
LIBTAM_INC ?= ../libtam/include
LIBTAM ?= ../libtam/build/libtam-render.a ../libtam/build/libtam.a
endif
# The document source, layout and Markdown/HTML/Mermaid renderers are
# libtam-render (libtam 0.13.0), linked before libtam.

CPPFLAGS += -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
            -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 \
            -Iinclude -I$(LIBTAM_INC) \
            -DKNOX_VERSION='"$(VERSION)"'
CFLAGS ?= -O2 -g
override CFLAGS += -std=c17 -Wall -Wextra -Wpedantic -Wshadow -Wvla

CORE_OBJECTS = $(addprefix $(BUILD)/,git.o graph.o explorer.o keymap.o syntax.o viewer.o pane.o workbench.o)
OBJECTS = $(BUILD)/main.o $(CORE_OBJECTS)

all:
	+@$(RUN_SESSION) "tam-knox: all" $(MAKE) --no-print-directory _all

_all:
	+@$(RUN_STAGE) "Build tam-knox" $(MAKE) $(PAR) --no-print-directory $(BUILD)/tam-knox

libtam-check:
	@printf '#include <tam.h>\n#if TAM_VERSION_MAJOR == 0 && TAM_VERSION_MINOR < 32\n#error libtam 0.32.0 or later required\n#endif\n#include <tam_render.h>\n' | $(CC) $(CPPFLAGS) -x c -fsyntax-only - || { echo 'tam-knox requires libtam 0.32.0 or later, with libtam-render' >&2; exit 1; }

$(OBJECTS): | libtam-check

$(BUILD)/tam-knox: $(OBJECTS) $(LIBTAM)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LIBTAM)

$(BUILD)/%.o: src/%.c VERSION
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c -o $@ $<

$(BUILD)/test-graph: tests/test-graph.c $(CORE_OBJECTS) $(LIBTAM)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $^

$(BUILD)/test-git: tests/test-git.c $(CORE_OBJECTS) $(LIBTAM)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $^

$(BUILD)/test-syntax-render: tests/test-syntax-render.c $(CORE_OBJECTS) $(LIBTAM)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $^

$(BUILD)/test-p3: tests/test-p3.c $(CORE_OBJECTS) $(LIBTAM)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $^

$(BUILD)/test-pty: tests/test-pty.c tests/pty-settle.h VERSION | libtam-check
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LIBTAM)

test:
	+@$(RUN_SESSION) "tam-knox: test" $(MAKE) --no-print-directory _test

_test:
	+@$(RUN_STAGE) "Build test suite" $(MAKE) $(PAR) --no-print-directory $(BUILD)/tam-knox $(BUILD)/test-graph $(BUILD)/test-git $(BUILD)/test-syntax-render $(BUILD)/test-p3 $(BUILD)/test-pty
	@$(RUN_STAGE) "Unit tests" sh -c '$(BUILD)/test-graph && $(BUILD)/test-git && $(BUILD)/test-syntax-render && $(BUILD)/test-p3'
	@$(RUN_STAGE) "PTY tests" $(BUILD)/test-pty $(BUILD)/tam-knox
	@$(RUN_STAGE) "CLI tests" sh tests/cli.sh $(BUILD)/tam-knox $(VERSION)

sanitize:
	+@$(RUN_SESSION) "tam-knox: sanitize" $(MAKE) --no-print-directory _sanitize

_sanitize:
	+$(MAKE) --no-print-directory BUILD=build/sanitize \
	  CFLAGS='-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie' \
	  LDFLAGS='-fsanitize=address,undefined -no-pie' _test

install:
	+@$(RUN_SESSION) "tam-knox: install" $(MAKE) --no-print-directory _install

_install:
	+@$(RUN_STAGE) "Build tam-knox" $(MAKE) $(PAR) --no-print-directory $(BUILD)/tam-knox
	@$(RUN_STAGE) "Install tam-knox" install -Dm755 $(BUILD)/tam-knox $(DESTDIR)$(BINDIR)/tam-knox

uninstall:
	+@$(RUN_SESSION) "tam-knox: uninstall" $(MAKE) --no-print-directory _uninstall

_uninstall:
	@$(RUN_STAGE) "Uninstall tam-knox" rm -f $(DESTDIR)$(BINDIR)/tam-knox

clean:
	+@$(RUN_SESSION) "tam-knox: clean" $(MAKE) --no-print-directory _clean

_clean:
	@$(RUN_STAGE) "Remove build output" rm -rf build

.PHONY: all _all test _test sanitize _sanitize install _install uninstall _uninstall clean _clean libtam-check

-include $(OBJECTS:.o=.d)
