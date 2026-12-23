"""Extend the single displaced TiO6 motif from the 3864120 BTO135 STRU."""
import argparse
import itertools
import math
from pathlib import Path
import shutil


def shifts(lines):
    displacement = {}
    for symbol in ("Ba", "Ti", "O"):
        start = lines.index(symbol) + 3
        for row in lines[start:start + int(lines[start - 1])]:
            xyz = [float(x) * 3 for x in row.split()[:3]]
            site = tuple(round(x * 2) % 6 for x in xyz)
            delta = tuple(x - round(2 * x) / 2 for x in xyz)
            if max(map(abs, delta)) > 1e-10:
                displacement[symbol, site] = delta
    if len(displacement) != 7 or ("Ti", (1, 1, 1)) not in displacement:
        raise ValueError("Expected one Ti and six nearest oxygen displacements")
    return displacement


def extend(reference, shape, distort):
    lines = reference.splitlines()
    axes = lines.index("LATTICE_VECTORS") + 1
    host = lines[:axes]
    for i in range(3):
        host.append(" ".join(str(shape[j] if j == i else 0) for j in range(3)))
    host.extend(["", "ATOMIC_POSITIONS", "Direct"])
    motif = shifts(lines) if distort else {}
    cells = list(itertools.product(*(range(v) for v in shape)))
    for symbol, sites in (("Ba", ((0, 0, 0),)), ("Ti", ((1, 1, 1),)),
                          ("O", ((1, 1, 0), (1, 0, 1), (0, 1, 1)))):
        host.extend([symbol, "0", str(len(sites) * len(cells))])
        for cell in cells:
            for site in sites:
                corner = tuple(2 * i + j for i, j in zip(cell, site))
                shift = motif.pop((symbol, corner), (0, 0, 0))
                point = [((i / 2 + dx) / dim) % 1. for i, dx, dim in zip(corner, shift, shape)]
                host.append(" ".join(f"{r:.17g}" for r in point) + " 1 1 1")
    if motif:
        raise ValueError("Distortion outside target cell")
    return "\n".join(host) + "\n"


def main(root):
    source = root / "BaTiO3-135-dist"
    reference = (source / "STRU").read_text()
    for shape in ((4, 4, 4), (4, 5, 5)):
        nat = 5 * math.prod(shape)
        for distort in (False, True):
            target = root / (f"BaTiO3-{nat}" + ("-dist" if distort else ""))
            target.mkdir(exist_ok=True)
            for item in source.iterdir():
                if item.name in {"INPUT", "KPT"} or item.suffix in {".orb", ".upf"}:
                    shutil.copyfile(item, target / item.name)
            (target / "STRU").write_text(extend(reference, shape, distort))
            print(target, shape, nat, "distorted" if distort else "ideal")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("cases", type=Path)
    main(parser.parse_args().cases)
