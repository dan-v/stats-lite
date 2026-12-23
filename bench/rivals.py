#!/usr/bin/env python3
"""Measures Stats Lite and other free menu bar monitors in the same state, in turns.

    make && python3 bench/rivals.py [--rounds 3] [--seconds 30] [--only lite,stats] [--chart]

Every app shows CPU and memory as numbers and updates every 2 seconds. Two, because more do
not fit next to a notch with every app, and an item that macOS hides may do less work. Versions and checksums are pinned below. Each app
runs as a copy with a bundle ID and a home folder of its own, so installed apps and their
settings are not touched. The menu bar has to be visible: leave the screen on and unlocked.
"""
import argparse, hashlib, json, os, plistlib, re, shutil, signal, statistics, subprocess, sys, tempfile, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORK = ROOT / "build" / "rivals"
GITHUB = "https://github.com/%s/releases/download/%s/%s"


def airstats(home):
    items = [{"metric": m, "style": "text", "isEnabled": True, "showsCaption": True} for m in ("cpuUsage", "memoryUsage")]
    return {"AirStats/settings.json": {"general": {"updateInterval": 2, "launchAtLogin": False},
                                       "menuBar": {"items": items, "usesCombinedItem": True, "isVisible": True}}}


def pulse(home):
    return {"pulse/config.json": {"interval_sec": 2, "pinned": ["cpu.total", "mem.usage"], "bar_labels": "text", "visual_style": "gnome",
                                  "temp_unit": "C", "show_public_ip": False, "fixed_width": True, "start_at_login": False}}


def nano(home):
    return {"../../.config/osx-stats-nano/config.yaml": "show_cpu: true\nshow_memory: true\nshow_gpu: false\nshow_network: false\ncpu_interval: 2\nmemory_interval: 2\n"}


STATS = {"setupProcess": True, "runAtLoginInitialized": True, "telemetry": False, "update-interval": "Never", "CombinedModules": True,
         "remote_monitoring": False, "remote_control": False, "systemWidgetsUpdates_state": False}
for name in ("CPU", "RAM"):
    STATS |= {name + "_state": True, name + "_widget": "mini", name + "_updateInterval": 2}
for name in ("GPU", "Disk", "Network", "Battery", "Sensors", "Clock", "Bluetooth", "Remote"):
    STATS[name + "_state"] = False

APPS = {
    "lite": dict(name="Stats Lite", app=ROOT / "build/StatsLite.app", defaults={"tiles": "cpu:number,memory:number", "refresh": 2}),
    "stats": dict(name="Stats", repo="exelban/stats", version="3.1.5", tag="v3.1.5", file="Stats.dmg",
                  sha256="b4fb5f7a64ecb3e990d7b3158eb274acd113f0644c81babbb596b3a371cd6990", defaults=STATS),
    "nano": dict(name="OS X Stats Nano", repo="hefeicoder/osx_stats_nano", version="1.0.15", tag="v1.0.15", file="OSXStatsNano-1.0.15.dmg",
                 sha256="5cab707889d77313ef4645481c802ec9c05b778cd6df47b3db241b79f479062d", files=nano, defaults={"menuBarLayout": "classic"}),
    "airstats": dict(name="AirStats", repo="byrencheema/airstats", version="1.7.1", tag="v1.7.1", file="AirStats.dmg",
                     sha256="505c75071f60674a44c5a5708e2ba00df25b2a62dfbf8ada0eea4e70bb3190de", files=airstats),
    "peakmon": dict(name="Peakmon", repo="crafcat7/peakmon", version="1.7.1", tag="20261102", file="Peakmon.app.zip",
                    sha256="e4e5edf2a082f1692fb59fa57f6ad20e998b2a4cea33da6d784aa52b639f862a",
                    defaults={"samplingIntervalSeconds": 2.0, "silentLaunch": True, "menuBarSegments": "cpuPercent,memoryPercent",
                              "SUEnableAutomaticChecks": False, "SUHasLaunchedBefore": True}),
    "blip": dict(name="Blip", repo="blaineam/blip", version="2.1.1", tag="v2.1.1", file="Blip.dmg",
                 sha256="d536efbc4c2296c461e6171fd51baaba248d9795ab3de7292e708e93acfec077",
                 defaults={"showCPU": True, "showGPU": False, "showMemory": True, "showDisk": False, "showNetworkDot": False}),
    "pulse": dict(name="Pulse", repo="emgeorrk/pulse", version="1.0.6", tag="v1.0.6", file="Pulse-1.0.6-arm64.zip",
                  sha256="5220ce7026cfa3a48c5820d913f987e20104af5c7f007c4a860ba7af9bad4607", files=pulse),
    "dodopulse": dict(name="DodoPulse", note="shows temperature too", repo="DodoApps/dodopulse", version="1.1.1", tag="v1.1.1",
                      file="DodoPulse-1.1.1.dmg", sha256="669812429370ba6e6fb3f0d8224bb59a18d29c6b50440483dc999fe47045d040",
                      defaults={"showMenuBarDetails": True}),
}


def run(*command, **options):
    return subprocess.run([str(c) for c in command], check=True, capture_output=True, text=True, **options).stdout


def fetch(key, app):
    """The app as published, downloaded once and checked."""
    if "repo" not in app:
        if not app["app"].exists():
            sys.exit("Build Stats Lite first: make")
        return app["app"]
    folder = WORK / key / app["version"]
    archive = folder / app["file"]
    if not archive.exists():
        folder.mkdir(parents=True, exist_ok=True)
        part = archive.with_suffix(".part")
        run("curl", "-fsSL", "-o", part, GITHUB % (app["repo"], app["tag"], app["file"]))
        part.rename(archive)
    if hashlib.sha256(archive.read_bytes()).hexdigest() != app["sha256"]:
        sys.exit(f"{archive} is not the file this benchmark was made with")
    unpacked = folder / "app"
    if not unpacked.exists():
        if archive.suffix == ".zip":
            run("ditto", "-x", "-k", archive, unpacked)
        else:
            with tempfile.TemporaryDirectory() as mount:
                run("hdiutil", "attach", "-nobrowse", "-readonly", "-noautoopen", "-mountpoint", mount, archive, stdin=subprocess.DEVNULL)
                try:
                    unpacked.mkdir()
                    for found in Path(mount).glob("*.app"):
                        run("ditto", found, unpacked / found.name)
                finally:
                    run("hdiutil", "detach", mount)
    return next(unpacked.glob("*.app"))


def prepare(key, app, scratch):
    """A copy with an identity and a home folder of its own, and the settings to compare."""
    copy, home, bundle_id = scratch / (key + ".app"), scratch / key, "dev.statslite.rival-" + key
    run("ditto", fetch(key, app), copy)
    info = copy / "Contents/Info.plist"
    plist = plistlib.loads(info.read_bytes())
    plist["CFBundleIdentifier"] = bundle_id
    info.write_bytes(plistlib.dumps(plist))
    run("codesign", "--force", "--deep", "--sign", "-", copy)
    support = home / "Library/Application Support"
    support.mkdir(parents=True)
    (home / "Library/Preferences").mkdir()
    # Started without Launch Services, so what an app asks of them in its Info.plist is up to us.
    environment = os.environ | plist.get("LSEnvironment", {}) | {"HOME": str(home), "CFFIXED_USER_HOME": str(home)}
    for name, value in app.get("defaults", {}).items():
        kind = "-bool" if isinstance(value, bool) else "-int" if isinstance(value, int) else "-float" if isinstance(value, float) else "-string"
        run("defaults", "write", bundle_id, name, kind, str(value).lower() if kind == "-bool" else value, env=environment)
    for path, content in (app["files"](home) if "files" in app else {}).items():
        (support / path).parent.mkdir(parents=True, exist_ok=True)
        (support / path).write_text(content if isinstance(content, str) else json.dumps(content))
    return copy / "Contents/MacOS" / plist["CFBundleExecutable"], environment


def measure(key, app, scratch, tools, warm_up, seconds):
    program, environment = prepare(key, app, scratch)
    log = scratch / (key + ".log")
    with open(log, "w") as out:
        process = subprocess.Popen([program], stdout=out, stderr=out, env=environment | {"DYLD_INSERT_LIBRARIES": str(tools / "guard.dylib")})
        try:
            time.sleep(warm_up)
            if process.poll() is not None:
                return {"error": "ended by itself, see " + str(log)}
            median, mean, wakeups, power, memory, cpu = map(float, run(tools / "meter", seconds, process.pid).split())
            children = subprocess.run(["pgrep", "-P", str(process.pid)], capture_output=True, text=True).stdout.split()
        finally:
            process.send_signal(signal.SIGTERM)
            try:
                process.wait(5)
            except subprocess.TimeoutExpired:
                process.kill()
                process.wait()
            # macOS keeps the settings of the copy in the real home folder whatever $HOME says.
            subprocess.run(["defaults", "delete", "dev.statslite.rival-" + key], capture_output=True)
    if os.environ.get("GUARD_VERBOSE"):
        print(*[l for l in log.read_text(errors="replace").splitlines() if "GUARD" in l], sep="\n")
    seen = re.search(r"GUARD items=(\d+) visible=(\d+) windows=(\d+)", log.read_text(errors="replace"))
    items, visible, windows = map(int, seen.groups()) if seen else (None, None, None)
    return dict(cpu=cpu, median=median, mean=mean, wakeups=wakeups, milliwatts=power, megabytes=memory, items=items, visible=visible, windows=windows, children=len(children))


def middle(runs, what):
    return statistics.median(r[what] for r in runs)


def table(results):
    lines = ["| | Instructions/s | CPU | Power | Wake-ups/s | Memory |", "|---|--:|--:|--:|--:|--:|"]
    for key in sorted(results, key=lambda k: middle(results[k], "mean")):
        app, runs = APPS[key], results[key]
        name = "**Stats Lite**" if key == "lite" else f"[{app['name']}](https://github.com/{app['repo']}) {app['version']}" + (f" ({app['note']})" if "note" in app else "")
        lines.append(f"| {name} | {middle(runs, 'mean') / 1000:.2f} M | {middle(runs, 'cpu'):.2f}% | {middle(runs, 'milliwatts'):.2f} mW "
                     f"| {middle(runs, 'wakeups'):.1f} | {middle(runs, 'megabytes'):.0f} MB |")
    return "\n".join(lines)


LOOKS = {  # ink, quieter ink, line, ours, the others
    "light": ("#1f2328", "#59636e", "#d1d9e0", "#257de0", "#b4bbc4"),
    "dark": ("#f0f6fc", "#9198a1", "#3d444d", "#338ced", "#545d68"),
}


def chart(results, look):
    """The table's first and last column as bars, both from zero and to scale."""
    ink, quiet, line, ours, others = LOOKS[look]
    keys = sorted(results, key=lambda k: middle(results[k], "mean"))
    row, top, left = 30, 46, 128
    height = top + row * len(keys) + 6
    parts = []

    def text(x, y, content, color=quiet, weight=400, anchor="start", size=13):
        parts.append(f'<text x="{x}" y="{y}" fill="{color}" font-size="{size}" font-weight="{weight}" text-anchor="{anchor}">{content}</text>')

    def bars(x, width, title, what, scale, show):
        text(x, 20, title, ink, 600)
        most = max(middle(results[k], what) for k in keys)
        for i, key in enumerate(keys):
            value, y = middle(results[key], what), top + row * i
            w = max(value / most * width, 1.5)
            r = min(4, w / 2)
            parts.append(f'<path d="M{x} {y}h{w - r:.1f}a{r:.1f} {r:.1f} 0 0 1 {r:.1f} {r:.1f}v{16 - 2 * r:.1f}a{r:.1f} {r:.1f} 0 0 1 -{r:.1f} {r:.1f}H{x}z" fill="{ours if key == "lite" else others}"/>')
            text(round(x + w + 7, 1), y + 12.5, show(value / scale), ink if key == "lite" else quiet, 600 if key == "lite" else 400)
        parts.append(f'<path d="M{x - .5} {top - 6}V{height - 8}" stroke="{line}"/>')

    for i, key in enumerate(keys):
        text(left - 12, top + row * i + 12.5, APPS[key]["name"], ink, 600 if key == "lite" else 400, "end")
    bars(left, 300, "Million instructions per second", "mean", 1000, lambda v: f"{v:.2f}" if v < 1 else f"{v:.0f}")
    bars(left + 392, 180, "Memory, MB", "megabytes", 1, lambda v: f"{v:.0f}")
    label = "; ".join(f"{APPS[k]['name']} {middle(results[k], 'mean') / 1000:.2f} million instructions per second, {middle(results[k], 'megabytes'):.0f} MB" for k in keys)
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 760 {height}" width="760" height="{height}" role="img" aria-label="{label}" '
            f'font-family="-apple-system, BlinkMacSystemFont, Segoe UI, Helvetica, Arial, sans-serif">' + "\n".join(parts) + "</svg>\n")


def show(results, draw):
    for key, runs in results.items():  # an item that macOS hides may do less work
        results[key] = [r for r in runs if r.get("visible")]
        if len(results[key]) < len(runs):
            print(f"{APPS[key]['name']}: {len(runs) - len(results[key])} of {len(runs)} runs left out, failed or not visible in the menu bar")
    results = {key: runs for key, runs in results.items() if runs}
    print("\n" + table(results))
    for look in LOOKS if draw else ():
        (ROOT / f"docs/rivals-{look}.svg").write_text(chart(results, look))


def main():
    parse = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parse.add_argument("--rounds", type=int, default=3)
    parse.add_argument("--seconds", type=int, default=30)
    parse.add_argument("--warm-up", type=int, default=17)
    parse.add_argument("--only", default=",".join(APPS))
    parse.add_argument("--fetch", action="store_true", help="only download and check")
    parse.add_argument("--out", type=Path, default=ROOT / "build/rivals.json")
    parse.add_argument("--chart", action="store_true", help="also draw docs/rivals-*.svg")
    parse.add_argument("--again", action="store_true", help="table and chart from --out, without measuring")
    options = parse.parse_args()
    keys = options.only.split(",")
    if options.again:
        return show({key: app["runs"] for key, app in json.loads(options.out.read_text())["apps"].items()}, options.chart)
    for key in keys:
        fetch(key, APPS[key])
    if options.fetch:
        return
    results = {key: [] for key in keys}
    scratch = Path(tempfile.mkdtemp(prefix="rivals-"))
    try:
        run("clang", "-O2", ROOT / "bench/meter.c", "-o", scratch / "meter")
        run("clang", "-dynamiclib", "-fobjc-arc", "-arch", "arm64", "-arch", "x86_64", ROOT / "bench/rivals/guard.m", "-framework", "AppKit", "-o", scratch / "guard.dylib")
        for number in range(options.rounds):
            order = keys[number % len(keys):] + keys[:number % len(keys)]  # nobody always goes first
            for key in order:
                turn = scratch / f"{number}-{key}"
                turn.mkdir()
                result = measure(key, APPS[key], turn, scratch, options.warm_up, options.seconds)
                print(f"round {number + 1}  {APPS[key]['name']:<11}", json.dumps(result), flush=True)
                results[key].append(result)
    finally:
        if not any("error" in r for runs in results.values() for r in runs):
            shutil.rmtree(scratch, ignore_errors=True)
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(dict(
        machine=run("sysctl", "-n", "machdep.cpu.brand_string").strip(), macos=run("sw_vers", "-productVersion").strip(), date=time.strftime("%Y-%m-%d"),
        seconds=options.seconds, apps={key: dict(name=APPS[key]["name"], version=APPS[key].get("version"), note=APPS[key].get("note"), runs=runs) for key, runs in results.items()}), indent=1))
    show(results, options.chart)


if __name__ == "__main__":
    main()
