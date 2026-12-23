"""Extract complete spin-polarized outer steps, including interrupted runs."""
import csv
import re
import sys
from pathlib import Path


cases = [Path(case) for case in sys.argv[1:]]
direct = {case for case in cases if re.search(r"^exx_separate_loop\s+0\s*$",
                                              (case/"INPUT").read_text(),re.M)}


def spin_rows(folder):
    log = (folder / "OUT.ABACUS/running_scf.log").read_text()
    stdout = (folder / "stdout").read_text()
    assert re.search(r"nspin\s*= 2\s", log)
    assert re.search(r"Autoset the number of electrons\s*= 320\s", log)
    delta = re.findall(r"deltaE \(eV\) from outer loop:\s+(\S+)", stdout)
    euler = [float(x) for x in re.findall(r"^EULER (\S+)",stdout,re.M)]
    times = re.findall(r"POLARON spins=2 seconds=(\S+) raw_Ry=(\S+)",stdout)
    rows = []
    values = {}
    for line in log.splitlines():
        parts = line.split()
        if not parts:
            continue
        if "magnetism (Bohr mag/cell)" in line:
            values[parts[0]] = float(parts[-1])
        if "Electron density deviation" in line:
            values["residual"] = float(parts[-1])
            values.setdefault("first_residual", values["residual"])
            values["inner"] = values.get("inner",0)+1
        if parts[0] in ("E_KohnSham","E_exx","E_Fermi_up","E_Fermi_dw","E_gap_up(k)","E_gap_dw(k)"):
            values[parts[0]] = float(parts[2])
            if parts[0]=="E_gap_dw(k)" and "E_exx" in values:
                rows.append(values)
                values = {}
    # The first complete block is the semilocal initialization.
    assert rows[0]["E_exx"]==0 and len(rows)>len(delta)
    for step, diff in enumerate(delta,1):
        v = rows[step]
        assert abs(v["Total"]-2)<1e-5 and v["E_Fermi_up"]!=v["E_Fermi_dw"]
        elapsed,raw = times[step-1]
        assert abs(.25*float(raw)*13.605693-v["E_exx"])<.001
        yield [folder.name,step,float(diff),v["E_KohnSham"],v["E_exx"],v["Total"],
               v["Absolute"],v["E_Fermi_up"],v["E_Fermi_dw"],v["E_gap_up(k)"],
               v["E_gap_dw(k)"],v["inner"],v["residual"],elapsed,*euler[2*step-2:2*step],
               v["first_residual"],"density_converged" if v["inner"]==1 and v["first_residual"]<1e-8
               else "iteration_limit" if step==100 else "iterating"]


with open("adaptive_spin.csv","w",newline="") as out:
    writer = csv.writer(out)
    writer.writerow("case outer delta_eV free_energy_eV mixed_exx_eV moment_muB absolute_muB fermi_up_eV fermi_down_eV gap_up_eV gap_down_eV inner_steps inner_residual update_seconds euler_up_Ry euler_down_Ry first_residual outer_status".split())
    for case in cases:
        if case not in direct:
            writer.writerows(spin_rows(case))


def bands(folder):
    blocks = {}
    for line in (folder / "stdout").read_text().splitlines():
        if "SPIN_BAND," not in line:
            continue
        step,channel,band,energy,weight = line.split("SPIN_BAND,",1)[1].split(",")
        blocks.setdefault((int(step),int(channel)),[]).append((int(band),float(energy),float(weight)))
    for (step,channel),rows in sorted(blocks.items()):
        count = sum(row[2] for row in rows)
        assert abs(count-[161,159][channel])<1e-5, (step,channel,count)
        for band,energy,occupation in rows:
            yield folder.name,step,channel,count,band,energy,occupation


with open("adaptive_spin_bands.csv","w",newline="") as out:
    writer = csv.writer(out)
    writer.writerow("case outer spin electrons band eigenvalue_eV occupancy".split())
    for case in cases:
        writer.writerows(bands(case))


def direct_rows(folder):
    log = (folder/"OUT.ABACUS/running_scf.log").read_text()
    stdout = (folder/"stdout").read_text()
    source = re.search(r"^read_file_dir\s+(\S+)",(folder/"INPUT").read_text(),re.M)[1]
    for filename in ("ABACUS-CHARGE-DENSITY.restart","hrs1_exx.csr","hrs2_exx.csr"):
        assert source+filename in log
    updates = re.findall(r"POLARON spins=2 seconds=(\S+) raw_Ry=(\S+)",stdout)
    euler = [float(x) for x in re.findall(r"^EULER (\S+)",stdout,re.M)]
    blocks = re.split(r"#ELEC ITER#\s+1\s*\n",log)
    for phase,block in enumerate(blocks[1:]):
        assert phase<2
        values = {}
        index = 0
        for line in block.splitlines():
            fields = line.split()
            if not fields:
                continue
            if "magnetism (Bohr mag/cell)" in line:
                values[fields[0]] = float(fields[-1])
            if "Electron density deviation" in line:
                values["residual"] = float(fields[-1])
            if fields[0] in ("E_KohnSham","E_gap_up(k)","E_gap_dw(k)"):
                values[fields[0]] = float(fields[2])
            if fields[0]=="E_gap_dw(k)":
                index += 1
                elapsed,raw = updates[index-1] if phase else ("","")
                check = euler[2*index-2:2*index] if phase else ["",""]
                assert len(check)==2
                yield [folder.name,"direct" if phase else "loaded",index,values["residual"],
                       values["E_KohnSham"],values["Total"],values["Absolute"],
                       values["E_gap_up(k)"],values["E_gap_dw(k)"],elapsed,raw,*check]
                values = {}


if direct:
    with open("adaptive_spin_direct.csv","w",newline="") as out:
        writer = csv.writer(out)
        writer.writerow("case phase step residual free_energy_eV moment_muB absolute_muB gap_up_eV gap_down_eV update_seconds raw_exx_Ry euler_up_Ry euler_down_Ry".split())
        for case in sorted(direct):
            writer.writerows(direct_rows(case))
