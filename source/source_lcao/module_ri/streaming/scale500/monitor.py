"""One timestamp per scan. Restrict to ABACUS processes of this run."""
from pathlib import Path
import time

root = Path.cwd()
while True:
    stamp = time.time_ns()
    for comm in Path("/proc").glob("[0-9]*/comm"):
        proc = comm.parent
        try:
            if comm.read_text().strip() != "abacus_std_gpu":
                continue
            folder = (proc / "cwd").readlink()
            if folder.parent != root:
                continue
            stats = dict(line.split(":", 1) for line in (proc / "status").read_text().splitlines())
            io = dict(line.split(":", 1) for line in (proc / "io").read_text().splitlines())
            print(stamp, folder.name, proc.name, int(stats["VmRSS"].split()[0]),
                  int(io["write_bytes"]), sep=",")
        except (OSError, KeyError):
            continue
    time.sleep(0.5)
