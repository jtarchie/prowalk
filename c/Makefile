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
CFLAGS  += -std=c17 $(OPT) -g $(WARN) -ffp-contract=fast -Isrc -isystem vendor/stb -D_DEFAULT_SOURCE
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

.DELETE_ON_ERROR:
.PHONY: all test golden fmt fmt-check lint tidy cppcheck clean asan prowalk

all: $(BUILD)/prowalk

# Vendored code builds without our warning set and stays out of format and lint: it isn't ours to restyle.
VENDOR_OBJ := $(BUILD)/vendor/stb_impl.o
$(VENDOR_OBJ): vendor/stb/stb_impl.c vendor/stb/stb_image_write.h vendor/stb/png_write.h
	@mkdir -p $(@D)
	$(CC) -std=c17 $(OPT) -Ivendor/stb -c $< -o $@

$(BUILD)/libprowalk.a: $(SRC:%.c=$(BUILD)/%.o) $(VENDOR_OBJ)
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
	$(LLVM)/clang-tidy --quiet src/main.c -- $(CFLAGS) -isystem vendor/raylib/src
endif

cppcheck:
	cppcheck --quiet --error-exitcode=1 --enable=warning,performance,portability --inline-suppr \
	  --suppress=missingIncludeSystem -U__EMSCRIPTEN__ -Isrc $(SRC)

lint: fmt-check tidy cppcheck

clean:
	rm -rf build build-asan build-web

# ---------- the game itself: native via brew's raylib for quick runs, web via raylib built from vendor/ with emcc ----------

RAYLIB_NATIVE ?= /opt/homebrew/opt/raylib
NATIVE_LIBS   := $(RAYLIB_NATIVE)/lib/libraylib.a -framework Cocoa -framework IOKit -framework CoreVideo \
                 -framework OpenGL -framework QuartzCore -framework Metal -framework CoreAudio -framework AudioToolbox -framework CoreFoundation
APP_SRC       := src/main.c
# The commit, with + when the tree has uncommitted changes; main.c rebuilds every time so it is never stale.
VERSION       := $(shell git rev-parse --short HEAD 2>/dev/null || echo dev)$(shell git diff --quiet HEAD 2>/dev/null || echo +)
VERSION_DEF   := -DPROWALK_VERSION='"$(VERSION)"'
.PHONY: FORCE
FORCE:

$(BUILD)/prowalk: $(APP_SRC) $(BUILD)/libprowalk.a FORCE
	$(CC) $(CFLAGS) $(VERSION_DEF) -isystem $(RAYLIB_NATIVE)/include $(APP_SRC) $(BUILD)/libprowalk.a -o $@ $(NATIVE_LIBS) $(LDLIBS)

WEB      := build-web
RL       := vendor/raylib/src
RL_OBJS  := $(patsubst %,$(WEB)/raylib/%.o,rcore rshapes rtextures rtext raudio)
WEB_OPT  ?= -O3
# WEB_THREADS=1 (with its own WEB dir) builds for browsers that allow shared memory: every object needs -pthread, and
# the workers must exist before the first frame, since the page's own thread can't wait for one to start.
WEB_PT   := $(if $(WEB_THREADS),-pthread,)
WEB_LINK := $(if $(WEB_THREADS),-pthread -sPTHREAD_POOL_SIZE=12,)
# EM_ASM and EM_JS need GNU extensions, so the web objects build as gnu17; native stays strict c17
WEB_CF   := -std=gnu17 $(WEB_OPT) $(WARN) -ffp-contract=fast -Isrc -isystem $(RL) -isystem vendor/stb -D_DEFAULT_SOURCE -msimd128 $(WEB_PT)

$(WEB)/raylib/%.o: $(RL)/%.c
	@mkdir -p $(@D)
	emcc -O2 $(WEB_PT) -DPLATFORM_WEB -DGRAPHICS_API_OPENGL_ES2 -c $< -o $@

$(WEB)/obj/%.o: src/%.c $(wildcard src/*.h)
	@mkdir -p $(@D)
	emcc $(WEB_CF) -c $< -o $@

$(WEB)/obj/main.o: src/main.c $(wildcard src/*.h) FORCE
	@mkdir -p $(@D)
	emcc $(WEB_CF) $(VERSION_DEF) -c $< -o $@

$(WEB)/obj/stb_impl.o: vendor/stb/stb_impl.c
	@mkdir -p $(@D)
	emcc -std=c17 $(WEB_OPT) $(WEB_PT) -Ivendor/stb -c $< -o $@

WEB_OBJS := $(patsubst src/%.c,$(WEB)/obj/%.o,$(wildcard src/*.c)) $(WEB)/obj/stb_impl.o

$(WEB)/index.html: $(WEB_OBJS) $(RL_OBJS) web/shell.html
	emcc $(WEB_OPT) $(WEB_LINK) $(WEB_OBJS) $(RL_OBJS) -o $@ -sUSE_GLFW=3 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=2MB \
	  -sEXPORTED_RUNTIME_METHODS=callMain,FS,UTF8ToString -sINITIAL_MEMORY=128MB --shell-file web/shell.html

.PHONY: web serve
web: $(WEB)/index.html

serve: web
	python3 tools/serve.py 8642 $(WEB)

$(BUILD)/shot: tools/shot.c $(BUILD)/libprowalk.a
	$(CC) $(CFLAGS) $< $(BUILD)/libprowalk.a -o $@ $(LDLIBS)

# The gate before every commit: warnings-as-errors build, format, clang-tidy, cppcheck, tests, and tests under sanitizers.
# Hot-path timings, the twin of `go test ./game -bench .`; not part of check, since it measures rather than judges.
.PHONY: bench
bench: $(BUILD)/tests/game_bench
	$(BUILD)/tests/game_bench

.PHONY: check
check: fmt-check tidy cppcheck test asan

# raylib's source is fetched at a pinned version and checked against its hash rather than committed (14 MB).
RAYLIB_VERSION := 6.2
RAYLIB_SHA256  := df7a13129b1bec9e73a6962efff170beba310ee6eab8f94cd000b7316b4db5ee
$(RL)/raylib.h:
	@mkdir -p vendor/raylib-dl
	curl -sSfL -o vendor/raylib-dl/raylib.tar.gz https://github.com/raysan5/raylib/archive/refs/tags/$(RAYLIB_VERSION).tar.gz
	echo "$(RAYLIB_SHA256)  vendor/raylib-dl/raylib.tar.gz" | shasum -a 256 -c -
	tar xzf vendor/raylib-dl/raylib.tar.gz -C vendor/raylib-dl raylib-$(RAYLIB_VERSION)/src raylib-$(RAYLIB_VERSION)/LICENSE
	rm -rf vendor/raylib && mv vendor/raylib-dl/raylib-$(RAYLIB_VERSION) vendor/raylib && rm -rf vendor/raylib-dl
$(RL_OBJS): $(RL)/raylib.h

# Before/after screenshots: the Go build against the C build, pixel for pixel.
.PHONY: compare
compare: $(BUILD)/shot
	BUILD=$(BUILD) tools/compare.sh

# The web build as one lossless PNG plus a page made from web/shell.html and web/pack.js, for image-only hosts.
# The page asks for the PNG by its hash, so a new build is never served from a stale cache.
.PHONY: pack
WEB_MT := $(WEB)-mt
pack: web
	$(MAKE) web WEB=$(WEB_MT) WEB_THREADS=1
	python3 tools/pngpack.py $(WEB)/prowalk.png $(WEB)/index.js $(WEB)/index.wasm
	python3 tools/pngpack.py $(WEB)/prowalk-mt.png $(WEB_MT)/index.js $(WEB_MT)/index.wasm
	python3 tools/packpage.py web/shell.html web/pack.js $(WEB)/prowalk.png $(WEB)/prowalk-mt.png \
	  $(WEB)/pack.html $(WEB)/prowalk-boot.js $(WEB)/prowalk-fn.js
	mkdir -p $(WEB)/assets
	cp web/prowalk-icon-192.png web/prowalk-icon-512.png $(WEB)/prowalk.png $(WEB)/prowalk-mt.png $(WEB)/assets/
	cp web/prowalk-manifest.json $(WEB)/
