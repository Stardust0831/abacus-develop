"""Summarize one stage2.sbatch directory."""
import csv
import math
from pathlib import Path
import sys

directory = Path(sys.argv[1])
gpu = {}
with (directory / "gpu.csv").open() as source:
    for _, bus, memory, utilization in csv.reader(source, skipinitialspace=True):
        bus = bus[-7:].lower()
        values = gpu.setdefault(bus, [0, 0])
        values[0] = max(values[0], int(memory))
        values[1] = max(values[1], int(utilization))

peak = 0
sample = {}
for line in (directory / "rss.log").read_text().splitlines():
    timestamp, pid, rss = line.split()
    if pid in sample:
        sample.clear()
    sample[pid] = int(rss)
    if len(sample) == 4:
        peak = max(peak, sum(sample.values()))
        sample.clear()
if not peak:
    raise ValueError("missing complete RSS sample")
print(f"Peak simultaneous process RSS {peak} KiB, {peak/2**20:.3f} GiB")
ranks = {}
energies = []
verified_matrix = False
for line in (directory / "stdout").read_text().splitlines():
    if not line.startswith("RIRS135 "):
        continue
    values = dict(field.split("=") for field in line.split()[1:])
    if "rank" in values:
        ranks[int(values["rank"])] = values
    else:
        print(line)
        if "asym" in values:
            verified_matrix = float(values["asym"]) < 1e-6
            if not verified_matrix:
                raise ValueError("asymmetric exchange matrix")
        if "step" in values:
            energies.append(float(values["raw_Ry"]))
if not verified_matrix or len(energies) != 3 or not all(map(math.isfinite, energies)):
    raise ValueError("missing or invalid exchange measurements")
if max(energies) - min(energies) > 1e-8:
    raise ValueError("inconsistent fixed-density energies")
if len(ranks) != 4 or len({v["pci"] for v in ranks.values()}) != 4:
    raise ValueError("expected four distinct GPUs")
for rank in range(4):
    v = ranks[rank]
    bus = v["pci"][-7:].lower()
    if int(v["atoms"]) != len(range(rank, 135, 4)):
        raise ValueError("atom partition")
    if list(map(int, v["columns"].split(":"))) != [25110*i//4 for i in (rank, rank+1)]:
        raise ValueError("column partition")
    print(rank, v["atoms"], v["columns"], v["min"], v["max"], bus, *gpu[bus],
          v["build_bytes"], v["steps_bytes"])
