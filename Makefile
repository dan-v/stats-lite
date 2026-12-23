# Stats Lite: builds with the Command Line Tools only (no Xcode project).
#
#   make            build/StatsLite.app (release, ad-hoc signed)
#   make dev        the same under a bundle ID of its own: other settings, history and login item
#   make test       unit tests, under the address and undefined behavior sanitizers
#   make scratch    the programs in tools/scratch
BUILD    ?= build
APP      := $(BUILD)/StatsLite.app
BIN      := $(APP)/Contents/MacOS/StatsLite
CORE     := $(wildcard src/core/*.c)
APPSRC   := $(wildcard src/app/*.m)
BUNDLE_ID ?= dev.statslite.app
ARCH     ?= arm64
STRIP    ?= strip -x
MINOS    := 13.0
CFLAGS   := $(EXTRA) -Isrc/core -arch $(ARCH) -mmacosx-version-min=$(MINOS) -O3 -flto -fvisibility=hidden -fno-common \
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
	plutil -replace CFBundleIdentifier -string $(BUNDLE_ID) $(APP)/Contents/Info.plist
	codesign --force --sign - --options runtime $(APP)

dev:
	$(MAKE) BUILD=build/dev BUNDLE_ID=dev.statslite.dev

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

.PHONY: all dev test scratch clean
