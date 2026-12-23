"""Summarize a native KS trace and its overlap with distributed RI-RS."""
from argparse import ArgumentParser
from collections import defaultdict
from csv import reader
from datetime import datetime, timezone, timedelta
from json import dumps
from pathlib import Path
import re
from statistics import fmean


def read_trace(text):
    phases = defaultdict(lambda: defaultdict(list))
    devices = defaultdict(set)
    for match in re.finditer(r"KS_TRACE,([\w,.:+-]+)", text):
        phase, method, rank, pid, device, bus, stamp, free, total, seconds, state = match[1].split(",")
        r = int(rank)
        devices[r].add(bus[-7:].lower())
        phases[phase][r].append({
            "start_ns": int(stamp), "seconds": float(seconds), "state": int(state),
            "free_MiB": int(free) / 2**20, "used_MiB": (int(total) - int(free)) / 2**20,
            "method": method, "pid": int(pid), "device": int(device)})
    if any(len(values) != 1 for values in devices.values()):
        raise ValueError("A rank changed GPU during the run")
    return phases, {r: next(iter(identifiers)) for r, identifiers in devices.items()}


def resources(path, ranks, intervals):
    concurrent = defaultdict(dict)
    with (path / "rss.csv").open() as f:
        for stamp, case, pid, rss, written in reader(f):
            if case.endswith("-dist"):
                concurrent[int(stamp)][pid] = int(rss)
    rss = sorted((stamp, sum(group.values())) for stamp, group in concurrent.items() if len(group) == ranks)
    devices = defaultdict(list)
    zone = timezone(timedelta(hours=8))
    with (path / "gpu.csv").open() as f:
        for stamp, index, uuid, used, total in reader(f, skipinitialspace=True):
            dt = datetime.strptime(stamp, "%Y/%m/%d %H:%M:%S.%f").replace(tzinfo=zone)
            devices[int(index)].append((int(dt.timestamp() * 1e9), int(used)))
    if len(devices) != ranks or not rss:
        raise ValueError("Missing resource samples")
    maxima = {}
    for phase, blocks in intervals.items():
        if not blocks:
            continue
        peak = [0] * ranks
        peak_rss = 0
        for left, right in blocks:
            for i, samples in devices.items():
                peak[i] = max(peak[i], max((v for t, v in samples if left <= t <= right), default=0))
            peak_rss = max(peak_rss, max((v for t, v in rss if left <= t <= right), default=0))
        maxima[phase] = {"sampled_MiB": peak, "synchronous_KiB": peak_rss,
                         "completed_intervals": len(blocks)}
    return {"phase_peaks": maxima, "peak_RSS_KiB": max(value for _, value in rss),
            "peak_MiB": [max(v for _, v in devices[i]) for i in range(ranks)]}


def summarize(root):
    case, = root.glob("*-BaTiO3-500-dist")
    text = (case / "stdout").read_text()
    log, = root.glob("run-*.log")
    driver = log.read_text()
    gpu_bus = dict((bus[-7:].lower(), int(idx)) for idx, bus in
                   re.findall(r"^(\d+), GPU-[^,]+, ([\w:.]+),", driver, re.M))
    phases, devices = read_trace(text)
    ranks = len(gpu_bus)
    binding = {r: gpu_bus[bus] for r, bus in devices.items()}
    if len(set(binding.values())) != ranks:
        raise ValueError("Expected one GPU per rank")
    intervals = {}
    for phase, left, right in (("ks", "diag_begin", "diag_end"), ("exchange", "exchange_begin", "exchange_end"),
                               ("solver", "fit_begin", "fit_end"), ("force", "force_begin", "force_end")):
        count = min(len(phases[right][r]) for r in range(ranks))
        intervals[phase] = [(min(phases[left][r][k]["start_ns"] for r in range(ranks)),
                             max(phases[right][r][k]["start_ns"] for r in range(ranks))) for k in range(count)]
    summaries = {}
    for phase, items in phases.items():
        rows = [items[r] for r in range(ranks)]
        count = min(map(len, rows))
        if not count:
            continue
        maximum = [max(row[k]["seconds"] for row in rows) for k in range(count)]
        summaries[phase] = {
            "counts": list(map(len, rows)), "max_seconds": maximum,
            "repeat_s": fmean(maximum[1:]) if count > 1 else None,
            "min_free_MiB": [min(x["free_MiB"] for x in row) for row in rows],
            "states": sorted({x["state"] for row in rows for x in row})}
    cycles = []
    for step, energy, diff, rho, seconds in re.findall(
            r"^\s*(?:GV|CM|EL)(\d+)\s+(\S+)\s+(\S+)\s+(\S+)\s+(\S+)", text, re.M):
        if int(step) == 1:
            cycles.append([])
        cycles[-1].append([float(v) for v in (energy, diff, rho, seconds)])
    exchanges = re.findall(r"POLARON spins=1 seconds=([\d.]+) raw_Ry=(\S+) bytes=(\d+)", text)
    elpa = sorted(set(re.findall(r"KS_ELPA,\d+,([\d,-]+)", text)))
    return {"binding": binding, "method": phases["diag_begin"][0][0]["method"], "elpa_status": elpa,
            "window_complete": "KS_WINDOW_COMPLETE" in driver, "exchanges": exchanges,
            "cycle_sizes": list(map(len, cycles)), "cycles_E_dE_rho_s": cycles, "summaries": summaries,
            **resources(root, ranks, intervals)}


if __name__ == "__main__":
    parser = ArgumentParser(description=__doc__)
    parser.add_argument("root", type=Path)
    print(dumps(summarize(parser.parse_args().root), indent=2, allow_nan=False))
