# Stats Lite: builds with the Command Line Tools only (no Xcode project).
#
#   make            build/StatsLite.app (release, ad-hoc signed)
#   make dev        the same under a bundle ID of its own: other settings, history and login item
#   make test       unit tests, under the address and undefined behavior sanitizers
#   make pictures   docs/*.png, from invented data
#   make check      our readings next to those of Apple's own tools (about a minute)
#   make bench      what the core costs, without the app (about 90 s)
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

# Replaces an installed copy. Quit it first, or the old one keeps running.
install: all
	rm -rf "/Applications/Stats Lite.app"
	ditto $(APP) "/Applications/Stats Lite.app"

dev:
	$(MAKE) BUILD=build/dev BUNDLE_ID=dev.statslite.dev

# Every tests/test_x.c is a program of its own. The core is a library here, so a test that
# brings its own version of a module (see test_apps.c) gets that instead of the real one.
TESTS     := $(patsubst tests/%,%,$(basename $(wildcard tests/test_*.[cm])))
TESTFLAGS := -Isrc/core -Isrc/app -Itools -mmacosx-version-min=$(MINOS) -O1 -g -Wall -Wextra -Wno-unused-parameter \
             -Wno-missing-field-initializers -fsanitize=address,undefined -fno-sanitize-recover=undefined

test: $(TESTS:%=build/tests/%.ok)

build/tests/%.ok: build/tests/%
	@out=$$($< 2>&1); code=$$?; printf '%-18s %s\n' $* "$$out"; [ $$code = 0 ] && touch $@

build/tests/core/%.o: src/core/%.c src/core/*.h Makefile
	@mkdir -p $(dir $@)
	@clang $(TESTFLAGS) -c $< -o $@

build/tests/libcore.a: $(CORE:src/core/%.c=build/tests/core/%.o)
	@rm -f $@ && ar rc $@ $^ 2>/dev/null

build/tests/test_preferences: tests/test_preferences.m src/app/Preferences.m build/tests/libcore.a tests/test.h
	@clang $(TESTFLAGS) -fobjc-arc $< src/app/Preferences.m build/tests/libcore.a $(FRAMEWORKS) -o $@

build/tests/test_%: tests/test_%.c build/tests/libcore.a tests/test.h tools/demo.c
	@clang $(TESTFLAGS) $< tools/demo.c build/tests/libcore.a $(FRAMEWORKS) -o $@

.SECONDARY:

check:
	tools/check.sh

bench: build/bench
	./build/bench ops
	./build/bench engine

build/bench: bench/bench.c bench/meter.h tools/demo.c $(CORE) src/core/*.h Makefile
	@mkdir -p $(dir $@)
	clang $(CFLAGS) -Itools $< tools/demo.c $(CORE) $(LDFLAGS) -o $@

pictures: build/snapshot
	./build/snapshot docs

build/snapshot: tools/snapshot.c tools/demo.c $(CORE) src/core/*.h tools/demo.h Makefile
	@mkdir -p $(dir $@)
	clang $(CFLAGS) -Itools $< tools/demo.c $(CORE) $(LDFLAGS) -framework ImageIO -o $@

clean:
	rm -rf build

.PHONY: all install dev test check bench pictures clean
