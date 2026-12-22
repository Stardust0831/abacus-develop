"""Tabulate a paired BTO40 support sweep from two native stdout files."""
from pathlib import Path
import sys


def read(path, first):
    data = {}
    for line in Path(path).read_text().splitlines():
        if not line.startswith("SWEEP "):
            continue
        row = {k: float(v) for k, v in (entry.split("=") for entry in line.split()[1:])}
        if row["first"] != first or row["radius"] in data:
            raise ValueError("wrong geometry or repeated radius")
        data[row["radius"]] = row
    if len(data) != 4 or data[14]["min"] != data[14]["total_pts"]:
        raise ValueError("support sweep incomplete")
    return data


def errors(row):
    single = row["cross"] - row["native"]
    both = row["both"] - row["native"]
    return single, both, 2 * single - both


def label(r):
    return "3 Å" if r < 6 else f"{int(r)} bohr"


def convergence(path):
    curve = []
    first = None
    for line in Path(path).read_text().splitlines():
        if line.lstrip().startswith("GV1 "):
            first = float(line.split()[3])
        if "deltaE (eV) from outer loop" in line:
            curve.append((first, float(line.split()[-1])))
    if not curve or curve[-1][0] >= 1e-8:
        raise ValueError("native density convergence not established")
    return curve


if __name__ == "__main__":
    ideal = read(sys.argv[1], 1)
    dist = read(sys.argv[2], 0)
    print("| Radius | Method | Ideal mHa/atom | Distorted mHa/atom | Difference meV |")
    print("|---|---|---:|---:|---:|")
    for r in sorted(ideal):
        for name, x, y in zip(("cross", "bilateral", "Dunlap"), errors(ideal[r]), errors(dist[r])):
            print(f"| {label(r)} | {name} | {x*3.125:.6f} | {y*3.125:.6f} | {(y-x)*3401.42328075:.4f} |")
    print()
    print("| Geometry | Radius | Points per center | Shared s | Additional s | Sum s | Shared + additional bytes |")
    print("|---|---|---:|---:|---:|---:|---:|")
    for name, rows in (("ideal", ideal), ("distorted", dist)):
        for r, row in sorted(rows.items()):
            a, b = row["shared"], row["build"]
            print(f"| {name} | {label(r)} | {row['min']:.0f} to {row['max']:.0f} | "
                  f"{a:.3f} | {b:.3f} | {a+b:.3f} | {row['common_io']:.0f} + {row['bytes']:.0f} |")
    print()
    print("| Native SCF | Outer iteration | First-step residual | Absolute energy change (eV) |")
    print("|---|---:|---:|---:|")
    for name, path in zip(("ideal", "distorted"), sys.argv[1:]):
        curve = convergence(path)
        for i, (residual, delta) in enumerate(curve, 1):
            if i in (1, 2, 5, len(curve)) or i % 10 == 0 or 29 <= i <= 34:
                print(f"| {name} | {i} | {residual:.4e} | {delta:.6e} |")
