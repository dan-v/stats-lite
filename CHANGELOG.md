# Changes

## 0.2.0

Rewritten from the ground up, with a new panel and a settings window.

**New**

- The panel has a page for each of CPU, GPU, memory, network, disk and power, with a graph over 5 minutes, an hour, a day or a week. Point at the graph to read a moment.
- Apps are listed by network, disk and power too, not only by CPU, GPU and memory. Click one to quit it or to show it in Finder.
- External drives and SD cards are on the disk page while they are connected, up to four of them, each with its free space.
- A tile for power: what the whole Mac uses, in watts.
- Settings in a window, where tiles can be dragged into any order. °C or °F.
- A notification when macOS slows the Mac down because it is hot.
- The panel works with the keyboard, and has descriptions for VoiceOver.

**Coming from 0.1.0**

Your tiles, their style, plain or colored graphs and your notifications are taken over. This is not:

- **The history starts anew.** The old file stays where it is, in `~/Library/Application Support/StatsLite`. Delete it if you don't plan to go back.
- **The clock and Bluetooth tiles are gone.** The batteries of keyboards, mice and AirPods are on the Power page now, up to four of them.
- **One update rate for all tiles:** 1, 2 or 5 seconds, 2 at first, and 5 in Low Power Mode. The rates you chose per tile are not used any more. Temperature and disk space are read less often than that.
- **The small sparkline** is now eight bars beside the number, and labels can't be hidden.
- **The "CPU!" warning** while the Mac is throttled is gone from the menu bar. The CPU page shows the thermal state, and there is a notification for it that you can turn on.
- **Pointing at a tile** describes that tile only. For the peaks and the busiest app of the last hour, choose 1h on the CPU page and point at the graph.
- **The GPU and disk tiles** are off if you never changed the tiles or how they look. Turn them on in the settings. The disk tile now counts space that macOS could clear as used, so it may show more than before.
- **The CPU notification** comes after 5 minutes above 90%, not after 30 seconds.
- **The panel shows one metric at a time,** not all of them below each other. Load average, the list of recent CPU spikes and the GPU's split into renderer and tiler are gone.
- The command line options, such as `--sample`, are gone.

To update, quit Stats Lite and replace the app in the Applications folder. macOS blocks the new version once, like the first one: allow it under System Settings → Privacy & Security → Open Anyway. If "Open at login" is off afterwards, turn it on again in the settings.

Needs a Mac with Apple silicon and macOS 13 or later. Tested on macOS 15, 26 and 27.

## 0.1.0

The first release.
