LUA ?= lua5.5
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
DATADIR ?= $(PREFIX)/share
BUILD ?= build
PKG_CONFIG ?= pkg-config
VERSION := $(shell tr -d '[:space:]' < VERSION)

LIBTAM_MIN = 0.64.1
# Where libtam is: LIBTAM_PREFIX when you name it, then PKG_CONFIG_PATH, then
# the development install in ~/.local.
ifneq ($(LIBTAM_PREFIX),)
ifeq ($(wildcard $(LIBTAM_PREFIX)/lib/pkgconfig/libtam.pc),)
$(error LIBTAM_PREFIX=$(LIBTAM_PREFIX) has no lib/pkgconfig/libtam.pc)
endif
endif
export PKG_CONFIG_PATH := $(if $(LIBTAM_PREFIX),$(LIBTAM_PREFIX)/lib/pkgconfig:)$(if $(PKG_CONFIG_PATH),$(PKG_CONFIG_PATH):)$(HOME)/.local/lib/pkgconfig
# Where tam-atom is: ATOM_PREFIX when you name it, then PKG_CONFIG_PATH, then
# the development install in ~/.local.
ifneq ($(ATOM_PREFIX),)
ifeq ($(wildcard $(ATOM_PREFIX)/include/atom/grid.h),)
$(error ATOM_PREFIX=$(ATOM_PREFIX) has no include/atom/grid.h)
endif
endif
ATOM_PREFIX ?= $(or $(shell $(PKG_CONFIG) --variable=prefix tam-atom 2>/dev/null),$(HOME)/.local)
ATOM_CFLAGS := -I$(ATOM_PREFIX)/include
LIBATOM ?= $(ATOM_PREFIX)/lib/libatom.a
ifeq ($(filter clean _clean uninstall _uninstall,$(MAKECMDGOALS)),)
LIBTAM_OK := $(shell $(PKG_CONFIG) --atleast-version=$(LIBTAM_MIN) libtam-tui 2>/dev/null && echo yes)
ifeq ($(LIBTAM_OK),)
$(error tam-knox needs libtam $(LIBTAM_MIN) or later with libtam-tui; install it, or add its pkg-config directory to PKG_CONFIG_PATH)
endif
LIBTAM_RENDER_OK := $(shell $(PKG_CONFIG) --atleast-version=$(LIBTAM_MIN) libtam-render 2>/dev/null && echo yes)
ifeq ($(LIBTAM_RENDER_OK),)
$(error tam-knox needs libtam-render $(LIBTAM_MIN) or later; install it, or add its pkg-config directory to PKG_CONFIG_PATH)
endif
ATOM_OK := $(shell test -f $(ATOM_PREFIX)/include/atom/grid.h && grep -q atom_guide_bind $(ATOM_PREFIX)/include/atom/bars.h 2>/dev/null && echo yes)
ifeq ($(ATOM_OK),)
$(error tam-knox needs tam-atom 0.6.41 or later; set ATOM_PREFIX to where it is installed)
endif
LIBTAM_CFLAGS := $(shell $(PKG_CONFIG) --cflags libtam-tui libtam-render)
LIBTAM_LIBS := $(shell $(PKG_CONFIG) --libs libtam-render libtam-tui)
# Relink when an installed static library changes.
LIBTAM_ARCHIVES := $(shell $(PKG_CONFIG) --variable=archives libtam-tui) $(shell $(PKG_CONFIG) --variable=libdir libtam-render)/libtam-render.a
endif
LIBTAM ?= $(LIBTAM_ARCHIVES)
LIBS = $(LIBATOM) $(LIBTAM_LIBS) $(LIBTAM_ARCHIVES) -lm

CPPFLAGS += -D_POSIX_C_SOURCE=200809L -D_XOPEN_SOURCE=700 \
            -D_GNU_SOURCE -D_FILE_OFFSET_BITS=64 \
            -Iinclude $(LIBTAM_CFLAGS) $(ATOM_CFLAGS) \
            -DKNOX_VERSION='"$(VERSION)"'
CFLAGS ?= -O2 -g
override CFLAGS += -std=c17 -Wall -Wextra -Wpedantic -Wshadow -Wvla

CORE_OBJECTS = $(addprefix $(BUILD)/,git.o graph.o explorer.o keymap.o syntax.o viewer.o pane.o \
  binds.o ui.o preview.o draw.o draw_doc.o actions.o git_actions.o run.o window.o print.o)
OBJECTS = $(BUILD)/main.o $(CORE_OBJECTS)
TAM_PANE ?= ../tam-pane/build/tam-pane

all:
	+@$(RUN_SESSION) "tam-knox: all" $(MAKE) --no-print-directory _all

_all:
	+@$(RUN_STAGE) "Build tam-knox" $(MAKE) $(PAR) --no-print-directory $(BUILD)/tam-knox

$(OBJECTS): | VERSION

$(BUILD)/tam-knox: $(OBJECTS) $(LIBATOM) $(LIBTAM)
	$(CC) $(LDFLAGS) -o $@ $(OBJECTS) $(LIBS)

# These print the version.
$(BUILD)/main.o $(BUILD)/draw.o $(BUILD)/window.o: VERSION

$(BUILD)/%.o: src/%.c Makefile
	@mkdir -p $(@D)
	$(CC) $(CPPFLAGS) $(CFLAGS) -MMD -MP -c -o $@ $<

$(BUILD)/test-graph: tests/test-graph.c $(CORE_OBJECTS) $(LIBATOM) $(LIBTAM)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(filter-out %.a,$^) $(LIBS)

$(BUILD)/test-git: tests/test-git.c tests/scratch.h $(CORE_OBJECTS) $(LIBATOM) $(LIBTAM)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(filter-out %.h %.a,$^) $(LIBS)

$(BUILD)/test-syntax-render: tests/test-syntax-render.c $(CORE_OBJECTS) $(LIBATOM) $(LIBTAM)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(filter-out %.a,$^) $(LIBS)

$(BUILD)/test-p3: tests/test-p3.c tests/scratch.h $(CORE_OBJECTS) $(LIBATOM) $(LIBTAM)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $(filter-out %.h %.a,$^) $(LIBS)

$(BUILD)/test-ui: tests/test-ui.c tests/scratch.h $(CORE_OBJECTS) $(LIBATOM) $(LIBTAM)
	$(CC) $(CPPFLAGS) -Isrc $(CFLAGS) $(LDFLAGS) -o $@ $(filter-out %.h %.a,$^) $(LIBS)

$(BUILD)/test-window: tests/test-window.c tests/private_home.h tests/scratch.h $(CORE_OBJECTS) $(LIBATOM) $(LIBTAM)
	$(CC) $(CPPFLAGS) -Isrc $(CFLAGS) $(LDFLAGS) -o $@ $(filter-out %.h %.a,$^) $(LIBS)

$(BUILD)/test-pty: tests/test-pty.c tests/pty-settle.h tests/scratch.h $(LIBTAM)
	$(CC) $(CPPFLAGS) $(CFLAGS) $(LDFLAGS) -o $@ $< $(LIBTAM_LIBS) $(LIBTAM_ARCHIVES)

test:
	+@$(RUN_SESSION) "tam-knox: test" $(MAKE) --no-print-directory _test

_test:
	+@$(RUN_STAGE) "Build test suite" $(MAKE) $(PAR) --no-print-directory $(BUILD)/tam-knox $(BUILD)/test-graph $(BUILD)/test-git $(BUILD)/test-syntax-render $(BUILD)/test-p3 $(BUILD)/test-ui $(BUILD)/test-window $(BUILD)/test-pty
	@$(RUN_STAGE) "Unit tests" sh -c '$(BUILD)/test-graph && $(BUILD)/test-git && $(BUILD)/test-syntax-render && $(BUILD)/test-p3 && $(BUILD)/test-ui && $(BUILD)/test-window'
	@$(RUN_STAGE) "PTY tests" $(BUILD)/test-pty $(BUILD)/tam-knox
	@$(RUN_STAGE) "CLI tests" sh tests/cli.sh $(BUILD)/tam-knox $(VERSION)
ifeq ($(KNOX_SANITIZE),)
	@$(RUN_STAGE) "Headless window check" sh tests/headless.sh $(BUILD)/tam-knox $(TAM_PANE)
endif

sanitize:
	+@$(RUN_SESSION) "tam-knox: sanitize" $(MAKE) --no-print-directory _sanitize

_sanitize:
	+$(MAKE) --no-print-directory BUILD=build/sanitize \
	  CFLAGS='-O1 -g -fsanitize=address,undefined -fno-sanitize-recover=all -fno-omit-frame-pointer -fno-pie' \
	  LDFLAGS='-fsanitize=address,undefined -no-pie' KNOX_SANITIZE=1 _test

install:
	+@$(RUN_SESSION) "tam-knox: install" $(MAKE) --no-print-directory _install

_install:
	+@$(RUN_STAGE) "Build tam-knox" $(MAKE) $(PAR) --no-print-directory $(BUILD)/tam-knox
	@$(RUN_STAGE) "Install tam-knox" install -Dm755 $(BUILD)/tam-knox $(DESTDIR)$(BINDIR)/tam-knox
	@$(RUN_STAGE) "Install desktop file" install -Dm644 data/tam-knox.desktop $(DESTDIR)$(DATADIR)/applications/tam-knox.desktop

uninstall:
	+@$(RUN_SESSION) "tam-knox: uninstall" $(MAKE) --no-print-directory _uninstall

_uninstall:
	@$(RUN_STAGE) "Uninstall tam-knox" rm -f $(DESTDIR)$(BINDIR)/tam-knox $(DESTDIR)$(DATADIR)/applications/tam-knox.desktop

clean:
	+@$(RUN_SESSION) "tam-knox: clean" $(MAKE) --no-print-directory _clean

_clean:
	@$(RUN_STAGE) "Remove build output" rm -rf build

.PHONY: all _all test _test sanitize _sanitize install _install uninstall _uninstall clean _clean

-include $(OBJECTS:.o=.d)
