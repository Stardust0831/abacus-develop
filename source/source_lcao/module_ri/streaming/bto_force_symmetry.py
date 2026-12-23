"""Check all Cartesian BTO forces under the six permutations of the cubic axes.

Run with Python 3 and NumPy from this checkout. The input must be a converged
Gamma SCF with an axis-aligned cubic Direct STRU. The electronic
state and any fields must preserve the same permutations about the origin.
Residuals compare each component to the mean of its six images. The maximum
difference is the largest range within a set of images. A symmetric force
bias is invisible.
"""
import argparse
from itertools import permutations
from pathlib import Path
import sys

import numpy as np

sys.path.insert(0, str(Path(__file__).resolve().parents[4] / "python/pyabacus/src"))
from pyabacus.io import read_stru


def periodic_match(delta):
    return np.all(np.abs(delta - np.rint(delta)) <= 1e-8, axis=-1)


def read_scf(stru, log, collinear=False):
    """Require a single complete force table in STRU atom order."""
    lines = [" ".join(line.split()) for line in log.splitlines()]

    def scalar(name):
        prefix = name + " = "
        values = [line[len(prefix):] for line in lines if line.startswith(prefix)]
        if len(values) != 1:
            raise ValueError(f"expected one {name} entry")
        return float(values[0])

    cell = np.array(stru["lat"]["vec"])
    scale = stru["lat"]["const"]
    if (stru["coord_type"] != "Direct" or cell.shape != (3, 3) or cell[0, 0] <= 0
            or not np.array_equal(cell, np.eye(3) * cell[0, 0])):
        raise ValueError("expected an axis-aligned cubic Direct STRU")
    start = lines.index("Lattice vectors: (Cartesian coordinate: in unit of a_0)") + 1
    vectors = np.array([s.split() for s in lines[start:start + 3]], dtype=float)
    if (scale <= 0 or scale != scalar("Lattice constant (Bohr)")
            or not np.array_equal(cell, vectors)):
        raise ValueError("SCF lattice differs from STRU")
    k = lines.index("KPOINTS DIRECT_X DIRECT_Y DIRECT_Z WEIGHT") + 1
    if (scalar("nspin") != (2 if collinear else 1) or scalar("nkstot") != 1
            or list(map(float, lines[k].split()[1:4])) != [0, 0, 0]):
        raise ValueError("inconsistent spin mode or non-Gamma calculation")

    species = stru["species"]
    counts = {s["symbol"]: s["natom"] for s in species}
    n = counts.get("Ba", 0)
    if len(species) != 3 or n <= 0 or counts != {"Ba": n, "Ti": n, "O": 3 * n}:
        raise ValueError("expected BaTiO3 stoichiometry")
    if scalar("TOTAL ATOM NUMBER") != 5 * n:
        raise ValueError("SCF atom count differs from STRU")
    energies = [line.split() for line in lines if line.startswith("!FINAL_ETOT_IS")]
    if log.count("#TOTAL-FORCE") != 1 or len(energies) != 1:
        raise ValueError("expected one complete SCF with one total force table")
    if len(energies[0]) != 3 or energies[0][2] != "eV" or not np.isfinite(float(energies[0][1])):
        raise ValueError("expected a finite final energy in eV")
    title = lines.index("#TOTAL-FORCE (eV/Angstrom)#")
    if ("#SCF IS CONVERGED#" not in lines[:title] or log.index("!FINAL_ETOT_IS") < log.index("#TOTAL-FORCE")
            or lines[title + 2] != "Atoms Force_x Force_y Force_z"):
        raise ValueError("missing converged SCF or invalid force table")
    coord = lines.index("DIRECT COORDINATES") + 2
    atoms, positions, forces = [], [], []
    for s in species:
        symbol = s["symbol"]
        for j, atom in enumerate(s["atom"], 1):
            label = f"{symbol}{j}"
            if atom.get("m", [1, 1, 1]) != [1, 1, 1]:
                raise ValueError(f"{label} has a movement constraint")
            i = len(atoms)
            row = lines[coord + i].split()
            xyz = np.array(atom["coord"])
            if len(row) < 4 or row[0] != symbol or not periodic_match(xyz - np.array(row[1:4], dtype=float)):
                raise ValueError(f"SCF position differs from STRU for {label}")
            force = lines[title + 4 + i].split()
            if len(force) != 4 or force[0] != label:
                raise ValueError(f"missing or mislabelled force for {label}")
            atoms.append(symbol)
            positions.append(xyz)
            forces.append(list(map(float, force[1:])))
    if set(lines[title + 4 + len(atoms)]) != {"-"} or not np.isfinite(forces).all():
        raise ValueError("unexpected extra rows or nonfinite forces")
    return np.array(atoms), np.array(positions), np.array(forces)


def symmetry_errors(atoms, positions, forces):
    """Return RMS and max absolute deviations from the group mean and max spread."""
    equivalent = []
    same_species = atoms[:, None] == atoms[None, :]
    for axes in permutations(range(3)):
        delta = positions[:, axes][:, None, :] - positions[None, :, :]
        matches = same_species & periodic_match(delta)
        if not (np.all(matches.sum(0) == 1) and np.all(matches.sum(1) == 1)):
            raise ValueError(f"no unique same-species mapping for axes {axes}")
        # Bring each matched atom's vector back to the original Cartesian axes.
        equivalent.append(forces[matches.argmax(1)][:, np.argsort(axes)])
    residual = forces - np.mean(equivalent, axis=0)
    return np.sqrt(np.mean(residual**2)), np.abs(residual).max(), np.ptp(equivalent, axis=0).max()


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path, help="directory containing STRU and OUT.ABACUS/running_scf.log")
    parser.add_argument("--stru", type=Path, help="original STRU for an archived run missing its input")
    parser.add_argument("--collinear", action="store_true", help="measure spatial symmetry for nspin=2")
    args = parser.parse_args()
    try:
        stru = read_stru(args.stru or args.run / "STRU")
        log = (args.run / "OUT.ABACUS/running_scf.log").read_text()
        atoms, positions, forces = read_scf(stru, log, args.collinear)
        rms, peak, spread = symmetry_errors(atoms, positions, forces)
    except (OSError, ValueError, KeyError, IndexError) as error:
        parser.error(str(error))
    print(f"atoms={len(atoms)} components={forces.size} permutations=6 units=eV/Angstrom")
    print(f"residual_rms={rms:.12g} residual_max_abs={peak:.12g} equivalent_max_difference={spread:.12g}")


if __name__ == "__main__":
    main()
