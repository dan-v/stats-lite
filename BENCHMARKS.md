# Benchmarks

The measure is **retired instructions** (`ri_instructions` of `proc_pid_rusage`), user and kernel. Unlike time and CPU percent they do not depend on how fast the machine runs at the moment. They do depend on what an app does, and some of that depends on other programs: Stats Lite looks who it is while the CPU is busy. Only the app's own process counts, for every app: what macOS does on its behalf elsewhere, such as putting the menu bar on the screen, is not in these numbers. M stands for a million, k for a thousand.

## Other apps

<!-- bench/rivals.py writes this -->
Measured on 2026-12-23 on an Apple M1 Pro with macOS 27.3.1, in normal use, plugged in. Stats Lite was built from commit v0.1.0-70-g1cb6a03.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/rivals-dark.svg">
  <img src="docs/rivals-light.svg" width="760" alt="Bars: instructions per second and memory of 8 menu bar monitors. The numbers are in the table below.">
</picture>

| | Instructions/s | from run to run | CPU | Power | Wake-ups/s | Memory |
|---|--:|--:|--:|--:|--:|--:|
| **Stats Lite** | 0.18 M | 0.13 to 0.24 | 0.01% | 0.11 mW | 0.5 | 10 MB |
| [AirStats](https://github.com/byrencheema/airstats) 1.7.1 | 8.70 M | 7.80 to 9.64 | 0.30% | 3.44 mW | 3.3 | 15 MB |
| [OS X Stats Nano](https://github.com/hefeicoder/osx_stats_nano) 1.0.15 | 12.17 M | 11.79 to 12.50 | 0.28% | 4.77 mW | 3.5 | 14 MB |
| [Stats](https://github.com/exelban/stats) 3.1.5 | 18.28 M | 16.44 to 19.56 | 0.50% | 6.53 mW | 3.0 | 36 MB |
| [DodoPulse](https://github.com/DodoApps/dodopulse) 1.1.1 (shows temperature too) | 32.57 M | 32.45 to 32.73 | 0.77% | 13.90 mW | 7.1 | 13 MB |
| [Pulse](https://github.com/emgeorrk/pulse) 1.0.6 | 44.23 M | 44.13 to 44.39 | 1.00% | 15.38 mW | 85.4 | 25 MB |
| [Peakmon](https://github.com/crafcat7/peakmon) 1.7.1 | 46.31 M | 45.52 to 47.02 | 1.43% | 16.79 mW | 14.5 | 42 MB |
| [Blip](https://github.com/blaineam/blip) 2.1.1 | 82.95 M | 81.86 to 84.44 | 1.46% | 27.81 mW | 3.1 | 27 MB |

The mean of three runs of 60 seconds for every app, in turns. Left out, because the app failed or its item was not visible all the time: 1 of Stats Lite, 2 of OS X Stats Nano. Every single run is in [bench/results.json](bench/results.json).
<!-- until here -->

Each app is set to show CPU and memory as numbers, updated every 2 seconds, and nothing else unless noted. All are free, and these were their latest versions. They run in turns, in an order that changes, after 20 seconds of warm-up. Each has been started once before, so nobody pays for a welcome window. Power is what macOS attributes to the process.

- **Runs count only if the item was visible** before and after. More metrics do not fit next to a notch with every app, and an item that macOS hides may do less work.
- **How often each app really updates** is counted for 12 seconds after every run, and noted if it is more often than every 2 seconds.
- **The numbers are means over time**, so they include rare work as far as it fell into the runs. For Stats Lite that is most of it: a typical update costs less, and the rest is a look at who keeps the CPU busy. How much of that falls into a run differs: the run left out here came to 0.56 million, and earlier versions on a busier machine to between 0.55 and 1.0. What an app does less than once a minute can be missed.
- **Not compared:** the four tiles with bars that Stats Lite starts with, which cost more than the two numbers here, and the panels, which show different things. Our panel costs far more than the menu bar while it is open, see below. Nor what an app costs before the warm-up ends.
- **Chosen by us:** the metrics, the update rate and the machine are what we think is typical, and the settings are in the script. If one of them is unfair to an app, please open an issue.

To repeat it, with the screen on and unlocked, in about 45 minutes:

```sh
make && python3 bench/rivals.py
```

It downloads the apps from their releases, checks them against the checksums in the script, and runs each as a re-signed copy with a bundle ID and a home folder of its own, so installed apps and their settings are not touched. What an app's Info.plist sets for its environment holds here too, for every app. Windows the copies open are closed again. It ends only what it started. The table, the chart and the sentence in the README are written by `bench/rivals.py --write`, and CI checks that they say what the results say. `--only lite,stats` picks apps, `--rounds` and `--seconds` change the length.

## The core

One reading or drawing, median of 21 (`bench ops`), in thousands of instructions:

| Reading | | Drawing | |
|---|--:|---|--:|
| CPU | 8 | menu bar, 3 tiles | 32 |
| all cores | 41 | panel, by page | 870 to 1,230 |
| GPU | 181 | only what changed | 135 to 510 |
| memory | 16 | | |
| network | 7 | | |
| disk activity | 53 | | |
| disk space | 10 | | |
| external drives, with none connected | 83 | | |
| power | 34 to 61 | | |
| CPU temperature, 4 sensors | 141 to 244 | | |
| GPU temperature | 35 to 61 | | |
| two fans | 70 to 122 | | |
| battery | 111 | | |

A question to a sensor costs 34 to 61, differently from one run to the next, with the same code. The readings are those of an app that has been running for a while: the first one of each kind also has to find what it reads. The panel is drawn in parts, and only the parts that changed are drawn again.

The engine on the real clock and what it has drawn (`bench engine`), without AppKit and Core Animation. Lowest and highest of two to four runs of 8 seconds, longer in the quiet states, in normal use:

| State | Instructions/s | Wake-ups/s |
|---|--:|--:|
| menu bar, 3 tiles | 0.9 to 1.0 M | 0.6 |
| panel, GPU page | 1.1 to 1.6 M | 1.3 |
| panel, Memory, Disk and Power pages | 1.8 to 2.7 M | 1.3 |
| panel, CPU page | 2.0 to 11.4 M | 1.3 |
| panel, Network page | 4.8 to 22.3 M | 1.2 |
| hidden | 0.03 to 0.07 M | 0.02 |

The first row holds looks at every process while the CPU is busy. The CPU and Network pages ask about every process and every open connection, so their cost depends on what the Mac is doing: the same build gave 2.0 and 11.4 million on the CPU page within ten minutes.

## Compare two builds

```sh
make bench                                  # the core without the app, about 3 minutes
make cost                                   # is the core dearer than bench/cost.txt says? Seconds, and in CI
bench/compare.sh old.app new.app            # two builds of the app, in turns
```

`make cost` measures nothing. It runs the real engine and drawing on an invented clock and machine, and counts the blocks of code that run, the questions to the kernel and the processes asked, so the numbers are the same every time. One of them a tenth higher fails.

`compare.sh` gives the copies bundle IDs of their own and ends only what it started. It prints the median of steps of four seconds, which is what updates cost, and the mean, which includes rare work. The first 20 seconds do not count: every digit is rasterized when first shown.

## Tried

| Change | Result | Kept |
|---|---|---|
| Compare layouts without their unused bytes | before, the item was laid out again on nearly every update, 230 k each time on the main thread | yes |
| Add the main menu with the settings window instead of at launch | setting it loads Writing Tools, SwiftUI and 400 more libraries; 13.7 to 11.8 MB | yes |
| `MallocSpaceEfficient` in Info.plist, an allocator that hands memory back sooner | after 3 minutes 11.5 instead of 13.9 MB with the item, 23.3 instead of 26.0 MB with the panel, for 1 to 5% more instructions an update and 4 to 10% more on average, in two runs each. The switch is undocumented, so a new macOS may ignore it. It works when the app is opened as in Finder; a launch at login was not checked | yes |
| On a nearly full disk, ask macOS what it could free only when somebody would see it | 0.62 instead of 0.75 billion for the first 6 seconds, and as much less every hour | yes |
| Read an idle GPU every other time | about 50 k/s less | yes |
| Load UserNotifications and ServiceManagement when needed | AppKit has all but one of their libraries loaded already; no gain | no |
| Release the panel's window after closing | 22.8 MB instead of 22.7 | no |
| Ask only connections with recent traffic on the Network page | 8 single questions cost 0.7 M instead of 4.7 M for all 65, but a connection that wakes up would show up to 14 s late | no |
