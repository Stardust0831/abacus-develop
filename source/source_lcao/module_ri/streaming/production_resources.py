"""Tabulate Slurm billing, process RSS and GPU samples for BTO runs."""
import csv
from collections import defaultdict
from pathlib import Path
import re


def peak_rss(path):
    # The monitor emits one line per process, with a slight time skew in a sweep.
    sweeps = []
    with path.open() as f:
        for when,pid,rss in csv.reader(f):
            t = float(when)
            if not sweeps or t-sweeps[-1][0] > .2:
                sweeps.append((t,{}))
            sweeps[-1][1][int(pid)] = int(rss)
    complete = [sum(row.values()) for _,row in sweeps if len(row)==4]
    if not complete:
        raise ValueError(f"no simultaneous four-rank sample in {path}")
    return max(complete),len(complete)


def peak_gpu(path):
    devices = defaultdict(int)
    with path.open() as f:
        for _,idx,uuid,used,total in csv.reader(f,skipinitialspace=True):
            if int(total)!=16384:
                raise ValueError(f"unexpected device size in {path}")
            devices[int(idx),uuid] = max(devices[int(idx),uuid],int(used))
    if len(devices)!=4:
        raise ValueError(f"expected four devices in {path}")
    return [devices[k] for k in sorted(devices)]


def account(path):
    # sacct -nP --format=JobID,State,ElapsedRaw,MaxRSS,AllocTRES
    jobs = {}
    with path.open() as f:
        for name,state,seconds,rss,allocation in csv.reader(f,delimiter="|"):
            job,_,step = name.partition(".")
            if step=="batch" and rss:
                jobs[job][-1] = int(rss.removesuffix("K"))
            elif not step:
                if job in jobs:
                    raise ValueError(f"duplicate job {job}")
                cards = int(re.search(r"gres/gpu=(\d+)",allocation)[1])
                jobs[job] = [state,cards,int(seconds),cards*int(seconds),None]
    return jobs


if __name__=="__main__":
    jobs = account(Path("production_sacct.psv"))
    with open("production_ledger.csv","w",newline="") as f:
        writer = csv.writer(f)
        writer.writerow("job state cards seconds gpu_seconds batch_MaxRSS_KiB peak_sum_RSS_KiB sweeps gpu0_MiB gpu1_MiB gpu2_MiB gpu3_MiB".split())
        for job,row in jobs.items():
            rss = Path(f"{job}-rss.csv")
            samples = [*peak_rss(rss),*peak_gpu(Path(f"{job}-gpu.csv"))] if rss.exists() else [""]*6
            writer.writerow([job,*row,*samples])
    spent = sum(row[3] for row in jobs.values())
    print(f"{spent} GPU s = {spent/3600:.6f} GPU h")
