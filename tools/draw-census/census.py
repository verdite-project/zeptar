#!/usr/bin/env python3
"""Names and sums the draw census (port/platform/draw_census.c; README.md here).

    census.py PROGRAM CENSUS.txt [CENSUS.txt ...] [--md OUT.md]

PROGRAM is the comparison build's zeptar(.exe) that wrote the census files (its symbols name the
addresses: the program is linked without ASLR). Each CENSUS file is one schedule's run; its name
(s_main.txt) names the schedule. Prints, and with --md writes, tables of primitives per draw site
and class, per schedule, and the VRAM transfers per calling function.
"""
import bisect
import collections
import os
import re
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(os.path.dirname(HERE))
DECOMP_SRC = os.path.join(ROOT, "decomp", "src")

OPS = {
    0x02: "fill", 0x20: "F3", 0x22: "F3 semi", 0x24: "FT3", 0x25: "FT3 raw", 0x26: "FT3 semi", 0x27: "FT3 semi raw",
    0x28: "F4", 0x2a: "F4 semi", 0x2c: "FT4", 0x2d: "FT4 raw", 0x2e: "FT4 semi", 0x2f: "FT4 semi raw",
    0x30: "G3", 0x32: "G3 semi", 0x34: "GT3", 0x36: "GT3 semi", 0x38: "G4", 0x3a: "G4 semi", 0x3c: "GT4",
    0x3e: "GT4 semi", 0x60: "TILE", 0x62: "TILE semi", 0x64: "SPRT", 0x65: "SPRT raw", 0x66: "SPRT semi",
    0x67: "SPRT semi raw", 0x74: "SPRT8", 0x7c: "SPRT16", 0xe1: "DR_TPAGE/DR_MODE", 0xe2: "DR_TWIN",
}
VRAM_KINDS = ["LoadImage", "StoreImage", "MoveImage", "ClearImage", "LoadImage2", "StoreImage2", "ClearImage2"]

# A draw path's context: the first of these met walking out from the allocating function.
CONTEXTS = [
    ("player_draw_equipment_model", "model", "hands (first-person weapon/shield)"),
    ("world_draw_creatures", "model", "creatures and their shadows"),
    ("world_draw_objects", "model", "area objects"),
    ("world_draw_ground_items", "model", "ground items"),
    ("world_draw_effects_placements", "effect", "effects and placements"),
    ("world_draw", "world", "map blocks"),
]

# The classes the native renderer (port/render, --renderer native) draws itself: a site of any other class
# still needs the oracle, and the "not native yet" table counts it (the M2 phases shrink it; port/gpu goes
# when it is empty on every schedule: docs/M2_RENDERER_PLAN.md section 4, "Census gate").
NATIVE = {"world", "model", "effect", "2D", "static", "VRAM trick", "front end"}  # M2c, M2d, M2e (effects, 2D, the loading screen's darken), M2f (the front end)

# functions whose file the definition scan cannot place (defined through a macro or a local header)
NAME_CLASS = {"quad_add_at_depth": "2D"}


def find_nm(program):
    for name in ("llvm-nm", "nm"):
        p = shutil.which(name)
        if p:
            return p
    # the toolchain beside the compiler the build used
    cache = os.path.join(os.path.dirname(program), "CMakeCache.txt")
    if os.path.exists(cache):
        for line in open(cache, encoding="utf-8", errors="replace"):
            if line.startswith("CMAKE_C_COMPILER:"):
                d = os.path.dirname(line.split("=", 1)[1].strip())
                for n in ("llvm-nm.exe", "llvm-nm"):
                    if os.path.exists(os.path.join(d, n)):
                        return os.path.join(d, n)
    sys.exit("no llvm-nm or nm found")


def load_symbols(program):
    out = subprocess.run([find_nm(program), "-S", "-n", "--defined-only", program], capture_output=True,
                         text=True, check=True).stdout
    funcs, data = {}, []
    for line in out.splitlines():
        parts = line.split()
        if len(parts) == 4:
            addr, size, kind, name = int(parts[0], 16), int(parts[1], 16), parts[2], parts[3]
        elif len(parts) == 3:
            addr, size, kind, name = int(parts[0], 16), 0, parts[1], parts[2]
        else:
            continue
        if kind in "tT":
            funcs[addr] = name
        elif kind in "dDbBrRsS":
            data.append((addr, size, name))
    data.sort()
    return funcs, data


def function_files():
    """Function name -> decomp source file (relative to src/), from the definitions."""
    pat = re.compile(r"^[A-Za-z_][\w \*]*?\b(\w+)\s*\([^;{]*\)\s*\{?\s*$")
    files = {}
    for dirpath, _, names in os.walk(DECOMP_SRC):
        for n in names:
            if not n.endswith(".c"):
                continue
            path = os.path.join(dirpath, n)
            rel = os.path.relpath(path, DECOMP_SRC).replace(os.sep, "/")
            for line in open(path, encoding="utf-8", errors="replace"):
                m = pat.match(line)
                if m and m.group(1) not in ("if", "for", "while", "switch"):
                    files.setdefault(m.group(1), rel)
    return files


def strip_prefix(name):
    """fdat_012_map_init -> (map_init, FDAT 012); prg_title_main -> (main, TITLE)."""
    m = re.match(r"fdat_(\d{3})_(.*)", name)
    if m:
        return m.group(2), "FDAT " + m.group(1)
    m = re.match(r"prg_(str|title|optxt|end|vs)_(.*)", name)
    if m:
        return m.group(2), m.group(1).upper() + ".EXE"
    return name, "ST.EXE"


def classify(chain_names, files):
    """(class, context, site) for a chain of function names, innermost first."""
    if not chain_names:
        return "unattributed", "-", "-"
    site = chain_names[0]
    for name, cls, what in CONTEXTS:
        if name in chain_names:
            return cls, what, site
    base, image = strip_prefix(site)
    if base in NAME_CLASS:
        return NAME_CLASS[base], "fade/quad", site
    if image != "ST.EXE" and image.endswith(".EXE"):
        return "front end", image, site
    f = files.get(base, "")
    if f.startswith(("game/ui/", "game/menu/", "game/save/")) or f in ("game/gfx/fade.c", "game/gfx/quad.c"):
        return "2D", f, site
    if f in ("game/gfx/texanim.c", "game/gfx/tim.c", "game/gfx/vram.c"):
        return "VRAM trick", f, site
    if f.startswith("game/world/"):
        return "world", f, site
    if f.startswith("game/model/"):
        return "model", f, site
    if f.startswith("frontend/"):
        return "front end", f, site
    return "other", f or image, site


def data_name(data, addr):
    i = bisect.bisect_right(data, (addr, 1 << 62, "")) - 1
    if i >= 0:
        a, size, name = data[i]
        if addr < a + max(size, 1) or (size == 0 and addr - a < 0x10000):
            return "%s+0x%x" % (name, addr - a)
    return None


def main():
    args = sys.argv[1:]
    md = None
    if "--md" in args:
        i = args.index("--md")
        md = args[i + 1]
        del args[i:i + 2]
    if len(args) < 2:
        sys.exit(__doc__)
    program, census_files = args[0], args[1:]
    funcs, data = load_symbols(program)
    files = function_files()

    def fname(a):
        return funcs.get(a, "0x%x" % a)

    per_sched = collections.OrderedDict()
    sites = collections.defaultdict(lambda: {"count": 0, "max": 0, "ops": collections.Counter(), "scheds": set(),
                                             "class": "", "context": ""})
    vram = collections.defaultdict(lambda: {"calls": 0, "pixels": 0, "scheds": set()})
    for path in census_files:
        sched = os.path.splitext(os.path.basename(path))[0]
        totals = collections.Counter()
        walks = 0
        for line in open(path):
            p = line.split()
            if p[0] == "walks":
                walks = int(p[1])
            elif p[0] == "prim":
                how, chain, addr, op, count, mx = p[1], p[2], int(p[3], 16), int(p[4], 16), int(p[5]), int(p[6])
                names = [] if chain == "0" else [fname(int(a, 16)) for a in chain.split(",")]
                if how == "S":
                    dn = data_name(data, addr)
                    if dn:
                        sym = dn.split("+")[0]
                        base, image = strip_prefix(sym)
                        cls = "front end" if image.endswith(".EXE") and image != "ST.EXE" else "static"
                        key = ("S", sym, "")
                        cls_ctx = (cls, image)
                    else:
                        key = ("S", "main RAM / stack", "")
                        cls_ctx = ("static", "-")
                    cls, ctx = cls_ctx
                    site = key[1]
                else:
                    cls, ctx, site = classify(names, files)
                    if how == "D" and not names:
                        dn = data_name(data, addr)
                        site = "DrawPrim of " + (dn.split("+")[0] if dn else "a stack/RAM primitive")
                        base, image = strip_prefix(site.split()[-1])
                        # only the front-end programs call DrawPrim with no ST.EXE function on the stack
                        cls, ctx = ("front end", image if image != "ST.EXE" else "front-end program")
                    key = (how, site, ctx)
                s = sites[key]
                s["count"] += count
                s["max"] = max(s["max"], mx)
                s["ops"][op] += count
                s["scheds"].add(sched)
                s["class"], s["context"] = cls, ctx
                totals[cls] += count
            elif p[0] == "vram":
                kind, chain, calls, pixels = int(p[1]), p[2], int(p[3]), int(p[4])
                names = [] if chain == "0" else [fname(int(a, 16)) for a in chain.split(",")]
                site = names[0] if names else "(no game function: front end)"
                v = vram[(VRAM_KINDS[kind], site)]
                v["calls"] += calls
                v["pixels"] += pixels
                v["scheds"].add(sched)
        per_sched[sched] = (walks, totals)

    out = []
    classes = ["world", "model", "effect", "2D", "VRAM trick", "front end", "static", "other", "unattributed"]
    out.append("### Primitives per schedule and class\n")
    out.append("| schedule | OT walks | " + " | ".join(classes) + " | total | per walk |")
    out.append("|---|---:|" + "---:|" * (len(classes) + 2))
    grand = collections.Counter()
    gw = 0
    for sched, (walks, totals) in per_sched.items():
        t = sum(totals.values())
        grand.update(totals)
        gw += walks
        out.append("| %s | %d | %s | %d | %s |" % (sched, walks, " | ".join(str(totals[c]) for c in classes), t,
                                                  "%.0f" % (t / walks) if walks else "-"))
    t = sum(grand.values())
    out.append("| **all** | %d | %s | %d | %s |" % (gw, " | ".join(str(grand[c]) for c in classes), t,
                                                    "%.0f" % (t / gw) if gw else "-"))
    out.append("\n### Not native yet (primitives of the classes --renderer native does not draw; native: %s)\n"
               % ", ".join(sorted(NATIVE)))
    rest = [c for c in classes if c not in NATIVE]
    out.append("| schedule | native | not native | " + " | ".join(rest) + " |")
    out.append("|---|---:|---:|" + "---:|" * len(rest))
    for sched, (walks, totals) in per_sched.items():
        out.append("| %s | %d | %d | %s |" % (sched, sum(totals[c] for c in NATIVE), sum(totals[c] for c in rest),
                                              " | ".join(str(totals[c]) for c in rest)))
    out.append("| **all** | %d | %d | %s |" % (sum(grand[c] for c in NATIVE), sum(grand[c] for c in rest),
                                                " | ".join(str(grand[c]) for c in rest)))
    out.append("\n### Draw sites (all schedules)\n")
    out.append("| class | context | how | site | native | primitives | most in one walk | kinds | schedules |")
    out.append("|---|---|---|---|---|---:|---:|---|---:|")
    for key, s in sorted(sites.items(), key=lambda kv: (classes.index(kv[1]["class"]) if kv[1]["class"] in classes
                                                      else 99, -kv[1]["count"])):
        how, site, ctx = key
        kinds = ", ".join("%s %d" % (OPS.get(o, "%02x" % o), c) for o, c in s["ops"].most_common())
        out.append("| %s | %s | %s | `%s` | %s | %d | %d | %s | %d |" % (
            s["class"], s["context"] or "-", how, site, "yes" if s["class"] in NATIVE else "no", s["count"], s["max"],
            kinds, len(s["scheds"])))
    out.append("\n### VRAM transfers (all schedules)\n")
    out.append("| call | game function | calls | pixels | schedules |")
    out.append("|---|---|---:|---:|---:|")
    for (kind, site), v in sorted(vram.items(), key=lambda kv: (kv[0][0], -kv[1]["calls"])):
        out.append("| %s | `%s` | %d | %d | %d |" % (kind, site, v["calls"], v["pixels"], len(v["scheds"])))
    text = "\n".join(out) + "\n"
    print(text)
    if md:
        with open(md, "w", newline="\n") as f:
            f.write(text)


if __name__ == "__main__":
    main()
