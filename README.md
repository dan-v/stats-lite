# Stats Lite

A menu bar system monitor for Apple silicon Macs that costs next to nothing to run: CPU, GPU, memory, network, disk, power, temperature and battery, each with its number and its last three minutes in one capsule.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/menubar-dark.png">
  <img src="docs/menubar-light.png" width="235" alt="Menu bar tiles: CPU, GPU, memory and disk as capsules with a number and bars, a row of numbers only, and capsules for network, power, temperature and battery">
</picture>

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/panel-dark.png">
  <img src="docs/panel-light.png" width="1000" alt="The panel on its CPU, memory and network pages">
</picture>

<sub>On the Network page the pointer is on the graph, so the number shows that moment. Pictures drawn by the app's own code from invented data.</sub>

## Install

You need a Mac with Apple silicon and macOS 13 or later.

1. Download `StatsLite.zip` from the [latest release](https://github.com/dan-v/stats-lite/releases/latest) and unzip it.
2. Move `Stats Lite.app` to the Applications folder.
3. Open it. macOS blocks it this first time and says that it could not verify the app, because it is not notarized by Apple. Click **Done**, not Move to Trash.
4. Open **System Settings → Privacy & Security**, scroll down to Security and click **Open Anyway** next to Stats Lite. If the button is not there, open the app once more and look again: it stays for about an hour after a try.
5. Confirm, with your password. From then on this version opens like any other app.

There is no window and no Dock icon: Stats Lite appears in the menu bar, with CPU, GPU, memory and disk. If you don't see it:

- **The menu bar may be full.** The four tiles need about 240 points, and next to a notch that can be too much. macOS 27 then shows a « button with the tiles behind it, older versions hide them without a word.
- **Open the app a second time.** That shows its settings, where you can turn tiles off or make them narrower: choose Bars or Number instead of Both.
- On macOS 26 and later, look under System Settings → Menu Bar → Allow in the Menu Bar.

**To update,** quit Stats Lite, download the new version and replace the old app with it. Settings, history and "Open at login" stay. macOS blocks each new version once, so repeat steps 3 to 5. "Check for Updates" in the settings opens the latest release in your browser; the app itself never goes online. [CHANGELOG.md](CHANGELOG.md) says what is new, and what changes for somebody coming from 0.1.0.

**To remove it,** turn off "Open at login", quit it and delete the app. Its history is in `~/Library/Application Support/dev.statslite.app`, and `defaults delete dev.statslite.app` forgets the settings.

**To build it** you need Apple's Command Line Tools. Quit a running copy first, because this replaces the one in Applications:

```sh
git clone https://github.com/dan-v/stats-lite && cd stats-lite
make install
open "/Applications/Stats Lite.app"
```

## Use

- **Menu bar.** Every metric is a tile: a number, bars for the last three minutes, or both. Each bar is the highest reading of 24 seconds, and the faint track behind it shows how far it could go: a full bar is 100%. Point at a tile for a sentence about it.
- **Click a tile** for the panel, open on that metric: the number, its graph over 5 minutes, an hour, a day or a week, the facts behind it, and the apps that use the most. Point at the graph to read a moment. On the CPU page, over an hour or more, it also names the app that kept the CPU busy then.
- **Click an app** in the panel to quit it or to show it in Finder. Hold Option to force it to quit.
- **Right-click** the tiles for the settings: which tiles and in what order, an update every 1, 2 or 5 seconds (5 in Low Power Mode), color or plain bars, °C or °F, notifications, open at login.
- **Keyboard**, in the panel: the left and right arrows turn pages, up and down go through the apps, Tab moves on, Return presses, Esc closes, Cmd-comma opens the settings. Tiles, panel and settings have descriptions for VoiceOver.

| Tile | Number | Beside it |
|---|---|---|
| CPU, GPU | how busy, 100% is all cores | 8 bars |
| RAM | share of the memory in use | 8 bars |
| NET ↓ ↑ | network, bytes a second in the faster direction: 84K, 1.2M. As a number only: both | 8 bars, the faster direction, from 1 KB/s to 1 GB/s |
| SSD | share of the startup disk in use | 1 bar: now |
| PWR | watts the whole Mac uses | 8 bars, from 2 to 630 W |
| TMP | average temperature of the CPU cores | 8 bars, from 30 to 110 °C |
| BAT | charge of the battery | 1 bar: now |

Network and power have no maximum, so their bars have a fixed scale on which every step up is the same factor. A bar of one height always means the same speed or the same watts.

RAM, SSD and BAT get a "!" and a warning color when memory runs short, less than 10% of the disk is free (counting what macOS can clear by itself, and never more than 50 GB), or the battery is at 20% and not plugged in.

**Notifications** are off until you turn them on in the settings: CPU above 90% for 5 minutes, memory running out, the disk almost full, battery at 20%, and macOS slowing the Mac down because it is hot. Click one to see the page it is about.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/panel-more-dark.png">
  <img src="docs/panel-more-light.png" width="1000" alt="The panel on its GPU, disk and power pages">
</picture>

## What it costs

<!-- bench/rivals.py writes this -->
On an M1 Pro, with CPU and memory as numbers, updated every 2 seconds, the app averages 0.18 million instructions a second, 0.11 mW and 10 MB.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/rivals-dark.svg">
  <img src="docs/rivals-light.svg" width="760" alt="Bars: instructions per second and memory of 8 menu bar monitors, CPU and memory as numbers, every 2 seconds. Stats Lite needs 0.18 million instructions a second, the others 9 to 83 million.">
</picture>
<!-- until here -->

One core of that machine retires billions of instructions a second. While the item is hidden, the screen locked or the Mac asleep, it reads about once a minute at most. macOS 27 does not say when the menu bar is hidden, in full screen for example, so there the tiles only slow down to every 5 seconds.

<sub>Free monitors, each set to show CPU and memory as numbers every 2 seconds. [BENCHMARKS.md](BENCHMARKS.md) has the versions, the limits of the comparison, and the one command that repeats it.</sub>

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
tools/      the invented machine, and the pictures above
```

`make test` runs the tests, `make lint` reads the code for likely mistakes, `make threads` and `make leaks` look for races and lost memory, `make check` compares every reading with Apple's own tools, `make bench` measures the core, `make looks` tells whether anything looks different than before, `make pictures` draws the pictures, and `make dev` builds a copy with its own bundle ID that does not touch the settings of an installed one. [CONTRIBUTING.md](CONTRIBUTING.md) says when to run which.

## Limits

- Used on macOS 27, and tested by CI on 27, 26 and 15. It is built for 13 and 14 too, but was never tried there.
- Built with an SDK older than macOS 26, the panel has the older translucent background instead of glass.
- Apple silicon only. GPU, sensor, power and per-app network figures come from interfaces Apple does not document, and may need work for a new chip or macOS.
- Processes of other users, the system's included, can only be read as part of the launchd job they belong to.
- No fan control, no widgets, no remote monitoring.

## License

MIT
