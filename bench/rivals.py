#!/usr/bin/env python3
"""Measures Stats Lite and other free menu bar monitors in the same state, in turns.

    make && python3 bench/rivals.py [--rounds 3] [--seconds 60] [--only lite,stats]
    python3 bench/rivals.py --write [results]   puts them into bench/results.json, README.md, BENCHMARKS.md and docs
    python3 bench/rivals.py --check             whether those say what bench/results.json says

Every app shows CPU and memory as numbers and is set to update every 2 seconds. Two, because
more do not fit next to a notch with every app, and an item that macOS hides may do less work.
Versions and checksums are pinned below. Each app runs as a copy with a bundle ID and a home
folder of its own, so installed apps and their settings are not touched. The menu bar has to be
visible: leave the screen on and unlocked. A run in which the item was not visible all the time
is repeated.
"""
import argparse, hashlib, json, os, plistlib, re, shutil, signal, statistics, subprocess, sys, tempfile, time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORK = ROOT / "build" / "rivals"
RESULTS = ROOT / "bench/results.json"
GITHUB = "https://github.com/%s/releases/download/%s/%s"
WATCH = 12  # seconds after measuring, to count the updates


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


def children(process):
    return len(subprocess.run(["pgrep", "-P", str(process.pid)], capture_output=True, text=True).stdout.split())


class App:
    """A copy of an app. It has been started once, so that what it does only the first time is over."""

    def __init__(self, key, scratch):
        self.key, self.scratch, self.runs = key, scratch, []
        self.program, self.environment = prepare(key, APPS[key], scratch)
        self.start("first")
        try:
            time.sleep(10)
        finally:
            self.stop()

    def start(self, name):
        self.log = self.scratch / f"{self.key}-{name}.log"
        with open(self.log, "w") as out:
            self.process = subprocess.Popen([self.program], stdout=out, stderr=out, env=self.environment | {"DYLD_INSERT_LIBRARIES": str(self.scratch / "guard.dylib")})

    def stop(self):
        self.process.send_signal(signal.SIGTERM)
        try:
            self.process.wait(5)
        except subprocess.TimeoutExpired:
            self.process.kill()
            self.process.wait()

    def watched(self):
        """What bench/rivals/guard.m has seen, before and after measuring."""
        found = re.findall(r"GUARD items=(\d+) visible=(\d+) windows=(\d+) updates=(\d+) seconds=(\d+)", self.log.read_text(errors="replace"))
        return [dict(zip(("items", "visible", "windows", "updates", "seconds"), map(int, f))) for f in found]

    def measure(self, name, warm_up, seconds):
        load = os.getloadavg()[0]
        self.start(name)
        try:
            time.sleep(warm_up)
            if self.process.poll() is not None:
                return {"error": "ended by itself, see " + str(self.log)}
            median, mean, wakeups, power, memory, cpu = map(float, run(self.scratch / "meter", seconds, self.process.pid).split())
            helpers = children(self.process)
            self.process.send_signal(signal.SIGUSR1)  # now that looking costs nothing any more: does it update as often as it should?
            time.sleep(WATCH + 2)
        except subprocess.CalledProcessError as failed:
            return {"error": failed.stderr.strip() + ", see " + str(self.log)}
        finally:
            self.stop()
        if os.environ.get("GUARD_VERBOSE"):
            print(*[l for l in self.log.read_text(errors="replace").splitlines() if "GUARD" in l], sep="\n")
        seen = self.watched()
        last = seen[-1] if seen else {}
        return dict(cpu=cpu, median=median, mean=mean, wakeups=wakeups, milliwatts=power, megabytes=memory, children=helpers, load=round(load, 1),
                    visible=min((s["visible"] for s in seen), default=0) if len(seen) == 2 else 0,
                    items=last.get("items"), windows=last.get("windows"), updates=last.get("updates"), watched=last.get("seconds"))

    def forget(self):  # macOS keeps the settings of the copy in the real home folder whatever $HOME says
        subprocess.run(["defaults", "delete", "dev.statslite.rival-" + self.key], capture_output=True)


# ---- What the runs say -------------------------------------------------------------------
def average(runs, what):
    """Over all the time measured. A median would hide work that is done rarely, and we have most of that."""
    return statistics.fmean(r[what] for r in runs)


def millions(thousands):
    return f"{thousands / 1000:.2f}"


def interval(runs):
    """Seconds between two changes of the picture, None: not known, or too few to tell."""
    updates = sum(r.get("updates") or 0 for r in runs)
    return sum(r.get("watched") or 0 for r in runs) / updates if updates >= 3 * len(runs) else None


def notes(key, runs):
    said = [APPS[key]["note"]] if "note" in APPS[key] else []
    every = interval(runs)
    if every and every < 1.5:
        said.append(f"updates every {every:.1f} s")
    if max(r["children"] for r in runs):
        said.append("its helper processes are not counted")
    return f" ({'; '.join(said)})" if said else ""


def by_cost(results):
    return sorted(results, key=lambda k: average(results[k], "mean"))


def table(results):
    lines = ["| | Instructions/s | from run to run | CPU | Power | Wake-ups/s | Memory |", "|---|--:|--:|--:|--:|--:|--:|"]
    for key in by_cost(results):
        app, runs = APPS[key], results[key]
        name = "**Stats Lite**" if key == "lite" else f"[{app['name']}](https://github.com/{app['repo']}) {app['version']}"
        each = [r["mean"] for r in runs]
        lines.append(f"| {name}{notes(key, runs)} | {millions(average(runs, 'mean'))} M | {millions(min(each))} to {millions(max(each))} | {average(runs, 'cpu'):.2f}% "
                     f"| {average(runs, 'milliwatts'):.2f} mW | {average(runs, 'wakeups'):.1f} | {average(runs, 'megabytes'):.0f} MB |")
    return "\n".join(lines)


LOOKS = {  # ink, quieter ink, line, ours, the others
    "light": ("#1f2328", "#59636e", "#d1d9e0", "#257de0", "#b4bbc4"),
    "dark": ("#f0f6fc", "#9198a1", "#3d444d", "#338ced", "#545d68"),
}


def chart(results, look):
    """The table's first and last column as bars, both from zero and to scale."""
    ink, quiet, line, ours, others = LOOKS[look]
    keys = by_cost(results)
    row, top, left = 30, 46, 128
    height = top + row * len(keys) + 6
    parts = []

    def text(x, y, content, color=quiet, weight=400, anchor="start", size=13):
        parts.append(f'<text x="{x}" y="{y}" fill="{color}" font-size="{size}" font-weight="{weight}" text-anchor="{anchor}">{content}</text>')

    def bars(x, width, title, what, scale, show):
        text(x, 20, title, ink, 600)
        most = max(average(results[k], what) for k in keys)
        for i, key in enumerate(keys):
            value, y = average(results[key], what), top + row * i
            w = max(value / most * width, 1.5)
            r = min(4, w / 2)
            parts.append(f'<path d="M{x} {y}h{w - r:.1f}a{r:.1f} {r:.1f} 0 0 1 {r:.1f} {r:.1f}v{16 - 2 * r:.1f}a{r:.1f} {r:.1f} 0 0 1 -{r:.1f} {r:.1f}H{x}z" fill="{ours if key == "lite" else others}"/>')
            text(round(x + w + 7, 1), y + 12.5, show(value / scale), ink if key == "lite" else quiet, 600 if key == "lite" else 400)
        parts.append(f'<path d="M{x - .5} {top - 6}V{height - 8}" stroke="{line}"/>')

    for i, key in enumerate(keys):
        text(left - 12, top + row * i + 12.5, APPS[key]["name"], ink, 600 if key == "lite" else 400, "end")
    bars(left, 300, "Million instructions per second", "mean", 1000, lambda v: f"{v:.2f}" if v < 1 else f"{v:.0f}")
    bars(left + 392, 180, "Memory, MB", "megabytes", 1, lambda v: f"{v:.0f}")
    label = "; ".join(f"{APPS[k]['name']} {average(results[k], 'mean') / 1000:.2f} million instructions per second, {average(results[k], 'megabytes'):.0f} MB" for k in keys)
    return (f'<svg xmlns="http://www.w3.org/2000/svg" viewBox="0 0 760 {height}" width="760" height="{height}" role="img" aria-label="{label}" '
            f'font-family="-apple-system, BlinkMacSystemFont, Segoe UI, Helvetica, Arial, sans-serif">' + "\n".join(parts) + "</svg>\n")


def valid(runs):  # an item that macOS hides may do less work
    return [r for r in runs if r.get("visible")]


def picture(alt):
    return ('<picture>\n  <source media="(prefers-color-scheme: dark)" srcset="docs/rivals-dark.svg">\n'
            f'  <img src="docs/rivals-light.svg" width="760" alt="{alt}">\n</picture>')


def documents(data):
    """Everything in the repository that is made from the results: {file: its content}."""
    all_runs = {key: app["runs"] for key, app in data["apps"].items()}
    results = {key: valid(runs) for key, runs in all_runs.items() if valid(runs)}
    assert "lite" in results and len(results) > 1, "nothing to compare"
    lite, others = results["lite"], [average(results[k], "mean") / 1000 for k in results if k != "lite"]
    count = {1: "one run", 2: "two runs", 3: "three runs"}
    numbers = {len(runs) for runs in results.values()}
    runs = count.get(min(numbers), f"{min(numbers)} runs") if len(numbers) == 1 else f"{min(numbers)} to {max(numbers)} runs"
    left_out = {key: len(all_runs[key]) - len(valid(all_runs[key])) for key in all_runs}
    unseen = ", ".join(f"{n} of {APPS[k]['name']}" for k, n in left_out.items() if n)
    build = f" Stats Lite was built from commit {data['commit']}." if data.get("commit") else ""
    on = {"battery": ", on battery", "adapter": ", plugged in"}.get(data.get("power"), "") + (", in Low Power Mode" if data.get("low_power_mode") else "")
    readme = "\n\n".join([
        f"On an {data['machine'].removeprefix('Apple ')}, Stats Lite needs **{millions(average(lite, 'mean'))} million instructions a second** and **{average(lite, 'megabytes'):.0f} MB** of memory. "
        f"{len(others)} other free monitors need {min(others):.0f} to {max(others):.0f} million.",
        picture(f"Bars: instructions per second and memory of {len(results)} menu bar monitors, CPU and memory as numbers, every 2 seconds. "
                f"Stats Lite needs {millions(average(lite, 'mean'))} million instructions a second, the others {min(others):.0f} to {max(others):.0f} million.")])
    benchmarks = "\n\n".join([
        f"Measured on {data['date']} on an {data['machine']} with macOS {data['macos']}, in normal use{on}.{build}",
        picture(f"Bars: instructions per second and memory of {len(results)} menu bar monitors. The numbers are in the table below."),
        table(results),
        f"The mean of {runs} of {data['seconds']} seconds for every app, in turns. " + (f"Left out, because the app failed or its item was not visible all the time: {unseen}. " if unseen else "")
        + "Every single run is in [bench/results.json](bench/results.json)."])
    out = {}
    for name, text in (("README.md", readme), ("BENCHMARKS.md", benchmarks)):
        old = (ROOT / name).read_text()
        out[name], found = re.subn(r"(<!-- bench/rivals.py writes this -->\n).*?(\n<!-- until here -->)", lambda m: m[1] + text + m[2], old, flags=re.S)
        assert found == 1, f"{name} has no place for the results"
    for look in LOOKS:
        out[f"docs/rivals-{look}.svg"] = chart(results, look)
    return out


def machine():
    def ask(*command):
        return subprocess.run(command, capture_output=True, text=True).stdout.strip()
    battery = "Battery Power" in ask("pmset", "-g", "batt")
    return dict(machine=ask("sysctl", "-n", "machdep.cpu.brand_string"), macos=ask("sw_vers", "-productVersion"), date=time.strftime("%Y-%m-%d"),
                commit=ask("git", "-C", str(ROOT), "describe", "--always", "--dirty"), power="battery" if battery else "adapter",
                low_power_mode=bool(re.search(r"lowpowermode\s+1", ask("pmset", "-g"))))


def main():
    parse = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    parse.add_argument("--rounds", type=int, default=3)
    parse.add_argument("--seconds", type=int, default=60)
    parse.add_argument("--warm-up", type=int, default=20)
    parse.add_argument("--only", default=",".join(APPS))
    parse.add_argument("--fetch", action="store_true", help="only download and check")
    parse.add_argument("--out", type=Path, default=ROOT / "build/rivals.json")
    parse.add_argument("--write", type=Path, nargs="?", const=ROOT / "build/rivals.json", metavar="results")
    parse.add_argument("--check", action="store_true")
    options = parse.parse_args()
    if options.write:
        data = options.write.read_text()
        for name, content in documents(json.loads(data)).items():
            (ROOT / name).write_text(content)
        RESULTS.write_text(data)
        return
    if options.check:
        wrong = [name for name, content in documents(json.loads(RESULTS.read_text())).items() if (ROOT / name).read_text() != content]
        sys.exit(f"Not what bench/results.json says: {', '.join(wrong)}. Run bench/rivals.py --write bench/results.json" if wrong else 0)
    keys = options.only.split(",")
    for key in keys:
        fetch(key, APPS[key])
    if options.fetch:
        return
    scratch, apps, conditions = Path(tempfile.mkdtemp(prefix="rivals-")), {}, machine()
    try:
        run("clang", "-O2", ROOT / "bench/meter.c", "-o", scratch / "meter")
        run("clang", "-dynamiclib", "-fobjc-arc", f"-DWATCH={WATCH}", "-arch", "arm64", "-arch", "x86_64", ROOT / "bench/rivals/guard.m",
            "-framework", "AppKit", "-framework", "QuartzCore", "-o", scratch / "guard.dylib")
        for key in keys:
            apps[key] = App(key, scratch)
        for number in range(2 * options.rounds):  # the second half is for those with runs that do not count
            shift = number % len(keys)
            order = keys[shift:] + keys[:shift]  # nobody always goes first,
            for key in order[::-1] if number % 2 else order:  # or always follows the same one
                app = apps[key]
                if len(valid(app.runs)) == options.rounds or (number >= options.rounds and not valid(app.runs)):
                    continue
                result = app.measure(str(number), options.warm_up, options.seconds)
                print(f"round {number + 1}  {APPS[key]['name']:<15}", json.dumps(result), flush=True)
                app.runs.append(result)
    finally:
        for app in apps.values():
            app.forget()
        if not any("error" in r for app in apps.values() for r in app.runs):
            shutil.rmtree(scratch, ignore_errors=True)
    options.out.parent.mkdir(parents=True, exist_ok=True)
    options.out.write_text(json.dumps(conditions | dict(seconds=options.seconds, apps={
        key: dict(name=APPS[key]["name"], version=APPS[key].get("version"), runs=app.runs) for key, app in apps.items()}), indent=1) + "\n")
    results = {key: valid(app.runs) for key, app in apps.items() if valid(app.runs)}
    print("\n" + table(results))
    for key, app in apps.items():
        every = interval(valid(app.runs))
        print(f"{APPS[key]['name']}: {len(valid(app.runs))} of {len(app.runs)} runs count,", f"a new picture every {every:.1f} s" if every else "too few new pictures to tell how often it updates")
    print("\nTo publish them: python3 bench/rivals.py --write", options.out)


if __name__ == "__main__":
    main()
