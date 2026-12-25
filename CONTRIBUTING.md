# Contributing

You need a Mac with Apple silicon and Apple's Command Line Tools (`xcode-select --install`), nothing else.

```sh
make dev     # build/dev/StatsLite.app, with settings and history apart from an installed copy
make -j4 test
make -j4 lint
```

The first `make lint` downloads clang-tidy into `build/`, because Apple does not ship it. The build and the tests never download anything.

| Changed | Also run |
|---|---|
| the engine, or anything two threads touch | `make threads` |
| memory, windows, Core Foundation objects | `make leaks` |
| a reading of the system | `make check`, which compares with Apple's own tools |
| anything that runs at every update | `make cost`; `make cost-accept` if it is worth the price |
| how something is drawn | `make looks`, which shows what looks different; `make pictures` if it was meant to |

The comments at the top of the [Makefile](Makefile) list the rest. GitHub runs lint, tests, threads, leaks and cost on every push.

## How it works

A C core without any UI, and a thin AppKit shell around it.

- One engine thread reads what is due and sleeps until the next thing is. All periods hang on the same clock, so metrics share wake-ups.
- What is not on screen is read once in 30 seconds for the history, and once a minute while macOS says that the item is hidden. An idle GPU is read less and less often, down to every 8 seconds, but at once when the CPU gets busier.
- Tiles are drawn into an IOSurface with several frames side by side. Showing the next frame only moves the layer's `contentsRect`, from the engine's thread, and only if a pixel would differ.
- Apps are read only while the panel is open, idle ones less often. While the CPU is busy, or one program has kept a core busy for 5 minutes, they are also read every 1 to 5 minutes, less often the longer nothing changes, so that the graph can say who it was.
- A week of minutes sits in a memory-mapped file in Application Support.

```
src/core/   reading (sampler, power, drives, ioreg, processes, gpuclients, netclients), engine, schedule,
            culprit, history, alerts, drawing (gfx, theme, strip, panel)
src/app/    status item, panel window, settings
tests/      a program per module, run under the address and undefined behavior sanitizers
bench/      the core without the app, two builds against each other, and other apps
tools/      the invented machine, and the pictures in docs/
```

While the item is hidden, the screen locked or the Mac asleep, it reads about once a minute at most. macOS 27 does not say when the menu bar is hidden, in full screen for example, so there the tiles only slow down to every 5 seconds.

Built with an SDK older than macOS 26, the panel has the older translucent background instead of glass.

## Rules

- **It has to stay cheap.** An app that measures the load must not be one. Read only what is on screen or needed for the history, and draw only what changed.
- **Fewer features, done well.** Please open an issue before you build a new one.
- **`src/core` is C and knows nothing about windows.** `src/app` is the thin AppKit shell around it.
- **No dependencies.** The app uses what macOS brings, and builds without an Xcode project.
- **A reading that is missing is shown as missing**, never as 0. Interfaces that Apple does not document may be gone in the next macOS.
- **A fixed bug gets a test** that fails without the fix.
- **It never goes online.**

## Style

Four spaces, long lines where they read better, short blocks on one line, and comments that say why. There is no automatic formatter on purpose: clang-format would tear apart the tables and one-line blocks. Follow the code around yours.

`make lint` stops at every compiler warning, but a plain `make` never does, so a newer compiler can still build this. If lint is wrong about a line, put `// NOLINT(check): reason` there. [.clang-tidy](.clang-tidy) says which checks are off, and why.
