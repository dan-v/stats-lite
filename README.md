<div align="center">
  <img src="docs/icon.png" width="96" alt="">
  <h1>Stats Lite</h1>
  <p><b>A menu bar system monitor for Apple silicon Macs that costs next to nothing to run.</b></p>
  <p>CPU · GPU · memory · network · disk · power · temperature · battery</p>
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="docs/menubar-dark.png">
    <img src="docs/menubar-light.png" width="235" alt="Menu bar tiles: CPU, GPU, memory and disk as capsules with a number and bars, a row of numbers only, and capsules for network, power, temperature and battery">
  </picture>
  <p><a href="https://github.com/dan-v/stats-lite/releases/latest"><b>Download</b></a> · <a href="docs/guide.md">Guide</a> · <a href="BENCHMARKS.md">Benchmarks</a> · <a href="CHANGELOG.md">Changes</a></p>
</div>

## Light on your Mac

<!-- bench/rivals.py writes this -->
On an M1 Pro, Stats Lite needs **0.18 million instructions a second** and **10 MB** of memory. 7 other free monitors need 9 to 83 million.

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/rivals-dark.svg">
  <img src="docs/rivals-light.svg" width="760" alt="Bars: instructions per second and memory of 8 menu bar monitors, CPU and memory as numbers, every 2 seconds. Stats Lite needs 0.18 million instructions a second, the others 9 to 83 million.">
</picture>
<!-- until here -->

<sub>Each set to show CPU and memory as numbers, every 2 seconds. See [how it was measured](BENCHMARKS.md) and how to repeat it.</sub>

## Everything one click away

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="docs/panel-dark.png">
  <img src="docs/panel-light.png" width="1000" alt="The panel on its CPU, memory and network pages">
</picture>

- **Click a tile** for its graph, from the last 5 minutes to the last week, and the apps that use the most.
- **Click an app** to quit it or show it in Finder.
- **Right-click** to choose your tiles, their order and look, and notifications.
- **No accounts, no tracking.** The app never goes online.

## Install

For Apple silicon, macOS 13 or later.

1. Download `StatsLite.zip` from the [latest release](https://github.com/dan-v/stats-lite/releases/latest), unzip it and move `Stats Lite.app` to Applications.
2. Open it. It is not notarized by Apple, so macOS blocks it: click **Done**, not Move to Trash.
3. In **System Settings → Privacy & Security**, click **Open Anyway** and confirm.

Stats Lite is now in your menu bar. [Don't see it?](docs/guide.md#if-you-dont-see-it)

<details>
<summary>Build it yourself</summary>

You need Apple's Command Line Tools. Quit a running copy first, because this replaces the one in Applications.

```sh
git clone https://github.com/dan-v/stats-lite && cd stats-lite
make install
open "/Applications/Stats Lite.app"
```

</details>

## More

The [guide](docs/guide.md) covers updating, removing, every tile and the keyboard. [CONTRIBUTING.md](CONTRIBUTING.md) explains how the app works inside.

[MIT license](LICENSE). The pictures of the app show invented data.
