"""Read cluster objectives and converged two-geometry BTO40 runs."""
from pathlib import Path
import csv
import re
import sys

with open("polaron_scf.csv") as f:
    native={r["case"]:float(r["energy_eV"]) for r in csv.DictReader(f) if r["energy_eV"]}
with open("accuracy_clusters.csv","w",newline="") as c,open("accuracy_scf.csv","w",newline="") as f:
    clusters=csv.writer(c)
    clusters.writerow("job alpha lambda method element n initial optimized fd analytic iterations".split())
    scf=csv.writer(f)
    scf.writerow("job alpha lambda method ideal_eV distorted_eV ideal_mHa_atom distorted_mHa_atom difference_meV".split())
    for arg in sys.argv[1:]:
        params=arg.split(",")
        job=params[0]
        for line in Path("slurm-"+job+".out").read_text(errors="replace").splitlines():
            if line.startswith("CLUSTER "):
                clusters.writerow(params+line.split()[1:])
        energies=[]
        errors=[]
        for case in ("BaTiO3-40","BaTiO3-40-dist"):
            path=Path(job+"-"+case)
            if not path.exists():
                break
            data=(path/"stdout").read_text()
            last=re.findall(r"^\s*GV(\d+)\s+(.+)$",data,re.M)
            final=re.findall(r"!FINAL_ETOT_IS\s+(\S+)",(path/"OUT.ABACUS/running_scf.log").read_text())
            if not final or not last or int(last[-1][0])!=1 or float(last[-1][1].split()[-2])>=1e-8 or data.count("Updating EXX")>=100:
                break
            energies.append(float(final[-1]))
            errors.append(energies[-1]-native["3837789-"+case])
        if len(errors)==2:
            scf.writerow(params+energies+[v*25/27.211386 for v in errors]+[(errors[1]-errors[0])*1000])
