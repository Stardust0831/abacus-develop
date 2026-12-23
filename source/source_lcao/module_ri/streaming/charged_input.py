"""Prepare a fresh one-extra-electron BTO case from the neutral distorted template.

The oxygen radius is measured from the unshifted Ti lattice site. Ti1 keeps
its original off-centering. Only the initial spin density is biased.
"""
import argparse
import math
import os
from pathlib import Path
import shutil

BOHR = 0.529177210903


def structure(text):
    """Read the Direct, cubic BTO templates in ABACUS species order."""
    lines = text.splitlines()
    if lines[lines.index("ATOMIC_POSITIONS") + 1] != "Direct":
        raise ValueError("expected Direct positions")
    a = float(lines[lines.index("LATTICE_CONSTANT") + 1])
    i = lines.index("LATTICE_VECTORS") + 1
    lattice = [list(map(float, row.split())) for row in lines[i:i + 3]]
    cells = int(lattice[0][0])
    if cells not in (2, 3) or lattice != [[cells, 0, 0], [0, cells, 0], [0, 0, cells]]:
        raise ValueError("expected cubic BTO40 or BTO135")
    rows = {}
    for element, multiple in (("Ba", 1), ("Ti", 1), ("O", 3)):
        start = lines.index(element) + 3
        n = int(lines[start - 1])
        if n != multiple * cells**3 or float(lines[start - 2]) != 0:
            raise ValueError(f"unexpected count or species moment for {element}")
        for j in range(n):
            rows[element + str(j + 1)] = start + j
    return lines, rows, cells, a


def seed(text, breathing, mag):
    lines, rows, cells, a = structure(text)
    side = a * BOHR * cells
    half = 0.5 / cells
    center = [round(v / half) * half for v in map(float, lines[rows["Ti1"]].split()[:3])]
    radii = [half + shift / side for shift in breathing]
    if len(radii) != 3 or not all(0 < r < 2 * half for r in radii):
        raise ValueError("oxygen radius must lie between zero and one lattice constant")
    bonds = []
    for label, row in rows.items():
        fields = lines[row].split()
        if fields[3:] != ["1", "1", "1"]:
            raise ValueError(f"expected free, unseeded atom {label}")
        if label == "Ti1":
            lines[row] += f" mag {mag:g}"
        if not label.startswith("O"):
            continue
        # Identify the six nearest ideal sites before replacing any existing displacement.
        delta = [float(fields[j]) - center[j] for j in range(3)]
        bond = tuple(round((v - round(v)) / half) for v in delta)
        if sum(abs(v) for v in bond) == 1:
            bonds.append(bond)
            xyz = [(c + d * r) % 1 for c, d, r in zip(center, bond, radii)]
            if any(abs(v - float(s)) > 1e-13 for v, s in zip(xyz, fields)):
                lines[row] = " ".join([f"{v:.16g}" for v in xyz] + fields[3:])
    if len(bonds) != 6 or len(set(bonds)) != 6:
        raise ValueError("missing Ti1 oxygen neighbors")
    return "\n".join(lines) + "\n", cells, [r * side for r in radii]


def populate(source, destination, breathing=0.09, extent=4.2, mag=1.0,
             max_updates=25, force=True, dry_run=False):
    source = Path(source)
    if not (0 < mag <= 12 and 0 < extent < math.inf and max_updates > 0):
        raise ValueError("invalid Ti1 moment, convolution extent or EXX step limit")
    shifts = (.10, .09, .08) if os.getenv("RIRS_SPLIT") == "1" else (breathing,) * 3
    stru, cells, radii = seed((source / "STRU").read_text(), shifts, mag)
    original = (source / "INPUT").read_text()
    settings = dict(nspin=2, nelec_delta=1, out_mul=1, cal_force=int(force),
                    exx_ccp_rmesh_times=extent, exx_hybrid_step=max_updates)
    if "RIRS_SIGMA" in os.environ:
        settings.update(smearing_sigma=float(os.environ["RIRS_SIGMA"]),
                        exx_hybrid_step=int(os.environ.get("RIRS_MAX_UPDATES",max_updates)))
        if cells == 2 or os.getenv("RIRS_CHECKPOINT") == "1":
            settings.update(out_mat_exx="1 17", out_app_flag=0)
    keys = {row.split()[0] for row in original.splitlines() if row.strip()}
    conflicts = keys.intersection(set(settings) | {"nelec", "nupdown", "init_chg", "init_exx"})
    if conflicts:
        raise ValueError(f"expected neutral SCF template, conflicting keys {sorted(conflicts)}")
    parameters = original.rstrip() + "\n" + "".join(f"{k} {v}\n" for k, v in settings.items())
    if "RIRS_CHARGED_SOURCE" in os.environ:
        previous = Path(os.environ["RIRS_CHARGED_SOURCE"]).resolve()
        snapshot = previous/"OUT.ABACUS" if (previous/"OUT.ABACUS").is_dir() else previous
        for filename in ("ABACUS-CHARGE-DENSITY.restart", "hrs1_exx.csr", "hrs2_exx.csr"):
            if not (snapshot / filename).stat().st_size:
                raise ValueError(f"empty restart file {filename}")
        def physical(text):
            controls = {"init_chg", "init_exx", "read_file_dir", "exx_separate_loop", "exx_hybrid_step",
                        "mixing_beta", "mixing_beta_mag", "mixing_ndim", "out_app_flag","out_mat_exx"}
            return [s.split() for s in text.splitlines() if s.strip() and s.split()[0] not in controls]
        expected = parameters
        if os.getenv("RIRS_NATIVE_SEED"):
            if extent != 4.2 or not (previous/"stdout").is_file() or "POLARON" in (previous/"stdout").read_text():
                raise ValueError("expected a native seed for the adaptive fit")
            expected = expected.replace("exx_ccp_rmesh_times 4.2", "exx_ccp_rmesh_times 1.5")
        if ((previous / "STRU").read_text() != stru
                or physical((previous / "INPUT").read_text()) != physical(expected)
                or (previous / "KPT").read_text() != (source / "KPT").read_text()):
            raise ValueError("restart input differs from the frozen checkpoint")
        parameters += f"init_chg file\ninit_exx file\nread_file_dir {snapshot}/\n"
        if not os.getenv("RIRS_MIX_OPERATOR") and not os.getenv("RIRS_VERIFY"):
            parameters += "exx_separate_loop 0\n"
    elif os.getenv("RIRS_SINGLE") == "1":
        parameters += "exx_separate_loop 0\n"
    if os.getenv("RIRS_ALIGNED") == "1":
        parameters += "mixing_beta 0.4\nmixing_beta_mag 0.4\nmixing_ndim 24\n"
    print(f"atoms={5*cells**3} nelec={40*cells**3+1} charge_e=-1 Ti1_initial_muB={mag:g} "
          f"breathing_xyz_A={shifts} centered_Ti_O_radii_A={radii}")
    if dry_run:
        print(parameters, end="")
        return
    destination = Path(destination)
    shutil.copytree(source, destination)
    (destination / "STRU").write_text(stru)
    (destination / "INPUT").write_text(parameters)


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("source", type=Path, help="cases/BaTiO3-{40,135}-dist")
    parser.add_argument("destination", type=Path, nargs="?", help="new run directory")
    parser.add_argument("--breathing", type=float, default=.09, help="radial shift in angstrom")
    parser.add_argument("--extent", type=float, default=4.2, help="exx_ccp_rmesh_times")
    parser.add_argument("--mag", type=float, default=1., help="Ti1 initial moment in Bohr magnetons")
    parser.add_argument("--max-updates", type=int, default=25, help="outer EXX update limit")
    parser.add_argument("--no-force", dest="force", action="store_false")
    parser.add_argument("--dry-run", action="store_true")
    args = parser.parse_args()
    if not args.destination and not args.dry_run:
        parser.error("provide a new run directory or --dry-run")
    try:
        populate(**vars(args))
    except (ValueError, OSError, IndexError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
