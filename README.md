# Stats Lite

A menu bar system monitor for Apple silicon Macs that costs next to nothing to run: CPU, GPU, memory, network, disk, power, temperature and battery, each with its number right above its graph.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/menubar-dark.png">
  <img src="docs/menubar-light.png" width="322" alt="Menu bar tiles: numbers with graphs below them, numbers only, and a mix with network, power and battery">
</picture>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/panel-dark.png">
  <img src="docs/panel-light.png" width="1000" alt="The panel on its CPU, memory and network pages">
</picture>

<sub>On the Network page the pointer is on the graph, so the number shows that moment. Pictures drawn by the app's own code from invented data.</sub>

## Use

- **Menu bar.** Every metric is a tile with a number, a graph, or both. The graph covers the last minutes of exactly the number above it. A tile's label gets a "!" and a warning color when something needs attention.
- **Click a tile** for the panel, open on that metric: the number, its graph over 5 minutes, an hour, a day or a week, the facts behind it, and the apps that use the most. Point at the graph to read a moment, and to see who kept the CPU busy then.
- **Each page lists apps**: by CPU, GPU, memory, network, disk and power. Click one to quit it or to show it in Finder.
- **Keyboard.** Arrows turn pages, Tab moves on, Return presses, Esc closes, Cmd-comma opens the settings. VoiceOver reads everything.
- **Right-click** the item for Settings: tiles and their order, an update every 1, 2 or 5 seconds, color or plain graphs, °C or °F, notifications, open at login.
- **Notifications** are off until you turn them on: CPU busy for 5 minutes, memory running out, disk almost full, battery at 20%, Mac running hot.

The app contains no networking code. "Check for Updates" opens the releases page in your browser.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/panel-more-dark.png">
  <img src="docs/panel-more-light.png" width="1000" alt="The panel on its GPU, disk and power pages">
</picture>

## Install

Requires macOS 13 or later on Apple silicon.

Download `StatsLite.zip` from [Releases](https://github.com/dan-v/stats-lite/releases), unzip it and move `Stats Lite.app` to Applications. The app is not notarized, so macOS blocks the first launch: allow it under System Settings → Privacy & Security → Open Anyway.

To build it with the Xcode Command Line Tools:

```sh
make install
open "/Applications/Stats Lite.app"
```

With an SDK older than macOS 26 the panel gets the older translucent background instead of glass.

## What it costs

On an M1 Pro, with CPU, GPU and memory as numbers with graphs, updated every 2 seconds:

| | Instructions | Wake-ups | Memory |
|---|---|---|---|
| In the menu bar | 0.12 to 0.19 million/s | 0.3 to 0.5/s | 12 MB |
| Panel open on the CPU page | 5.5 to 5.9 million/s | 1.6 to 1.8/s | 23 MB |
| Hidden, locked or asleep (without the app around it) | 0.004 million/s | about one reading a minute | |

One core of that machine retires billions of instructions a second.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/rivals-dark.svg">
  <img src="docs/rivals-light.svg" width="760" alt="Bars: instructions per second and memory of eight menu bar monitors, CPU and memory as numbers, every 2 seconds. Stats Lite needs 0.57 million instructions a second, the others 9 to 78 million.">
</picture>

<sub>Eight free monitors showing the same thing: CPU and memory as numbers, every 2 seconds. [BENCHMARKS.md](BENCHMARKS.md) has the versions, the limits of the comparison, and the one command that repeats it.</sub>

## How it works

A C core without any UI, and a thin AppKit shell around it.

- One engine thread reads what is due and sleeps until the next thing is. All periods hang on the same clock, so metrics share wake-ups.
- What is not on screen is read once in 30 seconds for the history, and once a minute while the item is hidden. An idle GPU is read less and less often, down to every 8 seconds, but at once when the CPU gets busier.
- Tiles are drawn into an IOSurface with several frames side by side. Showing the next frame only moves the layer's `contentsRect`, from the engine's thread, and only if a pixel would differ.
- Apps are read only while the panel is open, idle ones less often. While the CPU is busy, or one program has kept a core busy for 5 minutes, they are also read every 1 to 5 minutes, less often the longer nothing changes, so that the graph can say who it was.
- A week of minutes sits in a memory-mapped file in Application Support.

```
src/core/   reading (sampler, power, ioreg, processes, gpuclients, netclients), engine, schedule,
            culprit, history, alerts, drawing (gfx, theme, strip, panel)
src/app/    status item, panel window, settings
tests/      a program per module, run under the address and undefined behavior sanitizers
bench/      the core without the app, two builds against each other, and other apps
tools/      the invented machine, and the pictures above
```

`make test` runs the tests, `make threads` and `make leaks` look for races and lost memory, `make check` compares every reading with Apple's own tools, `make bench` measures the core, `make pictures` draws the pictures, and `make dev` builds a copy with its own bundle ID that does not touch the settings of an installed one.

## Limits

- Tested on macOS 27, and by CI on 26 and 15. It is built for 13 and 14 too, but was never tried there.
- Apple silicon only. GPU, sensor, power and per-app network figures come from interfaces Apple does not document, and may need work for a new chip or macOS.
- Processes of other users, the system's included, can only be read as part of the launchd job they belong to.
- Next to a notch macOS hides items that do not fit. Opening the app again shows its settings, where you can make it narrower.
- No fan control, no widgets, no remote monitoring.

## License

MIT
