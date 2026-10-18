#!/usr/bin/env python3
"""Collect the results of sw/host/core_bench.sh into one CSV and markdown
tables (see doc/FP32_VS_TVM.md).

    python3 sw/host/core_bench_collect.py doc/figures/data/core_bench/* \
        [--csv results.csv] [--md tables.md] [--clock cv32e40p_fpu=20 ...]

Each directory holds one core's run: <export>_<format>.log (UART, as written
by uart_log.py) and sizes.csv. The BENCH line of each log gives cycles,
instructions and the margin; sizes.csv the section sizes (its last row per
program counts, as core_bench.sh appends). The host accuracy is read from the
examples' gen/host_accuracy.txt, as printed by the export scripts.

A program with no BENCH line is reported as FAIL, with the reason from its
logs where there is one.
"""
import argparse
import csv
import glob
import os
import re
import sys

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
EXAMPLES = os.path.join(ROOT, "sw", "SoC", "examples")

CORES = ["cv32e40p_fpu", "cv32e40p_int", "ibex", "mbv32", "mbv32_fpu"]
FORMATS = {
    "onnx": ["fp32"],
    "tvm": ["bw8a8", "bw8a8-int", "bw4a8", "bw4a8-int"],
}
CLOCK_MHZ = {c: 20.0 for c in CORES}

BENCH_RE = re.compile(r"BENCH (.*)$")
SIZE_KEYS = ["text", "rodata", "data", "bss", "ddr", "bram_end", "model_code", "model_data"]


def host_accuracy():
    """{(export, format): (margin, score error %)} from gen/host_accuracy.txt"""
    acc = {}
    for exp in FORMATS:
        path = os.path.join(EXAMPLES, "ae_" + exp, "gen", "host_accuracy.txt")
        if not os.path.exists(path):
            continue
        for line in open(path):
            f = line.split()
            if exp == "tvm":                # format, by, healthy, faulty, margin, error: the TVM module
                if len(f) >= 6 and f[1] == "tvm" and f[5].endswith("%"):
                    f = [f[0]] + f[2:]
                else:
                    continue
            if len(f) >= 5 and f[0] in FORMATS[exp] and f[4].endswith("%"):
                acc[(exp, f[0])] = (float(f[3]), float(f[4][:-1]))
                # the same model with integer input and output (IO=int)
                acc[(exp, f[0] + "-int")] = acc[(exp, f[0])]
    return acc


def parse_bench(path):
    for line in open(path, errors="replace"):
        m = BENCH_RE.search(line)
        if m:
            return dict(kv.split("=", 1) for kv in m.group(1).split())
    return None


def fail_reason(base):
    """A short symptom for a program with no BENCH line."""
    log, gdb = base + ".log", base + ".gdb.log"
    if os.path.exists(base + ".build.log"):
        return "build failed"
    if not os.path.exists(log):
        return "not run"
    text = open(log, errors="replace").read()
    if "RESULT: FAIL" in text:
        for key in ("no ride blob", "run failed"):
            if key in text:
                return key
        return "RESULT: FAIL"
    if os.path.exists(gdb):
        g = open(gdb, errors="replace").read()
        if "Connection refused" in g or "Remote communication error" in g:
            return "no debugger"
        if "Breakpoint" not in g:
            return "no exit (timeout or hang)"
    if not text.strip():
        return "no UART output"
    return "no BENCH line"


def collect(dirs):
    acc = host_accuracy()
    rows = []
    for d in dirs:
        sizes = {}
        spath = os.path.join(d, "sizes.csv")
        if os.path.exists(spath):
            for r in csv.DictReader(open(spath)):
                sizes[(r["export"], r["format"])] = r
        core = os.path.basename(os.path.normpath(d))
        for exp, fmts in FORMATS.items():
            for fmt in fmts:
                base = os.path.join(d, "%s_%s" % (exp, fmt))
                if not glob.glob(base + ".*") and (exp, fmt) not in sizes:
                    continue
                row = {"core": core, "export": exp, "format": fmt}
                s = sizes.get((exp, fmt))
                if s:
                    row["code"] = s["code"]
                    for k in SIZE_KEYS:
                        row[k] = int(s[k])
                b = parse_bench(base + ".log") if os.path.exists(base + ".log") else None
                if b:
                    if b.get("core") not in (None, core):
                        print("warning: %s.log says core=%s" % (base, b.get("core")), file=sys.stderr)
                    for k in ("windows", "feat_cyc", "net_cyc", "net_ins", "hmax", "fmin", "margin", "pass"):
                        row[k] = int(b[k])
                    row["code"] = b.get("code", row.get("code"))
                    row["cpi"] = row["net_cyc"] / row["net_ins"] if row["net_ins"] else None
                    row["us_per_window"] = row["net_cyc"] / CLOCK_MHZ.get(core, 20.0)
                    row["status"] = "PASS" if row["pass"] else "FAIL (did not separate)"
                else:
                    row["status"] = "FAIL (%s)" % fail_reason(base)
                h = acc.get((exp, fmt))
                if h:
                    row["host_margin"], row["host_err_pct"] = h
                    if "margin" in row:
                        row["margin_diff"] = row["margin"] - h[0]
                rows.append(row)
    return rows


FIELDS = ["core", "export", "format", "code", "status", "windows", "feat_cyc", "net_cyc", "net_ins",
          "cpi", "us_per_window", "hmax", "fmin", "margin", "pass", "host_margin", "host_err_pct",
          "margin_diff"] + SIZE_KEYS


def fmt_int(v):
    return "{:,}".format(v) if isinstance(v, int) else ("–" if v is None else str(v))


def cores_of(rows):
    seen = {r["core"] for r in rows}
    return [c for c in CORES if c in seen] + sorted(seen - set(CORES))


def markdown(rows):
    out = []
    by = {(r["core"], r["export"], r["format"]): r for r in rows}
    cores = cores_of(rows)

    for exp, fmts in FORMATS.items():
        present = [c for c in cores if any((c, exp, f) in by for f in fmts)]
        if not present:
            continue
        out.append("### %s: network + score cycles per window\n" % ("fp32 baseline (ONNX, emx-onnx-cgen)" if exp == "onnx" else "Brevitas -> ONNX -> TVM"))
        out.append("| format | " + " | ".join("`%s`" % c for c in present) + " |")
        out.append("|---|" + "---:|" * len(present))
        for f in fmts:
            cells = []
            for c in present:
                r = by.get((c, exp, f))
                if not r:
                    cells.append("")
                elif "net_cyc" in r:
                    cells.append(fmt_int(r["net_cyc"]) + ("" if r["pass"] else " ✗"))
                else:
                    cells.append("FAIL")
            out.append("| %s | %s |" % (f, " | ".join(cells)))
        out.append("")
        out.append("| format | core | cycles | instructions | CPI | µs / window | feat cycles | margin | status |")
        out.append("|---|---|---:|---:|---:|---:|---:|---:|---|")
        for f in fmts:
            for c in present:
                r = by.get((c, exp, f))
                if not r:
                    continue
                if "net_cyc" in r:
                    out.append("| %s | `%s` | %s | %s | %.2f | %s | %s | %s | %s |" % (
                        f, c, fmt_int(r["net_cyc"]), fmt_int(r["net_ins"]), r["cpi"] or 0,
                        fmt_int(round(r["us_per_window"])), fmt_int(r["feat_cyc"]),
                        fmt_int(r["margin"]), r["status"]))
                else:
                    out.append("| %s | `%s` | | | | | | | %s |" % (f, c, r["status"]))
        out.append("")

    out.append("### Accuracy: margin on the board vs the host\n")
    out.append("| export | format | host margin | host score err | " +
               " | ".join("`%s`" % c for c in cores) + " |")
    out.append("|---|---|---:|---:|" + "---:|" * len(cores))
    for exp, fmts in FORMATS.items():
        for f in fmts:
            any_r = [by[(c, exp, f)] for c in cores if (c, exp, f) in by]
            if not any_r:
                continue
            h = any_r[0]
            cells = [fmt_int(by[(c, exp, f)].get("margin")) if (c, exp, f) in by else "" for c in cores]
            out.append("| %s | %s | %s | %s | %s |" % (
                exp, f, "%+.1f" % h["host_margin"] if "host_margin" in h else "–",
                "%.2f%%" % h["host_err_pct"] if "host_err_pct" in h else "–", " | ".join(cells)))
    out.append("")

    out.append("### Sizes (bytes)\n")
    out.append("| core | export | format | BRAM end | .text | .rodata | .ddr | model code | model data |")
    out.append("|---|---|---|---:|---:|---:|---:|---:|---:|")
    for c in cores:
        for exp, fmts in FORMATS.items():
            for f in fmts:
                r = by.get((c, exp, f))
                if r and "text" in r:
                    out.append("| `%s` | %s | %s | %s | %s | %s | %s | %s | %s |" % (
                        c, exp, f, fmt_int(r["bram_end"]), fmt_int(r["text"]), fmt_int(r["rodata"]),
                        fmt_int(r["ddr"]), fmt_int(r["model_code"]), fmt_int(r["model_data"])))
    out.append("")
    return "\n".join(out)


def _util_row(line):
    """Name, indent and [LUTs, logic LUTs, LUTRAMs, SRLs, FFs, RAMB36, RAMB18,
    DSPs] of one row of a hierarchical utilization report."""
    f = line.split("|")
    nums = [int(re.match(r"\s*(\d+)", c).group(1)) for c in f[3:11]]
    return f[1].strip(), len(f[1]) - len(f[1].lstrip()), nums


def resources(core, build_dir):
    """Utilization of the whole design and of the core, and timing, from a
    bitstream build's reports."""
    rep = os.path.join(build_dir, "reports")
    rows = [l for l in open(os.path.join(rep, "post_impl.utilization.rpt"))
            if l.startswith("|") and l.count("|") >= 11 and re.search(r"\|\s*\d+\(", l)]
    top = _util_row(rows[0])[2]
    core_nums = None
    for i, l in enumerate(rows):
        name, ind, nums = _util_row(l)
        if name == "rv_socket_u":
            kids = []
            for l2 in rows[i + 1:]:
                n2, ind2, nums2 = _util_row(l2)
                if ind2 <= ind:
                    break
                if ind2 == ind + 2 and not n2.startswith("("):
                    kids.append(nums2)
            core_nums = max(kids, key=lambda n: n[0]) if kids else None
            break
    t = open(os.path.join(rep, "post_impl.timing_summary.rpt")).read()
    m = re.search(r"WNS\(ns\).*?\n.*?\n\s*(-?[\d.]+)\s+(-?[\d.]+)\s+(\d+)\s+\d+\s+(-?[\d.]+)\s+(-?[\d.]+)\s+(\d+)", t)
    return {"core": core, "lut": top[0], "ff": top[4], "ramb36": top[5], "ramb18": top[6], "dsp": top[7],
            "core_lut": core_nums[0] if core_nums else None, "core_ff": core_nums[4] if core_nums else None,
            "core_dsp": core_nums[7] if core_nums else None,
            "wns": float(m.group(1)), "whs": float(m.group(4)),
            "fail_setup": int(m.group(3)), "fail_hold": int(m.group(6))}


def resources_md(res):
    out = ["### Resources per bitstream (Nexys A7-100T, 20 MHz)\n",
           "| core | LUT | FF | RAMB36 | RAMB18 | DSP | core LUT | core FF | core DSP | WNS (ns) | WHS (ns) |",
           "|---|---:|---:|---:|---:|---:|---:|---:|---:|---:|---:|"]
    for r in res:
        out.append("| `%s` | %s | %s | %d | %d | %d | %s | %s | %s | %+.3f | %+.3f%s |" % (
            r["core"], fmt_int(r["lut"]), fmt_int(r["ff"]), r["ramb36"], r["ramb18"], r["dsp"],
            fmt_int(r["core_lut"]), fmt_int(r["core_ff"]), fmt_int(r["core_dsp"]), r["wns"], r["whs"],
            "" if r["fail_setup"] + r["fail_hold"] == 0 else
            " (%d setup, %d hold failing)" % (r["fail_setup"], r["fail_hold"])))
    out.append("")
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("dirs", nargs="+")
    ap.add_argument("--csv", default=None, help="write the rows here (default: stdout skipped)")
    ap.add_argument("--md", default=None, help="write the markdown tables here (default: stdout)")
    ap.add_argument("--clock", nargs="*", default=[], help="core=MHz, default 20 for all")
    ap.add_argument("--builds", nargs="*", default=[],
                    help="core=<bitstream build dir>, for the resources table")
    args = ap.parse_args()
    for kv in args.clock:
        c, mhz = kv.split("=")
        CLOCK_MHZ[c] = float(mhz)

    rows = collect([d for d in args.dirs if os.path.isdir(d)])
    if args.csv:
        with open(args.csv, "w", newline="") as f:
            w = csv.DictWriter(f, FIELDS, extrasaction="ignore")
            w.writeheader()
            for r in rows:
                w.writerow({k: ("%.4f" % v if isinstance(v, float) else v) for k, v in r.items()})
    md = markdown(rows)
    if args.builds:
        md += "\n" + resources_md([resources(*kv.split("=", 1)) for kv in args.builds])
    if args.md:
        open(args.md, "w").write(md)
    else:
        print(md)


if __name__ == "__main__":
    main()
