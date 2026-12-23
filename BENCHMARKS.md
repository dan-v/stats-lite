# Benchmarks

Measured on a MacBook Pro with M1 Pro (10 cores, 16 GB), macOS 26.6, on 2026-12-23, while the machine was in normal use. Numbers for version 0.1 on another machine are in this file's history and cannot be compared with these.

The measure is **retired instructions** (`ri_instructions` of `proc_pid_rusage`), user and kernel. Unlike time and CPU percent they hardly depend on what else is running. Every process is measured by its ID.

## Repeat it

```sh
make bench                                  # the core without the app, about 90 s
bench/compare.sh old.app new.app            # two builds of the app, in turns
```

`compare.sh` gives the copies bundle IDs of their own and ends only what it started. The item must be visible; next to a notch there is often room for one only, so the builds take turns. It prints the median of steps of two seconds, which is what an update costs, and the mean, which includes rare work. The first 20 seconds do not count: every digit is rasterized when first shown.

## Version 0.1 against 0.2

CPU, GPU and memory as numbers with graphs, every 2 seconds, two rounds of 40 seconds:

| | Instructions/s, median | mean | Wake-ups/s | Memory |
|---|---|---|---|---|
| 0.1, round 1 | 256 k | 422 k | 0.52 | 11.8 MB |
| 0.2, round 1 | 191 k | 292 k | 0.52 | 12.1 MB |
| 0.1, round 2 | 255 k | 323 k | 0.52 | 12.0 MB |
| 0.2, round 2 | **116 k** | 504 k | 0.32 | 12.1 MB |

An update costs 25% less in the first round and 55% less in the second, most likely because the GPU was idle by then and was read every other time. The mean of the last row holds one look at every process, 5 to 11 million instructions, which 0.2 takes once a minute while more than 15% of the CPU is in use. Two rounds are few, so do not read much into the means or into the memory.

With the panel open on the CPU page the app costs 5.5 to 5.9 M/s and 23 MB, two runs. Version 0.1 was not measured in that state here. Its own notes have 1.9 M/s on another, faster machine: the new panel redraws everything once a second instead of the parts that changed, and is likely the more expensive one. After closing it, instructions return to the menu bar's level, but memory stays near 23 MB because the libraries behind the glass background stay loaded.

## Other apps

CPU, GPU and memory, every 2 seconds, in turns, two rounds of 40 seconds after 20 seconds of warm-up. Both rounds are shown:

| | Instructions/s, median | mean | Wake-ups/s | Memory |
|---|---|---|---|---|
| Stats 2.11.1, numbers | 13.9, 13.9 M | 14.0, 13.9 M | 2.5, 2.4 | 69, 70 MB |
| Stats Lite 0.2, numbers | 0.13, 0.18 M | 0.41, 0.16 M | 0.5, 0.5 | 12, 12 MB |
| Stats 2.11.1, numbers and line charts | 15.9, 15.8 M | 15.9, 15.8 M | 3.0, 3.1 | 73, 72 MB |
| Stats Lite 0.2, numbers with graphs | 0.19, 0.19 M | 0.44, 0.18 M | 0.5, 0.5 | 12, 12 MB |

By the means that is 34 to 90 times fewer instructions, and a sixth of the memory. Stats 2.11.1 is an old version, the one that was at hand; current ones may differ. It ran as a re-signed copy with its own home folder, its other modules off, and its Bluetooth access stubbed out. Whether macOS had room for all of its items next to the notch was not checked. Only the app's own process is counted, for both.

## The core

One reading or drawing, median of 21 (`bench ops`), in thousands of instructions:

| Reading | | Drawing | |
|---|---|---|---|
| CPU | 18 | menu bar, 3 tiles | 56 |
| all cores | 56 | panel, by page | 1,440 to 1,860 |
| GPU | 188 | | |
| memory | 27 | | |
| network | 17 | | |
| disk activity | 56 | | |
| disk space | 18 | | |
| power | 42 | | |
| CPU temperature | 144 | | |
| battery | 146 | | |

The engine on the real clock (`bench engine`), without Core Animation:

| State | Instructions/s | Wake-ups/s |
|---|---|---|
| menu bar | 219 k (on a busy machine) | 0.75 |
| panel, GPU page | 0.6 M | 1.5 |
| panel, other pages | 2.1 M (memory) to 4.9 M (network) | 1.3 to 1.5 |
| hidden | 4 k | 0.25 |

## Tried

| Change | Result | Kept |
|---|---|---|
| Compare layouts without their unused bytes | 0.2 laid the item out again on nearly every update, 230 k each time on the main thread | yes |
| Add the main menu with the settings window instead of at launch | setting it loads Writing Tools, SwiftUI and 400 more libraries; 13.7 to 11.8 MB | yes |
| Read an idle GPU every other time | about 50 k/s less | yes |
| Load UserNotifications and ServiceManagement when needed | AppKit has all but one of their libraries loaded already; no gain | no |
| Release the panel's window after closing | 22.8 MB instead of 22.7 | no |
