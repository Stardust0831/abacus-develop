"""Compare transferred grids, rounded grids and relaxed bilateral SCF."""
from pathlib import Path
import csv
import sys

def read(path):
    data={}
    for line in path.read_text().splitlines():
        if line.startswith(("REPLAY ","DIRECTION ","SPECTRUM ","SWEEP ")):
            key,*fields=line.split()
            row={k:float(v) for k,v in (item.split("=") for item in fields)}
            if key!="SWEEP" or row["radius"]==13:
                data[key]=row
    return data

with open("polaron_scf.csv") as f:
    e={r["case"]:float(r["energy_eV"]) for r in csv.DictReader(f) if r["energy_eV"]}
with open("accuracy_replay.csv","w",newline="") as f:
    out=csv.writer(f)
    out.writerow("case transferred_meV rounded_meV scf_meV grid_change_meV relaxation_meV cross_meV dunlap_meV fd analytic asym min_eig max_eig nneg".split())
    for case in ("BaTiO3-40","BaTiO3-40-dist"):
        data=read(Path(sys.argv[1]+"-"+case)/"stdout")
        old,new=data["SWEEP"],data["REPLAY"]
        dx,sp=data["DIRECTION"],data["SPECTRUM"]
        assert sp["info"]==0 and abs(new["trace"]-new["dunlap"])<1e-6
        olderr=(old["both"]-old["native"])*3401.42328075
        rounded=(new["both"]-new["native"])*3401.42328075
        scf=(e["3840097-"+case]-e["3837789-"+case])*1000
        out.writerow([case,olderr,rounded,scf,rounded-olderr,scf-rounded,
                      (new["cross"]-new["native"])*3401.42328075,
                      (new["dunlap"]-new["native"])*3401.42328075,
                      dx["fd"],dx["analytic"],dx["asym"],sp["min"],sp["max"],sp["negative"]])
