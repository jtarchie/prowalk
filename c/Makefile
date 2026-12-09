# Built with zig cc so one toolchain cross-compiles every desktop target; emcc builds the web.
ifeq ($(origin CC),default)
CC      := zig cc
endif
LLVM    ?= /opt/homebrew/opt/llvm/bin
OPT     ?= -O2
WARN    := -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow -Wdouble-promotion -Wstrict-prototypes \
           -Wmissing-prototypes -Wvla -Wimplicit-fallthrough -Wcast-qual -Wundef -Wnull-dereference \
           -Wno-gnu-zero-variadic-macro-arguments
# fp-contract=fast lets clang fuse multiply-adds where the hardware has them; parity with Go is by tolerance, not bits
CFLAGS  += -std=c17 $(OPT) -g $(WARN) -ffp-contract=fast -Isrc -D_DEFAULT_SOURCE
LDLIBS  += -lm -lpthread

# PKGS="art world" limits the build to core plus those packages, in its own build dir, so parallel ports don't collide.
ifdef PKGS
SRC     := src/core.c $(foreach p,$(PKGS),$(wildcard src/$(p)_*.c))
TESTS   := tests/core_test.c $(foreach p,$(PKGS),$(wildcard tests/$(p)_test.c))
BUILD   := build/pkg-$(subst $(eval) ,-,$(PKGS))
else
SRC     := $(filter-out src/main.c src/platform_raylib.c,$(wildcard src/*.c))
TESTS   := $(wildcard tests/*_test.c)
BUILD   := build
endif

.PHONY: all test golden fmt fmt-check lint tidy cppcheck clean asan prowalk

all: $(BUILD)/prowalk

$(BUILD)/libprowalk.a: $(SRC:%.c=$(BUILD)/%.o)
	@mkdir -p $(@D)
	rm -f $@ && ar rcs $@ $^

$(BUILD)/%.o: %.c $(wildcard src/*.h)
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) -c $< -o $@

$(BUILD)/tests/%: tests/%.c $(BUILD)/libprowalk.a tests/test.h
	@mkdir -p $(@D)
	$(CC) $(CFLAGS) $< $(BUILD)/libprowalk.a -o $@ $(LDLIBS)

test: $(TESTS:tests/%.c=$(BUILD)/tests/%)
	@for t in $^; do echo "== $$t"; ./$$t || exit 1; done

# Address and undefined-behaviour sanitizers over the whole suite; slower, so separate from `test`.
asan:
	$(MAKE) test BUILD=build-asan OPT="-O1 -fsanitize=address,undefined -fno-omit-frame-pointer" CC=$(LLVM)/clang \
	  LDLIBS="-lm -lpthread -fsanitize=address,undefined"

# The Go tree is the reference: its golden tests write what the C port must reproduce.
golden:
	cd ../go && GOLDEN=$(CURDIR)/testdata/golden go test ./... -run Golden -count=1

fmt:
	$(LLVM)/clang-format -i src/*.c src/*.h tests/*.c tests/*.h $(wildcard tools/*.c)

fmt-check:
	$(LLVM)/clang-format --dry-run -Werror src/*.c src/*.h tests/*.c tests/*.h $(wildcard tools/*.c)

tidy:
	$(LLVM)/clang-tidy --quiet $(SRC) $(wildcard tools/*.c) -- $(CFLAGS)
ifndef PKGS
	$(LLVM)/clang-tidy --quiet src/main.c -- $(CFLAGS) -Ivendor/raylib/src
endif

cppcheck:
	cppcheck --quiet --error-exitcode=1 --enable=warning,performance,portability --inline-suppr \
	  --suppress=missingIncludeSystem -Isrc $(SRC)

lint: fmt-check tidy cppcheck

clean:
	rm -rf build build-asan build-web

# ---------- the game itself: native via brew's raylib for quick runs, web via raylib built from vendor/ with emcc ----------

RAYLIB_NATIVE ?= /opt/homebrew/opt/raylib
NATIVE_LIBS   := $(RAYLIB_NATIVE)/lib/libraylib.a -framework Cocoa -framework IOKit -framework CoreVideo \
                 -framework OpenGL -framework CoreAudio -framework AudioToolbox -framework CoreFoundation
APP_SRC       := src/main.c

$(BUILD)/prowalk: $(APP_SRC) $(BUILD)/libprowalk.a
	$(CC) $(CFLAGS) -I$(RAYLIB_NATIVE)/include $(APP_SRC) $(BUILD)/libprowalk.a -o $@ $(NATIVE_LIBS) $(LDLIBS)

WEB      := build-web
RL       := vendor/raylib/src
RL_OBJS  := $(patsubst %,$(WEB)/raylib/%.o,rcore rshapes rtextures rtext raudio)
WEB_OPT  ?= -O3
WEB_CF   := -std=c17 $(WEB_OPT) $(WARN) -ffp-contract=fast -Isrc -I$(RL) -D_DEFAULT_SOURCE -msimd128

$(WEB)/raylib/%.o: $(RL)/%.c
	@mkdir -p $(@D)
	emcc -O2 -DPLATFORM_WEB -DGRAPHICS_API_OPENGL_ES2 -c $< -o $@

$(WEB)/obj/%.o: src/%.c $(wildcard src/*.h)
	@mkdir -p $(@D)
	emcc $(WEB_CF) -c $< -o $@

WEB_OBJS := $(patsubst src/%.c,$(WEB)/obj/%.o,$(filter-out src/platform_raylib.c,$(wildcard src/*.c)))

$(WEB)/index.html: $(WEB_OBJS) $(RL_OBJS) web/shell.html
	emcc $(WEB_OPT) $(WEB_OBJS) $(RL_OBJS) -o $@ -sUSE_GLFW=3 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=2MB \
	  -sEXPORTED_RUNTIME_METHODS=callMain -sINITIAL_MEMORY=128MB -lidbfs.js --shell-file web/shell.html

.PHONY: web serve
web: $(WEB)/index.html

serve: web
	python3 tools/serve.py 8642 $(WEB)

$(BUILD)/shot: tools/shot.c $(BUILD)/libprowalk.a
	$(CC) $(CFLAGS) $< $(BUILD)/libprowalk.a -o $@ $(LDLIBS)

# The gate before every commit: warnings-as-errors build, format, clang-tidy, cppcheck, tests, and tests under sanitizers.
.PHONY: check
check: fmt-check tidy cppcheck test asan
