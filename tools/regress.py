#!/usr/bin/env python3
"""Regression run on Linux (docs/testing.md): what tools/regress.ps1 does on Windows, with the same cases, rules and exit code.

  tools/regress.py --quick         format tests and the quick game cases: on every change
  tools/regress.py                 format tests, every game case, every scenario
  tools/regress.py --sweeps        also the data sweeps and the all-interiors sweep
  tools/regress.py --only trade    just the cases and scenarios whose name or file name matches; no format tests
  tools/regress.py --window        with a window and sound, in real time, to compare with the usual run
  tools/regress.py --watch         the play test, to look at: one game in a larger window, with a picture of every stage

Exit code 0 only when everything that ran passed; a known failure is listed apart. Build the game first (tools/build.sh): this does
not, and refuses a game older than its sources (--stale runs it anyway). Test runs use save folders of their own (Regress...).
"""
import argparse
import fcntl
import os
import re
import shutil
import signal
import subprocess
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build" / "regress"
FORMATS = ROOT / "build" / "formats"
PLUGIN = ROOT / "Ashlands" / "Plugins" / "AshImport"
QUIET_LIMIT = 300  # seconds without a word from a game until it counts as hung
BAD_LINE = re.compile(r"Fatal error|Assertion failed|Unhandled Exception|Caught signal|symbol lookup error", re.I)


def default_games():
    ram = os.sysconf("SC_PAGE_SIZE") * os.sysconf("SC_PHYS_PAGES") / 2**30
    return int(max(1, min(6, (os.cpu_count() or 1) // 8, ram // 12)))


def find_data():
    """The Data Files folder, as the game finds it; empty if it is nowhere (the game may still know better)."""
    if told := os.environ.get("ASH_MW_DATA"):
        return told
    home = Path.home()
    try:
        chosen = (home / ".config/Epic/Ashlands/install.txt").read_text(encoding="utf-8-sig").strip()
        if (Path(chosen) / "Morrowind.esm").is_file():
            return chosen
    except OSError:
        pass
    for steam in (".local/share/Steam", ".steam/steam", "snap/steam/common/.local/share/Steam", ".var/app/com.valvesoftware.Steam/.local/share/Steam"):
        libraries = [str(home / steam)]
        try:
            libraries += re.findall(r'"path"\s+"(.+)"', (home / steam / "steamapps/libraryfolders.vdf").read_text(encoding="utf-8"))
        except OSError:
            pass
        for library in libraries:
            data = Path(library) / "steamapps/common/Morrowind/Data Files"
            if (data / "Morrowind.esm").is_file():
                return str(data)
    return ""


def lines_of(path):
    try:
        return [l for l in path.read_text(encoding="utf-8-sig", errors="replace").splitlines() if l]
    except OSError:
        return []


def last_words(job):
    lines = lines_of(job["log"]) + lines_of(job["out"])
    said = [l for l in lines if BAD_LINE.search(l)][:4] or lines_of(job["log"])[-2:]
    return [re.sub(r"^\[.*?\]\[.*?\]", "", l) for l in said]


def read_cases():
    cases = {}
    for file in sorted((ROOT / "tests/cases").glob("*.txt")):
        case = None
        for line in file.read_text(encoding="utf-8-sig").splitlines():
            if m := re.match(r"case:\s*(.+?)\s*$", line):
                if m[1] in cases:
                    sys.exit(f"Two cases are called {m[1]}.")
                case = cases[m[1]] = {"file": file, "tags": "", "known": "", "known-at": "", "seconds": 5.0}
            elif case is not None and (m := re.match(r"(tags|known|known-at):\s*(.+)$", line)):
                case[m[1]] = m[2].strip()
    for name, case in cases.items():
        if case["known"] and not case["known-at"]:
            sys.exit(f"{name} is a known failure but has no known-at: (where it must fail).")
    return cases


def tagged(case, tag):
    return re.search(rf"\b{tag}\b", case["tags"]) is not None


def read_scenario(file):
    s = {"kind": "scenario", "name": file.stem, "cell": "", "until": "", "seconds": 120, "commands": [], "expect": [], "forbid": []}
    for line in file.read_text(encoding="utf-8-sig").splitlines():
        if m := re.match(r"(cell|until):\s*(.+)$", line):
            s[m[1]] = m[2].strip()
        elif m := re.match(r"seconds:\s*(\d+)", line):
            s["seconds"] = int(m[1])
        elif m := re.match(r"(expect|forbid):\s*(.+)$", line):
            s[m[1]].append(m[2].strip())
        elif m := re.match(r"([\d.]+)\|(.+)$", line):
            s["commands"].append(f"Ash.Delay {m[1]} {m[2]}")
    return s


class Run:
    def __init__(self, args):
        self.args = args
        self.cases = read_cases()
        self.data = find_data()
        self.editor = Path(os.environ.get("UE_ROOT") or Path.home() / "UE_5.9") / "Engine/Binaries/Linux/UnrealEditor"
        self.failed, self.known, self.mended = [], [], []  # (name, lines)
        self.seen, self.case_times = set(), {}
        self.passed = self.runs = 0
        self.put = []  # (case, where a walker had to be put down at its goal)
        self.queue, self.active = [], []
        self.format_tests = None

    def fail(self, name, *lines):
        self.failed.append((name, [l for l in lines if l]))

    # ---- Before the games ----
    def check_built(self):
        if not os.access(self.editor, os.X_OK):
            sys.exit(f"No Unreal Engine at {self.editor}. Set UE_ROOT to the folder that holds Engine/.")
        built = [*(ROOT / "Ashlands/Binaries/Linux").glob("*.so"), *(PLUGIN / "Binaries/Linux").glob("*.so")]
        if not built:
            sys.exit("The game is not built: bash tools/build.sh")
        folders = (ROOT / "Ashlands/Source", PLUGIN / "Source", ROOT / "Source/AshFormats/src", ROOT / "Source/AshFormats/include")
        newest = max((f for d in folders for f in d.rglob("*") if f.suffix in (".cpp", ".h", ".cs")), key=lambda f: f.stat().st_mtime)
        if newest.stat().st_mtime > max(f.stat().st_mtime for f in built) and not self.args.stale:
            sys.exit(f"The built game is older than {newest.name}. Build it, or use --stale.")

    def build_formats(self):
        log = OUT / "build.log"
        with log.open("w") as f:
            for command in (["cmake", "-S", ROOT / "Source/AshFormats", "-B", FORMATS, "-DCMAKE_BUILD_TYPE=Release"], ["cmake", "--build", FORMATS, "--parallel"]):
                if subprocess.run(command, stdout=f, stderr=subprocess.STDOUT).returncode:
                    sys.exit(f"format build failed: {log}")

    def start_format_tests(self):
        """They run beside the games."""
        if not self.data:
            print("   no game data found (ASH_MW_DATA): the format tests that need it are skipped")
        env = dict(os.environ, **({"ASH_MW_DATA": self.data} if self.data else {}))
        with (OUT / "formats.log").open("w") as f:
            self.format_tests = subprocess.Popen([FORMATS / "ash_formats_tests"], stdout=f, stderr=subprocess.STDOUT, env=env)

    def data_sweeps(self):
        if not self.data:
            self.fail("data sweeps", "no game data found; set ASH_MW_DATA")
            return
        print("== data sweeps", flush=True)
        for name, more in (("quests", [ROOT / "Ashlands/Content/Ashlands/Data"]), ("links", [])):
            with (OUT / f"{name}.txt").open("w") as f:
                code = subprocess.run([FORMATS / "sweep", name, self.data, *more], stdout=f, stderr=subprocess.STDOUT).returncode
            print("  ", *lines_of(OUT / f"{name}.txt")[-1:])
            if code < 0:  # what it finds is for reading, as on Windows; a crash is not
                self.fail(f"sweep {name}", f"ended by signal {-code}")

    def plan(self):
        a = self.args
        only = re.compile(a.only, re.I) if a.only else None
        for line in lines_of(OUT / "case-times.txt"):
            name, _, seconds = line.partition("|")
            if name in self.cases:
                self.cases[name]["seconds"] = float(seconds)
        self.wanted = [n for n, c in self.cases.items() if (not only or only.search(n) or only.search(c["file"].stem))
                       and (not a.quick or tagged(c, "quick")) and (a.window or not tagged(c, "window"))]
        self.modded = [n for n in self.wanted if tagged(self.cases[n], "plugins")]
        if self.modded:
            self.queue.append({"kind": "cases", "names": self.modded})
        shares = [{"names": set(), "seconds": 0.0} for _ in range(a.games)]
        for name in sorted((n for n in self.wanted if n not in self.modded), key=lambda n: -self.cases[n]["seconds"]):
            share = min(shares, key=lambda s: s["seconds"])
            share["names"].add(name)
            share["seconds"] += self.cases[name]["seconds"]
        self.queue += [{"kind": "cases", "names": [n for n in self.wanted if n in s["names"]]} for s in shares if s["names"]]
        self.scenarios = 0
        if not a.quick:
            for file in sorted((ROOT / "tests/scenarios").glob("*.txt")):
                if (only and not only.search(file.stem)) or (file.stem.startswith("sweep-") and not a.sweeps):
                    continue
                self.queue.append(read_scenario(file))
                self.scenarios += 1
        if not self.queue:
            sys.exit("Nothing matches.")

    # ---- The games ----
    def start(self, job):
        self.runs += 1
        saves = f"Regress{self.runs}"
        shutil.rmtree(ROOT / "Ashlands/Saved/SaveGames" / saves, ignore_errors=True)
        base = OUT / (f"cases-{self.runs}" if job["kind"] == "cases" else job["name"])
        job.update(log=base.with_name(base.name + ".log"), out=base.with_name(base.name + ".out"), lines=0, began=time.monotonic(), heard=time.monotonic())
        job["log"].unlink(missing_ok=True)
        if job["kind"] == "cases":
            job["results"] = base.with_name(base.name + ".results")
            job["results"].unlink(missing_ok=True)
            plan = base.with_name(base.name + ".plan")
            files = dict.fromkeys(str(self.cases[n]["file"]) for n in job["names"])
            plan.write_text("\n".join([*files, *(f"only {n}" for n in job["names"])]) + "\n", encoding="utf-8")
            where = "/Engine/Maps/Entry?AshCell=imperial_prison_ship"
            more = [f"-AshCases={plan}", f"-AshResults={job['results']}"]
            if job["names"][0] in self.modded:
                more.append(f"-AshMods={ROOT / 'build/test-mods'}")
        else:
            where = f"/Engine/Maps/Entry?AshCell={job['cell']}" if job["cell"] else "/Engine/Maps/Entry?AshWorld"
            more = [f"-ExecCmds={', '.join(job['commands'])}"]
        how = ["-windowed", "-ResX=1600", "-ResY=900", f"-AshShots={OUT / 'shots'}"] if self.args.watch else ["-windowed", "-ResX=960", "-ResY=540"] if self.args.window else ["-nullrhi", "-Multiprocess", "-nosound", "-UseFixedTimeStep", "-FPS=30"]
        command = [self.editor, ROOT / "Ashlands/Ashlands.uproject", where, "-game", *how, "-unattended", "-nosplash", *self.args.extra.split(),
                   *more, f"-AshSaves={saves}", f"-abslog={job['log']}"]
        with job["out"].open("w") as f:
            job["game"] = subprocess.Popen(command, stdin=subprocess.DEVNULL, stdout=f, stderr=subprocess.STDOUT)
        self.active.append(job)

    @staticmethod
    def stop(job):
        if job["game"].poll() is None:
            job["game"].kill()
            job["game"].wait()

    def set_result(self, name, r):
        case = self.cases[name]
        if name in self.seen:
            self.fail(name, "reported twice")
            return
        self.seen.add(name)
        if r["ok"]:
            if case["known"]:
                self.mended.append(f"{name} (was: {case['known']})")
            self.passed += 1
            return
        found = [f"expected: {r['expected']}", f"found:    {r['actual']}"]
        if case["known"] and re.search(case["known-at"], f"{r['expected']} | {r['actual']}", re.I):
            self.known.append((name, [case["known"], *found]))
            return
        self.fail(name, f"at {r['at']}", *found, *r["more"], case["known"] and f"a known failure, but not in the known way ({case['known-at']})")

    def step_cases(self, job):
        """True when the job is over."""
        exited = job["game"].poll() is not None  # asked before reading: what it wrote last is not lost
        lines = lines_of(job["results"])
        if len(lines) > job["lines"]:
            job["lines"], job["heard"] = len(lines), time.monotonic()
        done = any(l.startswith("DONE|") for l in lines)
        hung = time.monotonic() - job["heard"] > QUIET_LIMIT
        if not (done or exited or hung):
            return False
        self.stop(job)
        now, got = "", {}
        for line in lines:
            f = line.split("|") + [""] * 7
            if f[0] == "START":
                now = f[1]
            elif f[0] in ("PASS", "FAIL"):
                got[f[1]] = {"ok": f[0] == "PASS", "real": f[3], "at": f[4], "expected": f[5], "actual": f[6], "more": []}
                now = ""
            elif f[0] == "TELEPORT":
                self.put.append((f[1], f[2]))
            elif f[0] in ("STATE", "RECENT") and f[1] in got:
                got[f[1]]["more"].append(("player:   " if f[0] == "STATE" else "log:      ") + f[2])
        for name in job["names"]:
            if name in got:
                self.case_times[name] = got[name]["real"]
                self.set_result(name, got[name])
        if bad := next((l for l in lines if l.startswith("BAD|")), None):
            self.fail("cases", bad[4:])
            return True
        left = [n for n in job["names"] if n not in got]
        if left and not done:
            how = f"the game ended early (exit code {job['game'].returncode})" if exited else "the game stopped answering"
            if now:  # the case it was in has failed; the others get another game
                self.seen.add(now)
                self.fail(now, how, *last_words(job))
                left = [n for n in left if n != now]
            elif job.get("again"):
                self.fail("game", f"{how} twice between cases", *last_words(job))
                return True
            if left:
                self.queue.insert(0, {"kind": "cases", "names": left, "again": not now})
        return True

    def step_scenario(self, job):
        exited = job["game"].poll() is not None
        text = lines_of(job["log"])

        def first(pattern, among):
            return next((l for l in among if re.search(pattern, l, re.I)), None)

        ended = bool(job["until"] and first(job["until"], text))
        closed = first("Log file closed", text) is not None
        late = time.monotonic() - job["began"] > job["seconds"]
        if not (exited or ended or closed or late):
            return False
        self.stop(job)
        text = [l for l in lines_of(job["log"]) if not re.search("ExecCmds|Command Line|LogCsv", l, re.I)]
        wrong = [f"missing: {e}" for e in job["expect"] if first(e, text) is None]
        wrong += [f"present: {l}" for p in job["forbid"] if (l := first(p, text)) is not None]
        if not job["expect"] and not job["forbid"]:
            wrong.append("the scenario checks nothing")
        if exited and not closed:
            wrong += [f"the game ended early (exit code {job['game'].returncode})", *last_words(job)]
        if late and not ended and not closed:
            wrong.append(f"not over after {job['seconds']} s")
        if wrong:
            self.fail(job["name"], *wrong)
        else:
            self.passed += 1
        if job["name"].startswith("sweep-"):
            for line in text:
                if "Sweep done: " in line:
                    print("  ", line.split("Sweep done: ", 1)[1])
        return True

    def play(self):
        try:
            while self.queue or self.active:
                while self.queue and len(self.active) < self.args.games:
                    self.start(self.queue.pop(0))
                time.sleep(0.5)
                for job in list(self.active):
                    if self.step_cases(job) if job["kind"] == "cases" else self.step_scenario(job):
                        self.active.remove(job)
            if self.format_tests:
                if self.format_tests.wait():
                    self.fail("format tests", *[l.strip() for l in lines_of(OUT / "formats.log") if "FAIL" in l][:8], f"see {OUT / 'formats.log'}")
                else:
                    self.passed += 1
        finally:
            for job in self.active:
                self.stop(job)
            if self.format_tests and self.format_tests.poll() is None:
                self.format_tests.kill()

    def go(self):
        a, began = self.args, time.monotonic()
        self.check_built()
        self.plan()
        if not a.only or a.sweeps or self.modded:
            print("== building the format library", flush=True)
            self.build_formats()
        if self.modded:
            mods = ROOT / "build/test-mods"
            shutil.rmtree(mods, ignore_errors=True)
            subprocess.run([FORMATS / "makemods", mods], check=True, stdout=subprocess.DEVNULL)
        if a.sweeps and not a.only:
            self.data_sweeps()
        if not a.only:
            self.start_format_tests()
        print(f"== {'' if a.only else 'format tests, '}{len(self.wanted)} game cases, {self.scenarios} scenarios, {a.games} games at once", flush=True)
        self.play()

        for name in self.wanted:  # every case asked for must have said how it went
            if name not in self.seen:
                self.fail(name, "no result")
        if self.case_times:
            times = {n: self.case_times.get(n, c["seconds"]) for n, c in self.cases.items()}
            (OUT / "case-times.txt").write_text("".join(f"{n}|{t}\n" for n, t in times.items()), encoding="utf-8")
        if self.known:
            print("\nKnown failures (not counted):", *(f"  {n}: {l[0]}" for n, l in self.known), sep="\n")
        if self.mended:
            print("\nNow passing, take the known: line away:", *(f"  {m}" for m in self.mended), sep="\n")
        if self.put:
            print("\nPut there, for want of a way on foot (not counted):", *(f"  {n}: {w}" for n, w in self.put), sep="\n")
        if self.failed:
            print("\nFAILED:")
            for name, lines in self.failed:
                print(f"  {name}", *(f"      {l}" for l in lines), sep="\n")
        print(f"\n{self.passed} passed, {len(self.failed)} failed, {len(self.known)} known failures, {len(self.put)} teleports, in {time.monotonic() - began:.0f} s. Logs: {OUT}")
        return 1 if self.failed or not self.passed else 0


def main():
    p = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    p.add_argument("--quick", action="store_true", help="only cases tagged quick, no scenarios")
    p.add_argument("--only", default="", metavar="PATTERN", help="only what matches, by case, scenario or file name")
    p.add_argument("--sweeps", action="store_true", help="also the sweeps over all the data")
    p.add_argument("--window", action="store_true", help="with a window and sound, in real time")
    p.add_argument("--watch", action="store_true", help="the play test (or --only) in a larger window, with pictures in build/regress/shots")
    p.add_argument("--stale", action="store_true", help="run a game older than its sources")
    p.add_argument("--extra", default="", metavar="ARGS", help='more arguments for the game, as one: --extra="-AshLively=2"')
    p.add_argument("--games", type=int, choices=range(1, 9), default=default_games(), metavar="N", help="how many games at once, 1 to 8 (here: %(default)s)")
    args = p.parse_args()
    if not sys.platform.startswith("linux"):
        sys.exit("This is for Linux; on Windows use tools/regress.ps1.")
    if args.watch:
        args.window, args.games, args.only = True, 1, args.only or "^play-through$"
        shutil.rmtree(OUT / "shots", ignore_errors=True)
    signal.signal(signal.SIGTERM, lambda *_: sys.exit(143))  # so that the games are stopped too
    OUT.mkdir(parents=True, exist_ok=True)
    with (OUT / "lock").open("w") as lock:
        try:
            fcntl.flock(lock, fcntl.LOCK_EX | fcntl.LOCK_NB)
        except OSError:
            sys.exit("Another regression run is going on in this checkout.")
        try:
            return Run(args).go()
        except KeyboardInterrupt:
            return 130


if __name__ == "__main__":
    sys.exit(main())
