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
pids = set()
for line in (directory / "rss.log").read_text().splitlines():
    timestamp, pid, rss = line.split()
    pids.add(pid)
    if pid in sample:
        sample.clear()
    sample[pid] = int(rss)
    if len(sample) == 4:
        peak = max(peak, sum(sample.values()))
        sample.clear()
if not peak or len(pids)!=4:
    raise ValueError("expected samples from four distinct processes")
print(f"Peak simultaneous process RSS {peak} KiB, {peak/2**20:.3f} GiB")
lines=(directory/"stdout").read_text().splitlines()
builds=[dict(field.split("=") for field in line.split()[2:])
        for line in lines if line.startswith("POLARON build ")]
if builds:
    for i,v in enumerate(builds):
        rank=int(v["rank"])
        assert int(v["atoms"])==len(range(rank,135,4))
        if "reuse" in v:
            assert int(v["reuse"])==int(i>=4)
    assert len(builds)%4==0
    for i in range(0,len(builds),4):
        assert {int(v["rank"]) for v in builds[i:i+4]}==set(range(4))
    print("GPU peaks MiB and percent",gpu)
    for line in lines:
        if "POLARON" in line:
            print(line)
    sys.exit(0)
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
