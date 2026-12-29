"""Build a port for every game in a folder (RECOMP_ROMS.bat runs this). This file is the same in every project that has it.

Every game in the folder and its subfolders goes through this project's `<name>_dragdrop.py recompile <file>` as its own
process, with its output in .local/build_ports/<port>.log. The project's own reader says what a file is and which port
folder it makes; files it refuses are left out and listed with its reason.

How many at once is chosen from the machine: about one port per 8 logical CPUs and per 6 GB of RAM (Type X and Global VR
games one at a time: their start check opens the game's window). A further port starts only while at least --min-free GB
of memory is free and the CPU is under 85%, and not sooner than 10 s after the last one.

Ports already built (Play.bat and b/Release/*Port.exe present) are skipped unless --force; a re-run after a stop picks up
where it left off. Windows only, as the ports are.
"""
import argparse
import ctypes
import os
import re
import subprocess
import sys
import time
from ctypes import wintypes
from importlib import import_module
from pathlib import Path

HERE = Path(__file__).resolve().parent
ROOT = HERE.parent
FRONT_END = next(HERE.glob("*_dragdrop.py"))
sys.path.insert(0, str(HERE))
front = import_module(FRONT_END.stem)
KIND = FRONT_END.stem.removesuffix("_dragdrop")          # cps1, neogeo, snes, x2 ...
PORTS = ROOT / ".local" / "ports"
LOGS = ROOT / ".local" / "build_ports"
EXTS = {"snes": (".sfc", ".smc", ".swc", ".fig", ".zip"), "x2": (".zip", ".rar", ".7z"),
        "neogeo": (".zip", ".cue", ".chd")}.get(KIND, (".zip",))
GB = 1024 ** 3
MIN_FREE_GB = 6.0
MAX_CPU = 85.0
STAGGER = 10.0


# ------------------------------------------- system metrics (no third-party modules)
class _MemoryStatus(ctypes.Structure):
    _fields_ = [("dwLength", wintypes.DWORD), ("dwMemoryLoad", wintypes.DWORD), ("ullTotalPhys", ctypes.c_ulonglong),
                ("ullAvailPhys", ctypes.c_ulonglong), ("ullTotalPageFile", ctypes.c_ulonglong),
                ("ullAvailPageFile", ctypes.c_ulonglong), ("ullTotalVirtual", ctypes.c_ulonglong),
                ("ullAvailVirtual", ctypes.c_ulonglong), ("ullAvailExtendedVirtual", ctypes.c_ulonglong)]


def memory():
    """(total, available) physical memory in GB."""
    status = _MemoryStatus()
    status.dwLength = ctypes.sizeof(status)
    ctypes.windll.kernel32.GlobalMemoryStatusEx(ctypes.byref(status))
    return status.ullTotalPhys / GB, status.ullAvailPhys / GB


def cpu_percent(seconds=1.0):
    def times():
        idle, kernel, user = wintypes.FILETIME(), wintypes.FILETIME(), wintypes.FILETIME()
        ctypes.windll.kernel32.GetSystemTimes(ctypes.byref(idle), ctypes.byref(kernel), ctypes.byref(user))
        value = lambda t: (t.dwHighDateTime << 32) | t.dwLowDateTime
        return value(idle), value(kernel) + value(user)   # kernel time includes idle time
    idle0, total0 = times()
    time.sleep(seconds)
    idle1, total1 = times()
    total = total1 - total0
    return 0.0 if total <= 0 else 100.0 * (1.0 - (idle1 - idle0) / total)


# ---------------------------------------------------------- the list and the ports
def port_name(rom):
    """The port folder this project's recompile() makes for the file, or None when only unpacking the archive can tell.
    Raises the project's own error for a file it does not support."""
    if KIND == "snes":
        return front.safe_name(front.read_image(rom)[0])
    if KIND == "x2":
        entry = front.find_entry(rom if rom.is_dir() else ROOT / ".local" / "games" / rom.stem)
        if entry is None:
            return None
        size, start = front.pe_identity(entry)
        title = next((g[1] for g in front.GAMES if g[2] == size and g[3] == start), None)
        return front.safe_title(title or (rom.name if rom.is_dir() else rom.stem))
    pipeline = front.pipeline
    reader = lambda name: import_module(f"{pipeline.__package__}.{name}")
    if KIND == "stv":
        return pipeline.safe_name(reader("catalogue").identify(rom).entry["title"])
    if KIND in ("cps3", "neogeo"):
        if rom.suffix.lower() in (".cue", ".chd"):
            return pipeline.safe_name((re.sub(r"\s*[\(\[].*$", "", rom.stem).strip() or rom.stem) + " (CD)")
        found = reader("sets").identify(rom)
        return pipeline.safe_name(f"{found.title} ({found.name})" if KIND == "cps3" else found.title)
    if KIND in ("cps1", "cps2", "nmk"):
        found = reader(KIND).read_set(rom)
        if not found.supported and not (KIND == "cps2" and found.reason == "bootleg_or_hack"):
            raise ValueError(f"set {found.set_name} is not supported: {getattr(found, 'reason', '')}")
        return pipeline.safe_name(found.title)
    return pipeline.safe_name(reader("romset").read_set(rom).title)      # the one-game projects


def candidates(folder):
    """Every file, but a game's own folder (Type X, Global VR) as one item."""
    for path in sorted(folder.iterdir(), key=lambda p: p.name.lower()):
        if path.is_dir() and not (KIND == "x2" and front.find_entry(path)):
            yield from candidates(path)
        else:
            yield path


def find_roms(folder):
    """([(file, port folder name)], [(file, why it is left out)]). Of two files that would share a port folder, the
    first only: the second would replace the first one's port."""
    good, bad, seen = [], [], {}
    for rom in candidates(folder):
        name = str(rom.relative_to(folder))
        if rom.is_file() and rom.suffix.lower() not in EXTS:
            bad.append((name, f"not a {' / '.join(EXTS)} file"))
            continue
        try:
            slug = port_name(rom) or front.safe_title(rom.stem)
        except (Exception, SystemExit) as error:
            bad.append((name, " ".join((str(error) or type(error).__name__).split())))
            continue
        if slug.lower() in seen:
            bad.append((name, f"same port folder ({slug}) as {seen[slug.lower()]}"))
            continue
        seen[slug.lower()] = name
        good.append((rom, slug))
    return good, bad


def built(slug):
    port = PORTS / slug
    return (port / "Play.bat").is_file() and any((port / "b" / "Release").glob("*Port.exe"))


def prepare():
    """What the recompiles would otherwise all do at the same moment: fetch the pinned sources, build the recompiler."""
    if KIND == "x2":
        if not (ROOT / "build.bat").is_file():               # what build.bat does, for a project without it
            for command in (["cmake", "-S", ".", "-B", "build", "-G", "Ninja"], ["cmake", "--build", "build"]):
                if subprocess.run(command, cwd=ROOT).returncode:
                    raise SystemExit("the recompiler itself did not build; see the messages above")
            os.utime(front.EXE)                              # (cargo keeps the old file when nothing changed)
        front.ensure_built()
    elif hasattr(getattr(front, "pipeline", None), "deps"):
        front.pipeline.deps.require_all()


# --------------------------------------------------------------------- the run
def clock(seconds):
    return f"{int(seconds // 3600)}:{int(seconds % 3600 // 60):02d}:{int(seconds % 60):02d}"


def main():
    parser = argparse.ArgumentParser(description=__doc__.split("\n\n")[0])
    parser.add_argument("--roms", type=Path, default=ROOT / ".local" / "roms",
                        help="the folder of games (default .local/roms)")
    parser.add_argument("--workers", type=int, help="ports at once (default: from the CPU count and RAM)")
    parser.add_argument("--jobs", type=int, help="compile jobs per port (default: logical CPUs / workers, at most 16)")
    parser.add_argument("--min-free", type=float, default=MIN_FREE_GB,
                        help=f"GB of free memory before a further port starts (default {MIN_FREE_GB:.0f})")
    parser.add_argument("--force", action="store_true", help="make ports that are already built again")
    parser.add_argument("--dry-run", action="store_true", help="show the plan and stop")
    parser.add_argument("extra", nargs=argparse.REMAINDER,
                        help="after --: options for every recompile ")
    args = parser.parse_args()
    sys.stdout.reconfigure(errors='replace')
    extra = args.extra[1:] if args.extra[:1] == ["--"] else args.extra
    if any(n is not None and n < 1 for n in (args.workers, args.jobs)):
        parser.error("--workers and --jobs must be at least 1")

    folder = args.roms.resolve()
    if not folder.is_dir():
        print(f"ERROR: folder not found: {folder}")
        return 1
    good, bad = find_roms(folder)
    if bad:
        print("Left out:\n" + "\n".join(f"  {name}: {why}" for name, why in bad))
    if not good:
        print(f"ERROR: no game to build in {folder}")
        return 1

    skipped = [slug for _, slug in good if not args.force and built(slug)]
    queue = [(rom, slug) for rom, slug in good if slug not in skipped]
    logical = os.cpu_count() or 2
    total_gb, free_gb = memory()
    workers = args.workers or 1 if KIND == "x2" else args.workers or max(1, min(logical // 8, int(total_gb // MIN_FREE_GB), 8))
    workers = max(1, min(workers, len(queue)))
    jobs = args.jobs or max(2, min(logical // workers, 16))

    print(f"Folder:   {folder} ({len(good)} games)")
    print(f"Machine:  {logical} logical CPUs, {total_gb:.1f} GB RAM ({free_gb:.1f} GB free now)")
    if skipped:
        print(f"Skipped:  {len(skipped)} already built: {', '.join(skipped)}")
    if not queue:
        print("Nothing to build.")
        return 0
    print(f"To build: {len(queue)}: {', '.join(slug for _, slug in queue)}")
    print(f"Plan:     up to {workers} at once, {jobs} compile jobs each; a further one starts while "
          f"{args.min_free:g} GB is free and the CPU is under {MAX_CPU:.0f}%")
    print(f"Logs:     {LOGS}", flush=True)
    if args.dry_run:
        return 0

    prepare()                                     # once, before the ports run side by side
    LOGS.mkdir(parents=True, exist_ok=True)
    env = dict(os.environ, CMAKE_BUILD_PARALLEL_LEVEL=str(jobs), PYTHONUNBUFFERED="1", PYTHONIOENCODING="utf-8:replace")
    env[f"{KIND.upper()}_BUILD_JOBS"] = str(jobs)
    running, results = {}, []
    began_all = time.time()
    last_start = last_wait = 0.0

    def note(text):
        print(f"[{clock(time.time() - began_all)}] {text}", flush=True)

    try:
        while queue or running:
            for slug, (process, began, log, rom) in list(running.items()):
                if process.poll() is None:
                    continue
                log.close()
                del running[slug]
                ok = process.returncode == 0 and (built(slug) or built(port_name(rom) or slug))
                results.append((slug, "ok" if ok else "FAILED", time.time() - began))
                note(f"{'done  ' if ok else 'FAILED'} {slug} in {clock(time.time() - began)}  "
                     f"({len(results)}/{len(results) + len(running) + len(queue)})")
            if queue and len(running) < workers and (not running or time.time() - last_start >= STAGGER):
                free_gb, load = memory()[1], cpu_percent()
                if not running or (free_gb >= args.min_free and load < MAX_CPU):
                    rom, slug = queue[0]
                    log = open(LOGS / f"{slug}.log", "w", encoding="utf-8", errors="replace")
                    process = subprocess.Popen([sys.executable, str(FRONT_END), "recompile", str(rom), *extra],
                                               cwd=ROOT, env=env, stdin=subprocess.DEVNULL, stdout=log,
                                               stderr=subprocess.STDOUT,
                                               creationflags=subprocess.BELOW_NORMAL_PRIORITY_CLASS)
                    running[slug] = (process, time.time(), log, rom)
                    queue.pop(0)
                    last_start = time.time()
                    note(f"start  {slug}  ({len(running)} running, {free_gb:.1f} GB free, CPU {load:.0f}%)")
                    continue
                if time.time() - last_wait >= 60:
                    last_wait = time.time()
                    why = f"{free_gb:.1f} GB free" if free_gb < args.min_free else f"CPU {load:.0f}%"
                    note(f"waiting ({why}) to start {queue[0][1]}; running: {', '.join(running)}")
            time.sleep(1)
    except KeyboardInterrupt:
        print("\nStopping: the running recompiles are ended; finished ports are kept.")
        for slug, (process, began, log, _) in running.items():
            if process.poll() is None:
                subprocess.run(["taskkill", "/T", "/F", "/PID", str(process.pid)], capture_output=True)
            log.close()
            results.append((slug, "stopped", time.time() - began))
        results += [(slug, "not started", 0.0) for _, slug in queue]

    lines = [f"{slug:<42} {outcome:<12} {clock(seconds)}" for slug, outcome, seconds in results]
    lines += [f"{slug:<42} skipped (already built)" for slug in skipped]
    lines += [f"{name}: left out ({why})" for name, why in bad]
    (LOGS / "summary.txt").write_text("\n".join(lines) + "\n", encoding="utf-8")
    print(f"\nFinished in {clock(time.time() - began_all)}\n" + "\n".join(lines))
    failed = [slug for slug, outcome, _ in results if outcome != "ok"]
    if failed:
        print(f"\n{len(failed)} not built: see {LOGS}\\<port>.log")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.exit(main())
