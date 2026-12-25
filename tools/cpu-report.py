r"""Where an app's processor time went, from its megler.log: a table per app.

    python tools/cpu-report.py LOG|FOLDER|ZIP... [--json] [--methods N]

Each argument is a megler.log (megler.prev.log too), a folder walked for them (a Save All Logs ZIP unpacked: one
folder per app's package), or the ZIP itself. The app is the log's "run: <package>" line (or its folder's name).

From the processor's profile's lines (core/src/run/mg_cpu.c, docs/PERFORMANCE.md):
  "cpu: the whole run, ..." where the run ended, else the 20 s windows ("cpu: 20.0 s, ...") put together, each
  weighed by the processor time it covers: the shares of the process's time -- bytecode interpreted and compiled,
  the runtime's own work, the collector, the JIT, native code by whose library, Megler's own code, the shell's
  drawing, graphics, Windows (user and kernel), code in no module, time no sample caught, the other threads;
  "cpu: startup: ..." the time to the first frame, its steps and its split;
  "cpu: bytecode, ..." the methods most sampled interpreted (with why the JIT leaves them) and compiled, summed
  over the windows; "cpu: code the threads were stopped in" the native modules.

A log of a build before the profile has none of those: then what the older lines say -- the collector's pauses
("gc:"), the JIT's last count ("java: the JIT:"), the main thread's busiest methods ("hot:"), the frame meter's
bytecode and natives per frame ("java: frames"), and trace-cpu's cores ("cpu: ... the process had").
"""
import argparse
import collections
import io
import json
import os
import re
import sys
import zipfile

PARTS = [
    ("bytecode", "bytecode"), ("runtime", "runtime"), ("collector", "collector"), ("jit", "JIT"), ("native", "libraries"),
    ("megler", "Megler"), ("drawing", "drawing"), ("graphics", "graphics"), ("windows", "Windows"), ("no_module", "no module"),
    ("unseen", "not seen"), ("not_sampled", "not sampled"), ("other_threads", "other threads"), ("profile", "profile"),
]
SUBPARTS = [
    (r"bytecode [\d.]+% \(interpreted ([\d.]+), compiled ([\d.]+)\)", ("interpreted", "compiled")),
    (r"runtime [\d.]+% \(general calls ([\d.]+), classes ([\d.]+), DEX ([\d.]+), allocating ([\d.]+), JNI ([\d.]+)\)",
     ("calls", "classes", "dex", "allocating", "jni")),
    (r"libraries [\d.]+% \(app ([\d.]+), platform ([\d.]+), services ([\d.]+)\)", ("app_libs", "platform_libs", "service_libs")),
    (r"Windows [\d.]+% \(user ([\d.]+), kernel ([\d.]+)\)", ("windows_user", "windows_kernel")),
]
WINDOW = re.compile(r"cpu: (the whole run, )?([\d.]+) s, the process ([\d.]+) of (\d+) cores \((\d+)%\): (.*)")
METHODS = re.compile(r"cpu: bytecode, (\d+) samples: interpreted (\d+)% \((\d+) with the method's code there\), compiled (\d+)%; the JIT (\d+) "
                     r"methods compiled, (\d+) refused, compiling ([\d.]+) ms \(the longest ([\d.]+)\); instructions watched (\d+)% of the time "
                     r"\(nothing compiled runs then\); interpreted most: (.*)")
WHY = re.compile(r"cpu: interpreted ([\d.]+)% (\S+?)(?: \(native\))?, (\d+)% of it with its code there: (.*)")
COMPILED = re.compile(r"cpu: compiled most: (.*)")
MODULES = re.compile(r"cpu: code the threads were stopped in, (\d+) samples: (.*)")
STARTUP = re.compile(r"cpu: startup: the first frame ([\d.]+) s after the session began, the steps at \(s\) (.*?); the main thread busy ([\d.]+) s "
                     r"from AppRunner.run; timed on the runtime's threads: class loading ([\d.]+) s, DEX files ([\d.]+) s, the collector ([\d.]+) s, "
                     r"the JIT ([\d.]+) s; (\d+) classes linked, (\d+) initialised, (\d+) methods compiled")
STARTUP_TIME = re.compile(r"cpu: startup's time, the process ([\d.]+) s of processor time to the first frame: (.*)")


def split_parts(text):
    """The shares a line's split says, by key: the top-level parts and their parts."""
    out = {}
    for key, name in PARTS:
        m = re.search(r"(?:^|, |: )" + re.escape(name) + r" ([\d.]+)%", text)
        if m:
            out[key] = float(m.group(1))
    for pattern, keys in SUBPARTS:
        m = re.search(pattern, text)
        if m:
            out.update({k: float(v) for k, v in zip(keys, m.groups())})
    return out


def method_items(text):
    """"6.1% a/b/C.m (why), 2.0% ..." as [(share, name, why)]."""
    items, depth, cur = [], 0, ""
    for ch in text:
        if ch == "(":
            depth += 1
        elif ch == ")":
            depth -= 1
        if ch == "," and depth == 0:
            items.append(cur.strip())
            cur = ""
        else:
            cur += ch
    if cur.strip():
        items.append(cur.strip())
    out = []
    for it in items:
        m = re.match(r"([\d.]+)% (\S+)(?: \((.*)\))?$", it)
        if m:
            out.append((float(m.group(1)), m.group(2), m.group(3) or ""))
    return out


class App:
    def __init__(self, name):
        self.name = name
        self.logs = []
        self.whole = None            # (seconds, cores used, machine cores, shares)
        self.windows = []            # [(seconds, cores used, shares)]
        self.startup = None
        self.interp = collections.Counter()
        self.compiled = collections.Counter()
        self.why = {}
        self.bytecode_samples = 0
        self.interp_coded_samples = 0.0
        self.watched_samples = 0.0
        self.last_bytecode = 0
        self.jit = None
        self.modules = collections.Counter()
        self.module_samples = 0
        # older lines
        self.gc_pause_ms = 0.0
        self.gc_longest_ms = 0.0
        self.gc_count = 0
        self.jit_line = None
        self.hot = collections.Counter()
        self.hot_samples = 0
        self.frames = []
        self.trace_cpu = []

    def add_line(self, line):
        # (A phone's log puts the time and the level before the core's text; a test program's output has it alone.)
        if not line.startswith(" "):
            line = " " + line
        i = line.find(" cpu: ")
        if i >= 0:
            self.cpu_line(line[i + 1:])
            return
        if " gc: " in line:
            m = re.search(r"gc: alongside the app: stopped ([\d.]+) ms and ([\d.]+) ms", line)
            if m:
                self.gc_pause_ms += float(m.group(1)) + float(m.group(2))
                self.gc_longest_ms = max(self.gc_longest_ms, float(m.group(1)), float(m.group(2)))
                self.gc_count += 1
            m = re.search(r"gc: [A-Za-z. ]+: ([\d.]+) ms \(stop", line)
            if m:
                self.gc_pause_ms += float(m.group(1))
                self.gc_longest_ms = max(self.gc_longest_ms, float(m.group(1)))
                self.gc_count += 1
        elif " java: the JIT: " in line:
            self.jit_line = line[line.find("java: the JIT: "):]
        elif " hot: the main thread, " in line:
            m = re.search(r"hot: the main thread, (\d+) samples in 10 s: outside Java (\d+)%, the collector (\d+)%(.*)", line)
            if m:
                n = int(m.group(1))
                self.hot_samples += n
                for share, name in re.findall(r", (\d+)% ([^\s,]+)", m.group(4)):
                    self.hot[name] += int(share) * n / 100.0
        elif " java: frames " in line and " java: frames in all" not in line:
            m = re.search(r"java: frames ([\d.]+) s: (\d+) drawn.*?bytecode ([\d.]+).*?in other native methods ([\d.]+)", line)
            if m:
                self.frames.append(tuple(float(x) for x in m.groups()))

    def cpu_line(self, text):
        m = WINDOW.match(text)
        if m:
            seconds, used, cores = float(m.group(2)), float(m.group(3)), int(m.group(4))
            shares = split_parts(m.group(6))
            if m.group(1):
                self.whole = (seconds, used, cores, shares)
            else:
                self.windows.append((seconds, used, shares))
            return
        m = METHODS.match(text)
        if m:
            n = int(m.group(1))
            self.bytecode_samples += n
            self.last_bytecode = n
            self.interp_coded_samples += int(m.group(3)) * n / 100.0
            self.jit = dict(methods=int(m.group(5)), refused=int(m.group(6)), compile_ms=float(m.group(7)), longest_ms=float(m.group(8)))
            self.watched_samples += int(m.group(9)) * n / 100.0
            for share, name, _ in method_items(m.group(10)):
                self.interp[name] += share * n / 100.0
            return
        m = WHY.match(text)
        if m:
            self.why[m.group(2)] = "%s%% of it with its code there; %s" % (m.group(3), m.group(4))
            return
        m = COMPILED.match(text)
        if m:
            for share, name, _ in method_items(m.group(1)):
                self.compiled[name] += share * self.last_bytecode / 100.0
            return
        m = MODULES.match(text)
        if m:
            n = int(m.group(1))
            self.module_samples += n
            for name, share in re.findall(r"(?:^|, )(\S+) (\d+)%", m.group(2)):
                self.modules[name] += int(share) * n / 100.0
            return
        m = STARTUP.match(text)
        if m:
            g = m.groups()
            self.startup = dict(first_frame_s=float(g[0]), steps=g[1], main_busy_s=float(g[2]), process_s=0.0, shares={},
                                class_loading_s=float(g[3]), dex_s=float(g[4]), collector_s=float(g[5]), jit_s=float(g[6]),
                                classes_linked=int(g[7]), classes_initialised=int(g[8]), methods_compiled=int(g[9]))
            return
        m = STARTUP_TIME.match(text)
        if m and self.startup:
            self.startup["process_s"] = float(m.group(1))
            self.startup["shares"] = split_parts(m.group(2))
            return
        m = re.match(r"cpu: ([\d.]+) s: the process had ([\d.]+) of the phone's (\d+) cores", text)
        if m:
            self.trace_cpu.append((float(m.group(1)), float(m.group(2))))

    def shares(self):
        """The run's shares: its whole-run line, else its windows weighed by the processor time each covers."""
        if self.whole:
            return self.whole[0], self.whole[1], self.whole[3]
        total = sum(s * u for s, u, _ in self.windows)
        if not total:
            return 0.0, 0.0, {}
        out = collections.Counter()
        for s, u, sh in self.windows:
            for k, v in sh.items():
                out[k] += v * s * u / total
        seconds = sum(s for s, _, _ in self.windows)
        return seconds, total / seconds if seconds else 0.0, dict(out)


RUN = re.compile(r"(?:^| )run: (\S+) \(.*\) with the \S+ driver")


def app_of(text, fallback):
    m = RUN.search(text)
    if m:
        return m.group(1)
    m = re.search(r"session: starting \S+ \((\S+)\)", text)
    return m.group(1) if m else fallback


# ("megler.log", "megler.prev2.log", and a user's "<app> <date> megler.log"; not megler-probe.log)
LOGNAME = re.compile(r"megler(\.prev\d*)?\.log$")


def read_logs(paths):
    """(name, text) of every megler*.log the arguments give."""
    for path in paths:
        if os.path.isdir(path):
            for root, _, files in os.walk(path):
                for f in sorted(files):
                    if LOGNAME.search(f):
                        p = os.path.join(root, f)
                        with open(p, encoding="utf-8", errors="replace") as fh:
                            yield p, fh.read()
        elif zipfile.is_zipfile(path):
            with zipfile.ZipFile(path) as z:
                for info in z.infolist():
                    base = os.path.basename(info.filename)
                    if LOGNAME.search(base):
                        yield path + "!" + info.filename, z.read(info).decode("utf-8", "replace")
        else:
            with open(path, encoding="utf-8", errors="replace") as fh:
                yield path, fh.read()


def collect(paths):
    apps = collections.OrderedDict()
    for where, text in read_logs(paths):
        folder = os.path.basename(os.path.dirname(where.split("!")[-1] if "!" in where else where))
        name = app_of(text, folder.replace("MeglerApp.", "").rsplit(".", 1)[0] if folder.startswith("MeglerApp.") else os.path.basename(where))
        app = apps.setdefault(name, App(name))
        app.logs.append(where)
        for line in text.splitlines():
            # (A test suite's output holds several runs: each "run: <package> (" line begins the next one's.)
            m = RUN.search(line)
            if m and m.group(1) != app.name:
                app = apps.setdefault(m.group(1), App(m.group(1)))
                if where not in app.logs:
                    app.logs.append(where)
            app.add_line(line)
    return apps


def table(rows, heads):
    widths = [max(len(str(r[i])) for r in rows + [heads]) for i in range(len(heads))]
    lines = ["  ".join(str(h).ljust(w) for h, w in zip(heads, widths))]
    lines += ["  ".join(str(c).rjust(w) if i else str(c).ljust(w) for i, (c, w) in enumerate(zip(r, widths))) for r in rows]
    return "\n".join(lines)


def pct(d, k):
    v = d.get(k)
    return "-" if v is None else "%.1f" % v


def report(apps, top):
    out = []
    cols = ["interpreted", "compiled", "calls", "classes", "dex", "allocating", "jni", "collector", "jit", "app_libs", "platform_libs",
            "service_libs", "megler", "drawing", "graphics", "windows_user", "windows_kernel", "no_module", "not_sampled", "other_threads"]
    heads = ["app", "s", "cores", "interp", "compiled", "calls", "classes", "DEX", "alloc", "JNI", "GC", "JIT", "app libs", "platform",
             "services", "Megler", "drawing", "graphics", "Win user", "kernel", "no module", "not sampled", "other thr"]
    rows = []
    for app in apps.values():
        seconds, used, sh = app.shares()
        if sh:
            rows.append([app.name, "%.0f" % seconds, "%.2f" % used] + [pct(sh, k) for k in cols])
    if rows:
        out.append("Where the process's processor time went, % of it (the whole run, or its windows weighed):")
        out.append(table(rows, heads))
    rows = []
    for app in apps.values():
        s = app.startup
        if s:
            rows.append([app.name, "%.2f" % s["first_frame_s"], "%.2f" % s["main_busy_s"], "%.2f" % s["process_s"], pct(s["shares"], "interpreted"),
                         pct(s["shares"], "compiled"), "%.2f" % s["class_loading_s"], "%.2f" % s["dex_s"], "%.2f" % s["collector_s"], "%.2f" % s["jit_s"],
                         s["classes_linked"], s["methods_compiled"]])
    if rows:
        out.append("\nStartup, to the first frame (s; interp and compiled as % of the process's time to it):")
        out.append(table(rows, ["app", "first frame", "main busy", "process", "interp", "compiled", "classes", "DEX", "GC", "JIT", "linked", "compiled"]))
        for app in apps.values():
            if app.startup:
                out.append("  %s: %s" % (app.name, app.startup["steps"]))
    for app in apps.values():
        if app.interp or app.compiled or app.modules:
            out.append("\n%s:" % app.name)
            if app.jit:
                out.append("  the JIT: %(methods)d methods compiled, %(refused)d refused, %(compile_ms).0f ms compiling (the longest %(longest_ms).1f)" % app.jit)
            if app.interp:
                out.append("  bytecode interpreted most (%% of %d bytecode samples; %.0f%% of them interpreted with the method's code there; "
                           "instructions watched, nothing compiled running, %.0f%% of the time):" % (
                    app.bytecode_samples, 100.0 * app.interp_coded_samples / app.bytecode_samples if app.bytecode_samples else 0,
                    100.0 * app.watched_samples / app.bytecode_samples if app.bytecode_samples else 0))
                for name, n in app.interp.most_common(top):
                    out.append("    %5.1f%%  %s%s" % (100.0 * n / app.bytecode_samples, name, "  -- " + app.why[name] if name in app.why else ""))
            if app.compiled:
                out.append("  compiled most:")
                for name, n in app.compiled.most_common(max(3, top // 2)):
                    out.append("    %5.1f%%  %s" % (100.0 * n / app.bytecode_samples, name))
            if app.modules:
                out.append("  native code, the threads stopped in (%% of %d samples): %s" % (app.module_samples, ", ".join(
                    "%s %.0f%%" % (n, 100.0 * c / app.module_samples) for n, c in app.modules.most_common(8))))
    old = [a for a in apps.values() if not a.windows and not a.whole and (a.gc_count or a.jit_line or a.hot or a.frames or a.trace_cpu)]
    for app in old:
        out.append("\n%s (no processor profile in this log; what the older lines say):" % app.name)
        if app.trace_cpu:
            secs = sum(s for s, _ in app.trace_cpu)
            out.append("  trace-cpu: the process had %.2f cores on average" % (sum(s * c for s, c in app.trace_cpu) / secs if secs else 0))
        if app.gc_count:
            out.append("  the collector: %d collections, the app stopped %.0f ms in all, the longest stop %.0f ms" % (
                app.gc_count, app.gc_pause_ms, app.gc_longest_ms))
        if app.jit_line:
            out.append("  " + app.jit_line)
        if app.frames:
            secs = sum(f[0] for f in app.frames)
            drawn = sum(f[1] for f in app.frames)
            out.append("  the frame meter: %.0f s, %d frames drawn, bytecode %.1f ms and other natives %.1f ms a frame on average" % (
                secs, drawn, sum(f[2] * f[1] for f in app.frames) / drawn if drawn else 0, sum(f[3] * f[1] for f in app.frames) / drawn if drawn else 0))
        if app.hot:
            out.append("  the main thread's busiest (%% of %d samples): %s" % (app.hot_samples, ", ".join(
                "%s %.0f%%" % (n, 100.0 * c / app.hot_samples) for n, c in app.hot.most_common(top))))
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("paths", nargs="+")
    ap.add_argument("--json", action="store_true", help="the numbers as JSON")
    ap.add_argument("--methods", type=int, default=12, help="methods said for each app")
    args = ap.parse_args()
    apps = collect(args.paths)
    if args.json:
        out = {}
        for app in apps.values():
            seconds, used, sh = app.shares()
            out[app.name] = dict(logs=app.logs, seconds=seconds, cores=used, shares=sh, startup=app.startup, jit=app.jit,
                                 interpreted=app.interp.most_common(args.methods), compiled=app.compiled.most_common(args.methods),
                                 why={k: app.why[k] for k, _ in app.interp.most_common(args.methods) if k in app.why},
                                 modules=app.modules.most_common(12), gc_pause_ms=app.gc_pause_ms, gc_longest_ms=app.gc_longest_ms,
                                 gc_count=app.gc_count)
        json.dump(out, sys.stdout, indent=1)
        print()
    else:
        text = report(apps, args.methods)
        sys.stdout.write((text or "no processor profile and no older lines found") + "\n")


if __name__ == "__main__":
    if hasattr(sys.stdout, "reconfigure"):
        sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    main()
