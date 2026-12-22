"""Compare unscaled spin-summed exchange energies from two BTO40 runs."""
import sys
from pathlib import Path


def read(path):
    results = {}
    for line in Path(path).read_text().splitlines():
        if not line.startswith("RIRS alpha="):
            continue
        row = dict(field.split("=") for field in line.split()[1:])
        ref, cross, both = (float(row[k]) for k in ("native_Ry", "cross_Ry", "bilateral_Ry"))
        results[int(row["alpha"])] = (cross-ref, both-ref, 2*cross-both-ref)
    if set(results) != {6, 8, 10}:
        raise ValueError(f"incomplete screening in {path}")
    return results


if __name__ == "__main__":
    ideal, distorted = map(read, sys.argv[1:])
    print("| alpha | method | ideal mHa/atom | distorted mHa/atom | difference meV |")
    print("|---:|:---|---:|---:|---:|")
    for alpha in sorted(ideal):
        for name, x, y in zip(("cross", "bilateral", "Dunlap"), ideal[alpha], distorted[alpha]):
            print(f"| {alpha} | {name} | {x*3.125:.6f} | {y*3.125:.6f} | {(y-x)*3401.42328075:.4f} |")
