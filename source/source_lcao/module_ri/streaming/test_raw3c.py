"""Count missing three-site blocks and test a Gaussian overlap witness."""
import csv
import itertools
import math
import sys
from pathlib import Path


def overlap(a, b, p):
    # Three exp(-|r-center|^2) factors integrated over R^3.
    exponent = sum(math.dist(x, y)**2 for x, y in itertools.combinations((a, b, p), 2))
    return (math.pi / 3)**1.5 * math.exp(-exponent / 3)


def audit(path):
    lines = path.read_text().splitlines()
    assert lines[lines.index("ATOMIC_POSITIONS")+1] == "Direct"
    side = 2 * float(lines[lines.index("LATTICE_CONSTANT")+1])
    atoms = []
    for name in ("Ba", "Ti", "O"):
        start = lines.index(name)+3
        for line in lines[start:start+int(lines[start-1])]:
            atoms.append(tuple(side*float(x) for x in line.split()[:3]))
    assert len(atoms) == 40
    # Restrict to primary-cell sites. A sufficient witness for common
    # support is that both AO spheres contain the auxiliary center.
    count = sum(math.dist(a, p) < 10 and math.dist(b, p) < 10
                for a, b in itertools.combinations(atoms, 2)
                for p in atoms if p != a and p != b)
    a, b = atoms[0], atoms[8]
    midpoint = tuple((x+y)/2 for x,y in zip(a,b))
    p = min(atoms[16:], key=lambda point: math.dist(point, midpoint))
    assert max(math.dist(a,p), math.dist(b,p)) < 10
    value = overlap(a, b, p)
    assert count > 0 and value > 0 and value == overlap(b, a, p)
    # A correlated SPD metric. Removing one channel before inversion
    # changes the quadratic form for a metric with off-diagonal 1/4.
    u = overlap(a, b, a)
    full = (u*u - 0.5*u*value + value*value)/0.9375
    masked = u*u/0.9375
    assert not math.isclose(full, masked, abs_tol=0)
    return path.parent.name, count, u, value, full, masked


if __name__ == "__main__":
    out = csv.writer(sys.stdout)
    out.writerow(["case", "distinct_site_witnesses", "endpoint", "gaussian_overlap",
                  "toy_full", "toy_masked"])
    for case in ("BaTiO3-40", "BaTiO3-40-dist"):
        out.writerow(audit(Path(sys.argv[1])/case/"STRU"))
