"""Inspect one charged BTO run or compare FIT minus NATIVE on the same inputs.

The separate EXX loop also reports success at its iteration cap. Accept a
final energy and forces only when the last hybrid update converged at its
first density evaluation. Use --progress to inspect unfinished runs.
"""
import argparse
import csv
import json
import math
from pathlib import Path
import re
from statistics import median

from charged_input import structure


def number(token):
    value = float(token)
    if not math.isfinite(value):
        raise ValueError(f"nonfinite value {token}")
    return value


def table(log, title, labels, width):
    """Read just one labelled table, retaining its physical units in the title."""
    if log.count(title) != 1:
        raise ValueError(f"expected one {title} table")
    rows = log.split(title)[1].splitlines()
    start = 2 if width == 1 else 4
    if width == 3 and rows[2].split() != ["Atoms", "Force_x", "Force_y", "Force_z"]:
        raise ValueError("unexpected force columns")
    values = {}
    for i, label in enumerate(labels, start):
        fields = rows[i].split()
        if len(fields) != width + 1 or fields[0] != label:
            raise ValueError(f"invalid {title} row for {label}")
        if width == 1:
            values[label] = number(fields[1])
        else:
            for axis, token in zip("xyz", fields[1:]):
                values[label + axis] = number(token)
    if set(rows[start + len(labels)].strip()) != {"-"}:
        raise ValueError(f"extra or truncated {title} rows")
    return values


def checked_structure(folder, log):
    text = (folder / "STRU").read_text()
    lines, rows, cells, a = structure(text)
    expected = 40 * cells**3 + 1
    if not re.search(r"^\s*nspin\s*=\s*2\s*$", log, re.M) or "E_Fermi_up" in log:
        raise ValueError("expected unconstrained collinear spin")
    for name, value in (("TOTAL ATOM NUMBER", len(rows)), ("Lattice constant (Bohr)", a),
                        ("Autoset the number of electrons", expected - 1), ("nelec now:", expected)):
        hits = re.findall(r"^\s*" + re.escape(name) + r"\s*=\s*(\S+)", log, re.M)
        if len(hits) != 1 or number(hits[0]) != value:
            raise ValueError(f"expected {name} {value} in running_scf.log")
    coords = log.split("\n DIRECT COORDINATES\n")[1].splitlines()[1:]
    for i, (label, index) in enumerate(rows.items()):
        fields = lines[index].split()
        mag = 0.
        if label == "Ti1":
            mag = number(fields[fields.index("mag") + 1])
            if mag <= 0:
                raise ValueError("missing positive Ti1 seed")
        row = coords[i].split()
        if (len(row) != 5 or row[0] != label.rstrip("0123456789")
                or abs(number(row[4]) - mag) > 5.1e-5):
            raise ValueError(f"unexpected species or initial moment for {label}")
        for x, y in zip(row[1:4], fields[:3]):
            delta = number(x) - number(y)
            if abs(delta - round(delta)) > 1e-8:
                raise ValueError(f"position mismatch for {label}")
    return text, rows, expected


def outer_steps(log, stdout):
    """Ignore semilocal initialization. Count only completed hybrid updates."""
    blocks = re.split(r"#ELEC ITER#\s+1\s*\n", log)[2:]
    changes = re.findall(r"deltaE \(eV\) from outer loop:\s+(\S+)", stdout)
    steps = []
    for block, change in zip(blocks, changes):
        residuals = re.findall(r"Electron density deviation\s*=\s*(\S+)", block)
        if not residuals:
            break
        step = dict(outer=len(steps) + 1, first_drho=number(residuals[0]), inner=len(residuals),
                    last_drho=number(residuals[-1]), delta_eV=number(change))
        for label in ("Total", "Absolute"):
            pattern = label + r" magnetism \(Bohr mag/cell\)\s*=\s*(\S+)"
            moments = re.findall(pattern, block)
            if moments:
                step[label.lower() + "_muB"] = number(moments[-1])
        steps.append(step)
    return steps


def update_trace(log, stdout, inputs):
    if inputs.get("exx_separate_loop","1") == "1":
        steps = outer_steps(log, stdout)
        markers = re.findall(r"EXCHANGE_OPERATOR (mixed|physical)", stdout)
        if markers and len(markers) < len(steps):
            raise ValueError("missing exchange operator records")
        for step,mode in zip(steps,markers):
            step["operator"] = mode
        if not markers and float(inputs.get("exx_mixing_beta",1)) == 1:
            for step in steps:
                step["operator"] = "physical"
        return steps, int(inputs["exx_hybrid_step"])
    # A second GV1 starts hybrid iterations after frozen-H or PBE initialization.
    blocks = re.split(r"^\s*GV1\s+", stdout, flags=re.M)
    if len(blocks) < 3:
        return [], int(inputs["scf_nmax"])
    if len(blocks) != 3:
        raise ValueError("unexpected extra SCF restart")
    steps = []
    for row in ("GV1 " + blocks[2]).splitlines():
        cols = row.split()
        if not cols or not re.fullmatch(r"GV\d+", cols[0]):
            continue
        if cols[0] != "GV" + str(len(steps) + 1) or len(cols) != 7:
            raise ValueError("unexpected single-loop iteration")
        drho = number(cols[5])
        steps.append(dict(outer=len(steps)+1, first_drho=drho, last_drho=drho, inner=1,
                          total_muB=number(cols[1]), absolute_muB=number(cols[2]),
                          delta_eV=abs(number(cols[4]))))
    return steps, int(inputs["scf_nmax"])


def status(steps, limit, threshold):
    if not steps:
        return "initializing"
    if len(steps) > limit:
        return "unexpected_update_count"
    if steps[-1]["inner"] == 1 and steps[-1]["first_drho"] < threshold:
        if steps[-1].get("operator") == "mixed":
            return "pending_physical_confirmation"
        return "first_step_converged"
    if len(steps) < limit:
        return "iterating"
    if len(steps) >= 10:
        # Describe the last two five-update windows without extrapolating a solution.
        improving = [median(s[k] for s in steps[-5:]) < median(s[k] for s in steps[-10:-5])
                     for k in ("first_drho", "delta_eV")]
        if not any(improving):
            return "limit_no_downward_trend"
    return "limit_unconverged"


def inspect(folder, progress):
    log = (folder / "OUT.ABACUS/running_scf.log").read_text()
    stdout = (folder / "stdout").read_text()
    inputs = {}
    for line in (folder / "INPUT").read_text().splitlines()[1:]:
        fields = line.split("#")[0].split()
        if fields:
            if fields[0] in inputs:
                raise ValueError(f"duplicate INPUT key {fields[0]}")
            inputs[fields[0]] = " ".join(fields[1:])
    if (inputs.get("nspin") != "2" or number(inputs.get("nelec_delta", "0")) != 1
            or number(inputs.get("nelec", "0")) != 0 or number(inputs.get("nupdown", "0")) != 0
            or inputs.get("exx_separate_loop", "1") not in {"0","1"}):
        raise ValueError("expected one extra electron and free spin")
    stru, labels, nelec = checked_structure(folder, log)
    steps, limit = update_trace(log, stdout, inputs)
    state = status(steps, limit, number(inputs["scf_thr"]))
    summary = dict(run=folder.name, atoms=len(labels), nelec=nelec, charge_e=-1,
                   completed_updates=len(steps), limit=limit, status=state,
                   recent=steps[-10:] if progress else steps[-1:])
    print(json.dumps(summary))
    if progress:
        return
    if (state != "first_step_converged"
            or (inputs.get("exx_separate_loop","1")=="1" and len(steps) != stdout.count("Updating EXX"))
            or ("POLARON spins=" in stdout and len(steps) != stdout.count("POLARON spins="))
            or "#SCF IS CONVERGED#" not in log):
        raise ValueError("no complete first-step-converged hybrid result")
    energy, = re.findall(r"!FINAL_ETOT_IS\s+(\S+)\s+eV", log)
    moments = table(log, "Total Magnetism (uB)", labels, 1)
    forces = {}
    if inputs.get("cal_force") == "1":
        forces = table(log, "#TOTAL-FORCE (eV/Angstrom)#", labels, 3)
    ti = {k: v for k, v in moments.items() if k.startswith("Ti")}
    peak = max(ti, key=lambda k: abs(ti[k]))
    print(json.dumps(dict(run=folder.name, energy_eV=number(energy), force_components=len(forces),
                          mulliken_muB=moments, net_muB=sum(moments.values()), largest_abs_Ti=peak,
                          max_other_Ti_abs_muB=max(abs(v) for k, v in ti.items() if k != "Ti1"))))
    kpt = (folder / "KPT").read_text().split()
    return (inputs, stru, kpt), number(energy), moments, forces, stdout


def compare(native, fit, output):
    configs = []
    for run,expected in ((native,1.5),(fit,4.2)):
        inputs,stru,kpt = run[0]
        params = inputs.copy()
        # Initialization, iteration controls and logging may differ between
        # independently converged solutions. Keep physical inputs and scf_thr.
        for key in ("read_file_dir", "init_chg", "init_exx", "exx_separate_loop", "mixing_beta",
                    "mixing_beta_mag", "mixing_ndim", "exx_hybrid_step", "out_app_flag", "out_mat_exx"):
            params.pop(key,None)
        if float(params.pop("exx_ccp_rmesh_times"))!=expected:
            raise ValueError(f"expected exx_ccp_rmesh_times {expected}")
        configs.append((params,stru,kpt))
    if configs[0]!=configs[1]:
        raise ValueError("INPUT, STRU or KPT differ between runs")
    if "POLARON spins=" in native[4] or "POLARON spins=2" not in fit[4] or "RAWBUILD" not in fit[4]:
        raise ValueError("expected native, then adaptive RI-V")
    de = fit[1] - native[1]
    print(json.dumps(dict(fit_minus_native_eV=de, mHa_per_atom=1000 * de / (27.211386 * len(fit[2])))))
    for key, i in (("mulliken_muB", 2), ("force_eV_per_A", 3)):
        if not native[i]:
            continue
        diff = {name: fit[i][name] - v for name, v in native[i].items()}
        if output:
            with (output / (key + ".csv")).open("w", newline="") as f:
                writer = csv.writer(f)
                writer.writerow(["component","native","fit","fit_minus_native"])
                for name,delta in diff.items():
                    writer.writerow([name,native[i][name],fit[i][name],delta])
        peak = max(diff, key=lambda name: abs(diff[name]))
        print(json.dumps(dict(quantity=key, components=len(diff), max_abs=abs(diff[peak]),
                              at=peak, rms=math.sqrt(sum(x*x for x in diff.values()) / len(diff)))))


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("native", type=Path, help="single run or native LibRI reference")
    parser.add_argument("fit", type=Path, nargs="?", help="adaptive RI-V run")
    parser.add_argument("--progress", action="store_true", help="show up to ten recent completed updates")
    parser.add_argument("--output", type=Path, help="existing directory for component comparisons")
    args = parser.parse_args()
    try:
        native = inspect(args.native, args.progress)
        if args.fit:
            fit = inspect(args.fit, args.progress)
            if not args.progress:
                compare(native, fit, args.output)
    except (OSError, ValueError, KeyError, IndexError) as error:
        parser.error(str(error))


if __name__ == "__main__":
    main()
