# Stats Lite — build with the Command Line Tools only (no Xcode project).
#
# Work in progress: the core in src/core is new, but src/app/main.m and tests/test_core.c are
# still the ones for the old core. Until they are replaced `make` and `make test` fail; use
# `make scratch`, which builds the programs in tools/scratch against the new core.
#
#   make            build build/StatsLite.app (release, ad-hoc signed)
#   make run        build and launch
#   make test       unit tests for the C core
#   make bench      benchmark against the original (see bench/)
BUILD    ?= build
APP      := $(BUILD)/StatsLite.app
BIN      := $(APP)/Contents/MacOS/StatsLite
CORE     := $(wildcard src/core/*.c)
APPSRC   := $(wildcard src/app/*.m)
ARCH     ?= arm64
STRIP    ?= strip -x
MINOS    := 13.0
DEV      ?= 0
CFLAGS   := $(EXTRA) -DLITE_DEV=$(DEV) -arch $(ARCH) -mmacosx-version-min=$(MINOS) -O3 -flto -fvisibility=hidden -fno-common \
            -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -fstack-protector-strong
OBJCFLAGS:= $(CFLAGS) -fobjc-arc
FRAMEWORKS := -framework AppKit -framework QuartzCore -framework CoreText -framework IOKit \
              -framework SystemConfiguration -framework ServiceManagement -framework CoreServices -framework IOSurface -framework UserNotifications
LDFLAGS  := -arch $(ARCH) -mmacosx-version-min=$(MINOS) -flto -Wl,-dead_strip -Wl,-x $(FRAMEWORKS)

all: $(APP)

$(BIN): $(CORE) $(APPSRC) src/core/*.h Makefile
	@mkdir -p $(dir $@)
	clang $(OBJCFLAGS) $(APPSRC) $(CORE) $(LDFLAGS) -o $@
	$(STRIP) $@

$(APP): $(BIN) resources/Info.plist
	cp resources/Info.plist $(APP)/Contents/Info.plist
	codesign --force --sign - --options runtime $(APP)

run: $(APP)
	-pkill -x StatsLite; open $(APP)

test: build/test_core
	./build/test_core

build/test_core: tests/test_core.c $(CORE) src/core/*.h
	@mkdir -p build
	clang $(CFLAGS) -O1 -fsanitize=address,undefined tests/test_core.c $(CORE) -framework CoreText -framework CoreGraphics \
	  -framework IOKit -framework CoreFoundation -framework SystemConfiguration -framework CoreServices -framework IOSurface -o $@

scratch:
	tools/scratch/build.sh

clean:
	rm -rf build

.PHONY: all run test scratch clean
