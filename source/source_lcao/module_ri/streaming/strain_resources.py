"""Account for all item 233 jobs and distinguish nested process I/O records."""
import csv
import re
from collections import Counter
from pathlib import Path

from production_resources import account, peak_gpu, peak_rss


def summarize():
    jobs = account(Path("sacct.psv"))
    with open("ledger.csv","w",newline="") as f, open("write_bytes.csv","w",newline="") as stream:
        ledger = csv.writer(f)
        ledger.writerow("job state cards seconds gpu_seconds MaxRSS_KiB concurrent_RSS_KiB sweeps gpu0_MiB gpu1_MiB gpu2_MiB gpu3_MiB".split())
        io = csv.writer(stream)
        io.writerow("job phase rank occurrence seconds write_bytes".split())
        for job,row in jobs.items():
            rss = Path(f"{job}-rss.csv")
            gpu = Path(f"{job}-gpu.csv")
            samples = peak_rss(rss) if rss.exists() and rss.stat().st_size else ("","")
            devices = peak_gpu(gpu) if gpu.exists() else [""]*4
            ledger.writerow([job,*row,*samples,*devices])
            for out in Path.cwd().glob(job+"-BaTiO3-*-dist/stdout"):
                text = out.read_text()
                seen = Counter()
                for phase,rank,t,delta in re.findall(r"RIRS_IO,(\w+),(\d+),([\d.e+-]+),(\d+)",text):
                    seen[phase,int(rank)] += 1
                    io.writerow([job,phase,rank,seen[phase,int(rank)],t,delta])
                if row[0]!="COMPLETED":
                    continue
                spins = re.findall(r"POLARON spins=(\d+)",text)
                if not spins or len(set(spins))!=1:
                    raise ValueError(f"missing exchange measurements in {job}")
                nspin = int(spins[0])
                nforce = int(("force",0) in seen)
                counts = dict(exchange=len(spins),force=nforce,ionic_grid=nforce*nspin,
                              grid=(len(spins)+nforce)*nspin,reverse_grid=(len(spins)+nforce)*nspin)
                for k,v in counts.items():
                    if any(seen[k,rank]!=v for rank in range(4)):
                        raise ValueError(f"{job}: expected {v} {k} records per rank")
    total = sum(row[3] for row in jobs.values())
    print(f"{total} GPU seconds, {total/3600:.6f} GPU hours")


if __name__=="__main__":
    summarize()
