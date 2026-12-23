"""Tabulate synchronized four-rank exchange timings on one fixed density."""
from pathlib import Path
import csv
from collections import defaultdict
import sys

groups = defaultdict(list)
builds = {}
stages = "becke ao_potential y gram fit reverse_sampling reverse_solve other".split()
with open("grid_ranks.csv","w",newline="") as f:
    raw = csv.writer(f)
    raw.writerow("job alpha cards rank radial angular mapping threshold reuse points raw_Ry total_s".split()+stages)
    for case in sys.argv[1:]:
        for line in (Path(case)/"stdout").read_text().splitlines():
            if line.startswith("GRID_BUILD,"):
                builds[case] = line.split(",")[1:]
            if "GRID," not in line:
                continue
            row = line.split("GRID,",1)[1].split(",")
            if len(row)!=17:
                raise ValueError((case,line))
            raw.writerow([case,6,4]+row)
            groups[(case,*row[1:6])].append([float(x) for x in row])

with open("grid_summary.csv","w",newline="") as f:
    writer = csv.writer(f)
    writer.writerow("job alpha cards grid_s V_s whitening_s radial angular mapping threshold reuse points raw_Ry delta_meV total_s speedup".split()+stages)
    timings = {}
    for key,rows in groups.items():
        case,*grid=key
        if sorted(r[0] for r in rows)!=list(range(4)):
            raise ValueError((key,"incomplete or duplicate ranks"))
        value = rows[0][7]
        assert max(abs(r[7]-value) for r in rows)<1e-8
        time = max(r[8] for r in rows)
        if grid[:2]==["256","3470"]:
            timings[case,key[-1]]=time,value
        ref,energy = timings[case,key[-1]]
        stages_mean = [sum(col)/4 for col in zip(*(r[9:] for r in rows))]
        points = int(sum(r[6] for r in rows))
        delta = (value-energy)*.25*13605.693
        writer.writerow([case,6,4,*builds[case],*grid,points,value,delta,time,ref/time,*stages_mean])
        print(*key,points,round(delta,5),round(time,3),round(ref/time,2))
