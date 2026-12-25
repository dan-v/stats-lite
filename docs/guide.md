# Guide

[Everyday use](#everyday-use) · [Tiles](#tiles) · [Notifications](#notifications) · [If you don't see it](#if-you-dont-see-it) · [Update](#update) · [Remove](#remove) · [Limits](#limits)

## Everyday use

- **Menu bar.** Every metric is a tile: a number, bars for the last three minutes, or both. Each bar is the highest reading of 24 seconds, and the faint track behind it shows how far it could go: a full bar is 100%. Point at a tile for a sentence about it.
- **Click a tile** for the panel, open on that metric: the number, its graph over 5 minutes, an hour, a day or a week, the facts behind it, and the apps that use the most. Point at the graph to read a moment. On the CPU page, over an hour or more, it also names the app that kept the CPU busy then.
- **Click an app** in the panel to quit it or to show it in Finder. Hold Option to force it to quit.
- **Right-click** the tiles for the settings: which tiles and in what order, an update every 1, 2 or 5 seconds (5 in Low Power Mode), color or plain bars, °C or °F, notifications, open at login.
- **Keyboard**, in the panel: the left and right arrows turn pages, up and down go through the apps, Tab moves on, Return presses, Esc closes, Cmd-comma opens the settings. Tiles, panel and settings have descriptions for VoiceOver.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="panel-more-dark.png">
  <img src="panel-more-light.png" width="1000" alt="The panel on its GPU, disk and power pages">
</picture>

## Tiles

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

## Notifications

They are off until you turn them on in the settings: CPU above 90% for 5 minutes, memory running out, the disk almost full, battery at 20%, and macOS slowing the Mac down because it is hot. Click one to see the page it is about.

## If you don't see it

Stats Lite has no window and no Dock icon. It appears in the menu bar, with CPU, GPU, memory and disk.

- **The menu bar may be full.** The four tiles need about 240 points, and next to a notch that can be too much. macOS 27 then shows a « button with the tiles behind it, older versions hide them without a word.
- **Open the app a second time.** That shows its settings, where you can turn tiles off or make them narrower: choose Bars or Number instead of Both.
- On macOS 26 and later, look under System Settings → Menu Bar → Allow in the Menu Bar.

If macOS does not offer **Open Anyway**, open the app once more and look again: the button stays for about an hour after a try.

## Update

Quit Stats Lite, download the new version and replace the old app with it. Settings, history and "Open at login" stay. macOS blocks each new version once, so allow it again as in the [install steps](../README.md#install). "Check for Updates" in the settings opens the latest release in your browser; the app itself never goes online. [CHANGELOG.md](../CHANGELOG.md) says what is new, and what changes for somebody coming from 0.1.0.

## Remove

Turn off "Open at login", quit it and delete the app. Its history is in `~/Library/Application Support/dev.statslite.app`, and `defaults delete dev.statslite.app` forgets the settings.

## Limits

- Used on macOS 27, and tested by CI on 27, 26 and 15. It is built for 13 and 14 too, but was never tried there.
- Apple silicon only. GPU, sensor, power and per-app network figures come from interfaces Apple does not document, and may need work for a new chip or macOS.
- Processes of other users, the system's included, can only be read as part of the launchd job they belong to.
- No fan control, no widgets, no remote monitoring.
