# Stats Lite: builds with the Command Line Tools only (no Xcode project).
#
#   make            build/StatsLite.app (release, ad-hoc signed)
#   make dev        the same under a bundle ID of its own: other settings, history and login item
#   make test       unit tests, under the address and undefined behavior sanitizers
#   make threads    the engine and everybody around it, under the thread sanitizer
#   make leaks      what the tests, the core on this Mac and the app leave behind (about 2 min)
#   make pictures   docs/*.png, from invented data
#   make looks      whether anything looks different than in the last commit, or in SINCE=<commit>
#   make lint       a strict reading of the code: warnings, static analysis, whitespace (under a minute)
#   make check      our readings next to those of Apple's own tools (about a minute)
#   make bench      what the core costs, without the app (about 3 minutes)
#   make cost       whether the core has become dearer, counted instead of measured (seconds)
BUILD    ?= build
APP      := $(BUILD)/StatsLite.app
BIN      := $(APP)/Contents/MacOS/StatsLite
CORE     := $(wildcard src/core/*.c)
APPSRC   := $(wildcard src/app/*.m)
BUNDLE_ID ?= dev.statslite.app
ARCH     ?= arm64
STRIP    ?= strip -x
MINOS    := 13.0
# These fail only `make lint`, so that a newer compiler with new opinions can still build this.
# Conversions that lose something need a cast. Not so a sign, or an int as a float: too many
# are harmless.
WARNINGS := -Wall -Wextra -Wno-unused-parameter -Wno-missing-field-initializers -Wshadow -Wconversion -Wno-sign-conversion \
            -Wno-implicit-int-float-conversion -Wimplicit-fallthrough -Wmissing-prototypes -Wmissing-variable-declarations \
            -Wstrict-prototypes -Wunreachable-code -Wcast-qual -Wimplicit-retain-self
CFLAGS   := $(EXTRA) -Isrc/core -arch $(ARCH) -mmacosx-version-min=$(MINOS) -O3 -flto -fvisibility=hidden -fno-common \
            $(WARNINGS) -fstack-protector-strong
OBJCFLAGS:= $(CFLAGS) -fobjc-arc
FRAMEWORKS := -framework AppKit -framework QuartzCore -framework CoreText -framework IOKit \
              -framework SystemConfiguration -framework ServiceManagement -framework CoreServices -framework IOSurface -framework UserNotifications
LDFLAGS  := -arch $(ARCH) -mmacosx-version-min=$(MINOS) -flto -Wl,-dead_strip -Wl,-x $(FRAMEWORKS)

all: $(APP)

$(BIN): $(CORE) $(APPSRC) $(wildcard src/*/*.h) Makefile
	@mkdir -p $(dir $@)
	clang $(OBJCFLAGS) $(APPSRC) $(CORE) $(LDFLAGS) -o $@
	$(STRIP) $@

$(APP): $(BIN) resources/Info.plist resources/AppIcon.icns
	@mkdir -p $(APP)/Contents/Resources
	cp resources/AppIcon.icns $(APP)/Contents/Resources/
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
TESTS     := $(patsubst tests/%,%,$(basename $(wildcard tests/test_*.[cm] tests/fuzz_*.c)))
SANITIZE  ?= -fsanitize=address,undefined -fno-sanitize-recover=undefined
TESTDIR   ?= build/tests
# What a test may include. The app's own files and the invented machine belong to it, too.
TESTDEPS  := $(wildcard tests/*.h tools/*.[ch] src/app/*.[hm])
TESTFLAGS := -Isrc/core -Isrc/app -Itools -mmacosx-version-min=$(MINOS) -O1 -g $(WARNINGS) $(SANITIZE)

test: $(TESTS:%=$(TESTDIR)/%.ok)

tests: $(TESTS:%=$(TESTDIR)/%)

threads:
	$(MAKE) TESTDIR=build/threads SANITIZE=-fsanitize=thread build/threads/test_threads.ok build/threads/test_engine.ok

# macOS 26 drops connections of its own when its shortcuts service is not running, as in CI.
leaks: all build/bench
	$(MAKE) TESTDIR=build/plain SANITIZE= tests
	@for t in $(TESTS:%=build/plain/%) "build/bench engine 1"; do \
	    MallocStackLogging=1 leaks --exclude='-[LNProcessInstanceRegistryClient makeXPCConnection]' --atExit -- $$t >build/leaks.txt 2>&1 && echo "no leaks  $$t" || { cat build/leaks.txt; echo "LEAKS     $$t"; exit 1; }; \
	done
	tests/smoke.sh $(APP)

$(TESTDIR)/%.ok: $(TESTDIR)/%
	@out=$$($< 2>&1); code=$$?; printf '%-18s %s\n' $* "$$out"; [ $$code = 0 ] && touch $@

$(TESTDIR)/core/%.o: src/core/%.c src/core/*.h Makefile
	@mkdir -p $(dir $@)
	@clang $(TESTFLAGS) -c $< -o $@

$(TESTDIR)/libcore.a: $(CORE:src/core/%.c=$(TESTDIR)/core/%.o)
	@rm -f $@ && ar rc $@ $^ 2>/dev/null

$(TESTDIR)/test_preferences: tests/test_preferences.m $(TESTDIR)/libcore.a $(TESTDEPS)
	@clang $(TESTFLAGS) -fobjc-arc $< src/app/Preferences.m $(TESTDIR)/libcore.a $(FRAMEWORKS) -o $@

$(TESTDIR)/test_window: tests/test_window.m $(TESTDIR)/libcore.a $(TESTDEPS)
	@clang $(TESTFLAGS) -fobjc-arc $< tools/demo.c $(TESTDIR)/libcore.a $(FRAMEWORKS) -o $@

$(TESTDIR)/test_%: tests/test_%.c $(TESTDIR)/libcore.a $(TESTDEPS)
	@clang $(TESTFLAGS) $< tools/demo.c $(TESTDIR)/libcore.a $(FRAMEWORKS) -o $@

$(TESTDIR)/fuzz_%: tests/fuzz_%.c $(TESTDIR)/libcore.a $(TESTDEPS)
	@clang $(TESTFLAGS) $< $(TESTDIR)/libcore.a $(FRAMEWORKS) -o $@

.SECONDARY:

# A file is read again when it, a header or the rules have changed. The warnings are those of
# your own compiler. clang-tidy is not part of Apple's tools, so the version that everybody
# uses here goes into build/ (32 MB, once). TIDY=... takes another one, TIDY=true does without.
VENV      := build/lint/venv
TIDY      ?= $(VENV)/bin/clang-tidy
LINTED    := $(wildcard src/*/*.[cm] tests/*.[cm] tools/*.c bench/*.c)
LINTFLAGS  = -Isrc/core -Isrc/app -Itools -mmacosx-version-min=$(MINOS) $(WARNINGS) $(if $(filter %.m,$<),-fobjc-arc)

lint: whitespace $(LINTED:%=build/lint/%.ok)
	@echo "nothing to complain about"

whitespace:  # in every file git knows, see .gitattributes
	@git diff --check $$(git hash-object -t tree /dev/null)

build/lint/%.ok: % $(wildcard src/*/*.h tests/*.h tools/*.h bench/*.h) Makefile .clang-tidy $(filter $(VENV)/%,$(TIDY))
	@mkdir -p $(dir $@)
	@clang -fsyntax-only -Werror $(LINTFLAGS) $<
	@$(if $(filter src/%,$<),$(TIDY) --quiet $< -- $(LINTFLAGS) -isysroot "$$(xcrun --show-sdk-path)")
	@touch $@

$(VENV)/bin/clang-tidy: tools/clang-tidy.txt
	python3 -m venv $(VENV)
	$(VENV)/bin/pip install --quiet --disable-pip-version-check --only-binary :all: --require-hashes -r $<
	@touch $@

check:
	tools/check.sh

bench: build/bench
	./build/bench ops
	./build/bench engine

build/bench: bench/bench.c bench/app.h bench/meter.h tools/demo.c tools/demo.h $(CORE) src/core/*.h Makefile
	@mkdir -p $(dir $@)
	clang $(CFLAGS) -Itools $< tools/demo.c $(CORE) $(LDFLAGS) -o $@

# Every block of code of the core reports that it ran. Without the optimizations that turn
# loops into something else, so that the count follows the source and not the compiler's mood.
COSTFLAGS := -fsanitize-coverage=trace-pc-guard -fno-builtin -fno-vectorize -fno-slp-vectorize -fno-unroll-loops

cost: build/cost/cost
	./$< bench/cost.txt

cost-accept: build/cost/cost
	./$< bench/cost.txt --accept

build/cost/cost: bench/cost.c bench/app.h tools/demo.c tools/demo.h $(CORE) src/core/*.h Makefile
	@$(MAKE) TESTDIR=build/cost SANITIZE="$(COSTFLAGS)" build/cost/libcore.a
	clang $(CFLAGS) -Itools $< tools/demo.c build/cost/libcore.a $(LDFLAGS) -o $@

pictures: build/snapshot
	./build/snapshot docs

build/snapshot: tools/snapshot.c tools/demo.c $(CORE) src/core/*.h tools/demo.h Makefile
	@mkdir -p $(dir $@)
	clang $(CFLAGS) -Itools $< tools/demo.c $(CORE) $(LDFLAGS) -framework ImageIO -o $@

# Both versions draw the same invented Mac on this one, so every pixel should be the same. The
# tool is today's; the core and the invented Mac are those of their time. Every run gets a
# folder of its own, with the pictures of both in it to look at.
SINCE ?= HEAD
LOOK   = clang -I$(1)/src/core $(filter-out -Isrc/core,$(CFLAGS)) -I$(1)/tools tools/snapshot.c $(1)/tools/demo.c $(1)/src/core/*.c $(LDFLAGS) -framework ImageIO

looks:
	@mkdir -p build
	@d=$$(mktemp -d build/looks.XXXXXX) && mkdir $$d/old $$d/before $$d/now && \
	git archive $(SINCE) src/core tools/demo.c tools/demo.h | tar -xf - -C $$d/old && \
	$(call LOOK,$$d/old) -o $$d/draw-before && $(call LOOK,.) -o $$d/draw-now && \
	$$d/draw-before --all $$d/before && $$d/draw-now --all $$d/now && \
	diff -rq $$d/before $$d/now && echo "all $$(ls $$d/now | wc -l | tr -d ' ') pictures are as in $(SINCE)"

clean:
	rm -rf build

.PHONY: all install dev test tests threads leaks lint whitespace check bench cost cost-accept pictures looks clean
