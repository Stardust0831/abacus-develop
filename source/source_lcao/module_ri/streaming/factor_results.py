"""Validate and tabulate the fixed-density factor scan from stdout."""
import csv
from pathlib import Path
import math

lines=Path("stdout").read_text().splitlines()
assert not any(line.strip().startswith("GV") for line in lines)
def records(tag):
    return [row[1:] for row in csv.reader(lines) if row and row[0]==tag]

for tag,header,num in [
    ("GRAM","alpha balanced min max condition",4),
    ("NORM","alpha lambda Z_F B_rel_F B_max_abs B_max_rel near_zero_count near_zero_max_abs",10)]:
    rows=records(tag)
    assert len(rows)==num
    with open(tag.lower()+".csv","w",newline="") as f:
        out=csv.writer(f)
        out.writerow(header.split())
        out.writerows(rows)
rows=records("SCAN")
keys={(int(a),float(l),float(c)) for a,l,c,*_ in rows}
assert len(rows)==40 and keys=={(a,l,c) for a in [10,12] for l in
    [1e-8,1e-7,1e-6,1e-5,1e-4] for c in [1e-10,1e-8,1e-7,1e-6]}
full=float(next(r[4] for r in rows if int(r[3])==0))
with open("scan.csv","w",newline="") as f:
    out=csv.writer(f)
    fields="direct fit cross quadratic xdx closure abs_diff rel_diff".split()
    out.writerow(["alpha","lambda","cut","dropped"]+[x+"_Ry" for x in fields[:-1]]+
                 ["rel_diff","direct_shift_Ry","fit_minus_direct_Ry"]+
                 [x+"_eV" for x in fields[:6]+["direct_shift","fit_minus_direct"]])
    for row in rows:
        vals=list(map(float,row[4:]))
        assert all(map(math.isfinite,vals))
        direct,fit,cross,quad,xdx,res,absolute,relative=vals
        assert abs(fit-direct-cross-quad)<1e-10 and abs(res)<1e-10
        assert abs(abs(xdx-fit)-absolute)<1e-12
        assert absolute<1e-10
        shifts=[direct-full,fit-direct]
        out.writerow(row+shifts+[v*13.605693 for v in vals[:6]+shifts])
print("Max absolute and relative discrepancy",max(float(r[-2]) for r in rows),
      max(float(r[-1]) for r in rows))
