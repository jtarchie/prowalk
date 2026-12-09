# Built with zig cc so one toolchain cross-compiles every desktop target; emcc builds the web.
ifeq ($(origin CC),default)
CC      := zig cc
endif
LLVM    ?= /opt/homebrew/opt/llvm/bin
OPT     ?= -O2
WARN    := -Wall -Wextra -Wpedantic -Werror -Wconversion -Wshadow -Wdouble-promotion -Wstrict-prototypes \
           -Wmissing-prototypes -Wvla -Wimplicit-fallthrough -Wcast-qual -Wundef -Wnull-dereference \
           -Wno-gnu-zero-variadic-macro-arguments
# fp-contract=fast matches Go on arm64, which fuses x*y+z across statements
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

.PHONY: all test golden fmt fmt-check lint tidy cppcheck clean asan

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
	$(LLVM)/clang-tidy --quiet $(SRC) -- $(CFLAGS)

cppcheck:
	cppcheck --quiet --error-exitcode=1 --enable=warning,performance,portability --inline-suppr \
	  --suppress=missingIncludeSystem -Isrc $(SRC)

lint: fmt-check tidy cppcheck

clean:
	rm -rf build build-asan
