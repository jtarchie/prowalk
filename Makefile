# Built with zig cc so one toolchain cross-compiles every desktop target; emcc builds the web.
ifeq ($(origin CC),default)
CC      := zig cc
endif
UNAME   := $(shell uname -s)
# clang-format, clang-tidy and the sanitizer build come from LLVM: brew's on a Mac, the system's elsewhere
ifeq ($(UNAME),Darwin)
LLVM    ?= /opt/homebrew/opt/llvm/bin
else
LLVM    ?= /usr/bin
endif
OPT     ?= -O2
GEN     := build/gen
RL      := vendor/raylib/src
WARN    := -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow -Wdouble-promotion -Wstrict-prototypes \
           -Wmissing-prototypes -Wvla -Wimplicit-fallthrough -Wcast-qual -Wundef -Wnull-dereference \
           -Wno-gnu-zero-variadic-macro-arguments
# fp-contract=fast lets clang fuse multiply-adds where the hardware has them; so floats differ in the last bits between machines
CFLAGS  += -std=c17 $(OPT) -g $(WARN) -ffp-contract=fast -Isrc -I$(GEN) -isystem vendor/stb -isystem vendor/lua -D_DEFAULT_SOURCE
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
.PHONY: all test fmt fmt-check lint lualint tidy cppcheck clean asan tsan prowalk

all: $(BUILD)/prowalk

# Vendored code builds without our warning set and stays out of format and lint: it isn't ours to restyle.
LUA_SRC    := $(wildcard vendor/lua/*.c)
VENDOR_OBJ := $(BUILD)/vendor/stb_impl.o $(LUA_SRC:%.c=$(BUILD)/%.o)
$(BUILD)/vendor/stb_impl.o: vendor/stb/stb_impl.c vendor/stb/stb_image_write.h vendor/stb/png_write.h
	@mkdir -p $(@D)
	$(CC) -std=c17 $(OPT) -Ivendor/stb -c $< -o $@
# Lua runs the behaviour scripts in scripts/; the rule is more specific than the one for our own sources, so it wins.
$(BUILD)/vendor/lua/%.o: vendor/lua/%.c $(wildcard vendor/lua/*.h)
	@mkdir -p $(@D)
	$(CC) -std=c17 $(OPT) -c $< -o $@

$(BUILD)/libprowalk.a: $(SRC:%.c=$(BUILD)/%.o) $(VENDOR_OBJ)
	@mkdir -p $(@D)
	rm -f $@ && ar rcs $@ $^

# The scripts are compiled in as bytes, so the game has its animals wherever it is started; a file on disk overrides.
$(GEN)/%_lua.h: scripts/%.lua
	@mkdir -p $(@D)
	cd scripts && xxd -i $*.lua > $(abspath $@)
GEN_H := $(patsubst scripts/%.lua,$(GEN)/%_lua.h,$(wildcard scripts/*.lua))

$(BUILD)/src/game_script.o: $(GEN_H)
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
	ASAN_OPTIONS=detect_leaks=1 LSAN_OPTIONS=suppressions=tools/lsan.supp $(MAKE) test BUILD=build-asan OPT="-O1 -fsanitize=address,undefined -fno-omit-frame-pointer" CC=$(LLVM)/clang \
	  LDLIBS="-lm -lpthread -fsanitize=address,undefined"

# The thread sanitizer cannot share a build with the address one, so the suite runs a third time for races.
tsan:
	$(MAKE) test BUILD=build-tsan OPT="-O1 -fsanitize=thread -fno-omit-frame-pointer" CC=$(LLVM)/clang \
	  LDLIBS="-lm -lpthread -fsanitize=thread"

fmt:
	$(LLVM)/clang-format -i src/*.c src/*.h tests/*.c tests/*.h $(wildcard tools/*.c)
	stylua scripts

fmt-check:
	$(LLVM)/clang-format --dry-run -Werror src/*.c src/*.h tests/*.c tests/*.h $(wildcard tools/*.c)

tidy: $(RL)/raylib.h $(GEN_H)
	$(LLVM)/clang-tidy --quiet $(SRC) $(wildcard tools/*.c) -- $(CFLAGS)
ifndef PKGS
	$(LLVM)/clang-tidy --quiet src/main.c -- $(CFLAGS) -isystem vendor/raylib/src
endif

cppcheck: $(GEN_H)
	cppcheck --quiet --error-exitcode=1 --enable=warning,performance,portability --inline-suppr \
	  --suppress=missingIncludeSystem -U__EMSCRIPTEN__ -Isrc -I$(GEN) $(SRC)

# The scripts are written by people who may never run a compiler: luacheck catches a misspelt name before the game does.
lualint:
	luacheck -q scripts
	stylua --check scripts

lint: fmt-check tidy cppcheck lualint

clean:
	rm -rf build build-asan build-tsan build-web build-web-mt

# ---------- the game itself: raylib is built from vendor/ for the desktop (its own Makefile) and for the web (emcc) ----------

RL_NATIVE     := $(BUILD)/raylib/libraylib.a
ifeq ($(UNAME),Darwin)
NATIVE_LIBS   := -framework Cocoa -framework IOKit -framework CoreVideo -framework OpenGL -framework QuartzCore -framework CoreAudio \
                 -framework AudioToolbox -framework CoreFoundation
else
NATIVE_LIBS   := -lGL -lX11 -ldl -lrt
endif
# raylib builds with the system compiler: its Makefile knows that one, and zig's objective-c for GLFW on a Mac is fussy
$(RL_NATIVE): $(RL)/raylib.h
	@mkdir -p $(@D)
	$(MAKE) -C $(RL) clean >/dev/null
	$(MAKE) -C $(RL) PLATFORM=PLATFORM_DESKTOP CC=cc RAYLIB_RELEASE_PATH=$(abspath $(@D))
APP_SRC       := src/main.c
# The commit, with + when the tree has uncommitted changes; main.c rebuilds every time so it is never stale.
VERSION       := $(shell git rev-parse --short HEAD 2>/dev/null || echo dev)$(shell git diff --quiet HEAD 2>/dev/null || echo +)
VERSION_DEF   := -DPROWALK_VERSION='"$(VERSION)"'
.PHONY: FORCE
FORCE:

$(BUILD)/prowalk: $(APP_SRC) $(BUILD)/libprowalk.a $(RL_NATIVE) FORCE
	$(CC) $(CFLAGS) $(VERSION_DEF) -isystem $(RL) $(APP_SRC) $(BUILD)/libprowalk.a $(RL_NATIVE) -o $@ $(NATIVE_LIBS) $(LDLIBS)

.PHONY: run
run: $(BUILD)/prowalk
	$(BUILD)/prowalk

WEB      := build-web
WEB_MT   := $(WEB)-mt
RL_OBJS  := $(patsubst %,$(WEB)/raylib/%.o,rcore rshapes rtextures rtext raudio)
WEB_OPT  ?= -O3
# WEB_THREADS=1 (with its own WEB dir) builds for browsers that allow shared memory: every object needs -pthread, and
# the workers must exist before the first frame, since the page's own thread can't wait for one to start.
WEB_PT   := $(if $(WEB_THREADS),-pthread,)
WEB_LINK := $(if $(WEB_THREADS),-pthread -sPTHREAD_POOL_SIZE=12 -sAUDIO_WORKLET=1 -sWASM_WORKERS=1,)
# EM_ASM and EM_JS need GNU extensions, so the web objects build as gnu17; native stays strict c17
WEB_CF   := -std=gnu17 $(WEB_OPT) $(WARN) -ffp-contract=fast -Isrc -I$(GEN) -isystem $(RL) -isystem vendor/stb -isystem vendor/lua -D_DEFAULT_SOURCE -msimd128 $(WEB_PT)

$(WEB)/raylib/%.o: $(RL)/%.c
	@mkdir -p $(@D)
	emcc -O2 $(WEB_PT) -DPLATFORM_WEB -DGRAPHICS_API_OPENGL_ES2 -c $< -o $@

$(WEB)/obj/game_script.o: $(GEN_H)
$(WEB)/obj/%.o: src/%.c $(wildcard src/*.h)
	@mkdir -p $(@D)
	emcc $(WEB_CF) -c $< -o $@

$(WEB)/obj/main.o: src/main.c $(wildcard src/*.h) FORCE
	@mkdir -p $(@D)
	emcc $(WEB_CF) $(VERSION_DEF) -c $< -o $@

$(WEB)/obj/stb_impl.o: vendor/stb/stb_impl.c
	@mkdir -p $(@D)
	emcc -std=c17 $(WEB_OPT) $(WEB_PT) -Ivendor/stb -c $< -o $@

$(WEB)/lua/%.o: vendor/lua/%.c $(wildcard vendor/lua/*.h)
	@mkdir -p $(@D)
	emcc -std=c17 -O2 $(WEB_PT) -c $< -o $@

WEB_OBJS := $(patsubst src/%.c,$(WEB)/obj/%.o,$(wildcard src/*.c)) $(WEB)/obj/stb_impl.o \
            $(patsubst vendor/lua/%.c,$(WEB)/lua/%.o,$(LUA_SRC))

$(WEB)/index.html: $(WEB_OBJS) $(RL_OBJS) web/shell.html
	emcc $(WEB_OPT) $(WEB_LINK) $(WEB_OBJS) $(RL_OBJS) -o $@ -sUSE_GLFW=3 -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=2MB \
	  -sEXPORTED_RUNTIME_METHODS=callMain,FS,UTF8ToString -sINITIAL_MEMORY=128MB --shell-file web/shell.html

.PHONY: web serve serve-mt
# Two steps: on a fresh checkout raylib's sources don't exist when make reads the rules, so it must fetch, then start over.
web: $(RL)/raylib.h
	$(MAKE) $(WEB)/index.html

# The game in a browser at http://localhost:8642; serve-mt is the build with threads, which is what phones get.
serve: web
	python3 tools/serve.py 8642 $(WEB)

serve-mt:
	$(MAKE) serve WEB=$(WEB_MT) WEB_THREADS=1

# A headless screenshot, no window needed: build/shot SEED FRAMES out.png
.PHONY: shot
shot: $(BUILD)/shot
$(BUILD)/shot: tools/shot.c $(BUILD)/libprowalk.a
	$(CC) $(CFLAGS) $< $(BUILD)/libprowalk.a -o $@ $(LDLIBS)

# Hot-path timings; not part of check, since it measures rather than judges.
.PHONY: bench
bench: $(BUILD)/tests/game_bench
	$(BUILD)/tests/game_bench

# The same timings as wasm under node, nearer what a browser runs; WEB_THREADS=1 (with WEB=$(WEB_MT)) times the threaded build.
.PHONY: bench-web
bench-web: $(WEB)/game_bench.js
	node $<
$(WEB)/game_bench.js: tests/game_bench.c tests/test.h $(filter-out $(WEB)/obj/main.o,$(WEB_OBJS))
	emcc $(WEB_CF) $(WEB_LINK) $(filter %.c %.o,$^) -o $@ -Wno-pthreads-mem-growth -sALLOW_MEMORY_GROWTH=1 -sSTACK_SIZE=2MB -sINITIAL_MEMORY=128MB

# The gate, run once before a commit (make test is the loop while working): warnings-as-errors build, format, clang-tidy, cppcheck, tests, and tests under sanitizers.
.PHONY: check
check: fmt-check tidy cppcheck lualint test asan tsan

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

# Both web builds laid out for the host in build-web/site: the page, and each build's script and module in assets/.
# The files are named by their content, so a new build is never paired with a stale cached half.
.PHONY: site
site: web
	$(MAKE) web WEB=$(WEB_MT) WEB_THREADS=1
	python3 tools/sitepage.py web/shell.html web/load.js $(WEB) $(WEB_MT) $(WEB)/site
