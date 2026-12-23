"""Check fixed-Direct xx and one-sided xy deformations against analytic stress."""
import argparse
import csv
import math
from pathlib import Path
import re

H = .0001
EV_PER_BOHR3_TO_KBAR = 10812.0309575774


def lattice(folder):
    lines = (folder/"STRU").read_text().splitlines()
    a = float(lines[lines.index("LATTICE_CONSTANT")+1])
    start = lines.index("LATTICE_VECTORS")+1
    matrix = [[a*float(x) for x in line.split()] for line in lines[start:start+3]]
    direct = lines[lines.index("ATOMIC_POSITIONS")+1:]
    if direct[0] != "Direct":
        raise ValueError("expected fixed fractional coordinates")
    return matrix, direct


def stress(log,job,raw,title="TOTAL-STRESS"):
    section = log.split("#"+title+" (kbar)#")[-1]
    values = []
    for line in section.splitlines()[:12]:
        fields = line.split()
        if len(fields)==3:
            try:
                values.extend(list(map(float,fields)))
            except ValueError:
                continue
        if len(values)==9:
            break
    if len(values)!=9 or not all(map(math.isfinite,values)):
        raise ValueError("incomplete stress tensor")
    asym = max(abs(values[i]-values[j]) for i,j in ((1,3),(2,6),(5,7)))
    raw.append([job,title,*values,asym])
    if asym>1e-3:
        raise ValueError(f"stress asymmetry {asym} kbar")
    return dict(zip(("xx","xy","xz","yy","yz","zz"),(values[i] for i in (0,1,2,4,5,8))))


def read(job,case,ref):
    folder = Path(job+("-native" if case=="native" else "-BaTiO3-40-dist"))
    log = (folder/"OUT.ABACUS/running_scf.log").read_text()
    stdout = (folder/"stdout").read_text()
    cell,coords = lattice(folder)
    expected = [v.copy() for v in ref[0]]
    if case not in ("native","center"):
        for v in expected:
            v[0] += (H if case[-1]=="p" else -H)*v["xy".index(case[1])]
    if coords != ref[1] or any(abs(x-y)>1e-11 for v,w in zip(cell,expected) for x,y in zip(v,w)):
        raise ValueError(f"{folder} unexpected strain")
    changes = re.findall(r"deltaE \(eV\) from outer loop:\s+(\S+)",stdout)
    it = re.findall(r"^\s*GV(\d+)\s+\S+\s+\S+\s+(\S+)",stdout,re.M)
    if "#SCF IS CONVERGED#" not in log or not changes or it[-1][0]!="1" or not float(it[-1][1])<1e-8:
        raise ValueError(f"{folder} incomplete hybrid SCF")
    e = float(re.findall(r"!FINAL_ETOT_IS\s+(\S+)",log)[-1])
    waves = int(re.search(r"Number of plane waves\s*=\s*(\d+)",log)[1])
    if not re.search(r"FFT grid for charge/potential\s*=\s*\[\s*100, 100, 100\s*\]",log):
        raise ValueError(f"{folder} changed FFT shape")
    offset = None
    points = None
    if case!="native":
        atom_grid = {}
        for a,n in re.findall(r"FINE atom=(\d+) start=0 points=(\d+)",stdout):
            if atom_grid.setdefault(int(a),int(n))!=int(n):
                raise ValueError("changed fine grid within SCF")
        if sorted(atom_grid)!=list(range(40)):
            raise ValueError("incomplete per-atom quadrature")
        points = sum(atom_grid.values())
        if not re.search(r"RECIPROCAL,68,658213,",stdout):
            raise ValueError(f"{job} changed reciprocal lattice index set")
        record = Path(f"slurm-{job}.out").read_text()
        offset = re.findall(r"offsets 4464 ([a-f0-9]{64})",record)
        if len(offset)!=2 or len(set(offset))!=1:
            raise ValueError(f"{job}: offset transfer mismatch")
        offset = offset[0]
    return [case,job,e,waves,len(changes),float(changes[-1]),float(it[-1][1]),points,offset],log


def main():
    parser = argparse.ArgumentParser()
    for name in ("center","xxp","xxm","xyp","xym","native"):
        parser.add_argument(name)
    args = parser.parse_args()
    ref = lattice(Path(args.center+"-BaTiO3-40-dist"))
    rows = {}
    tensors = {}
    exchange = {}
    raw = []
    for name,job in vars(args).items():
        rows[name],log = read(job,name,ref)
        if name in ("center","native"):
            tensors[name] = stress(log,job,raw)
            exchange[name] = stress(log,job,raw,"EXX      STRESS")
    with open("stress_raw.csv","w",newline="") as f:
        writer = csv.writer(f)
        writer.writerow("job contribution xx xy xz yx yy yz zx zy zz max_asymmetry_kbar".split())
        writer.writerows(raw)
    if len({r[3] for r in rows.values()})!=1 or len({r[-1] for r in rows.values() if r[-1]})!=1:
        raise ValueError("plane-wave or interpolation grids differ")
    with open("strain_scf.csv","w",newline="") as f:
        writer = csv.writer(f)
        writer.writerow("case job eV plane_waves outer delta_eV density fine_points offset_digest".split())
        writer.writerows(rows.values())
    a,b,c = ref[0]
    volume = sum(a[i]*(b[(i+1)%3]*c[(i+2)%3]-b[(i+2)%3]*c[(i+1)%3]) for i in range(3))
    with open("stress_terms.csv","w",newline="") as f:
        writer = csv.writer(f)
        writer.writerow("component fit_exx native_exx delta_exx delta_rest delta_total".split())
        for name in tensors["center"]:
            diff = tensors["center"][name]-tensors["native"][name]
            fit,ref_ex = exchange["center"][name],exchange["native"][name]
            writer.writerow([name,fit,ref_ex,fit-ref_ex,diff-(fit-ref_ex),diff])
    with open("stress.csv","w",newline="") as f:
        writer = csv.writer(f)
        writer.writerow("component analytic_kbar native_kbar difference_kbar fd_kbar analytic_minus_fd_kbar".split())
        for name,s in tensors["center"].items():
            native = tensors["native"][name]
            line = [name,s,native,s-native]
            if name in ("xx","xy"):
                fd = (rows[name+"m"][2]-rows[name+"p"][2])*EV_PER_BOHR3_TO_KBAR/(2*H*volume)
                line.extend((fd,s-fd))
            print(*line)
            writer.writerow(line+[""]*(6-len(line)))


if __name__=="__main__":
    main()
