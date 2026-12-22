"""Run from the raw BTO40 log directory."""
import csv
import math
import re
import sys
from pathlib import Path

# Two periodic images folded independently on each leg.
x=[1.,-2.,.5]
images=[[.1,.3,-.7],[.2,-.8,.1]]
y=list(map(sum,zip(*images)))
explicit=sum(x[i]*x[j]*a[i]*b[j] for i in range(3) for j in range(3)
             for a in images for b in images)
packed=sum((2 if i!=j else 1)*x[i]*x[j]*y[i]*y[j] for i in range(3) for j in range(i+1))
assert math.isclose(explicit,packed) and math.isclose(explicit,sum(a*b for a,b in zip(x,y))**2)
assert not math.isclose(explicit,sum(sum(a*b for a,b in zip(x,row))**2 for row in images))

jobs=[(3845554,"II",10),(3845667,"I",10),(3845668,"I",12),(3845669,"II",12)]
prefix="raw3c"
if len(sys.argv)>1:
    prefix="fine"
    jobs=[(int(j),mode,int(alpha)) for j,mode,alpha in
          (arg.split(",") for arg in sys.argv[1:])]
    if all(mode=="II" for _,mode,_ in jobs):
        prefix="screened"
    if all(mode=="adaptive" for _,mode,_ in jobs):
        prefix="adaptive"
with open(prefix+"_scf.csv","w",newline="") as f,open(prefix+"_steps.csv","w",newline="") as g:
    out,steps=csv.writer(f),csv.writer(g)
    out.writerow("job mode alpha case build_s mean_update_s min_minus_H max_neg energy_eV error_mHa_atom V_min V_max V_drop M_min M_max M_drop".split())
    steps.writerow("job case step min_minus_H neg seconds raw_Ry outer_eV drho euler".split())
    for job,mode,alpha in jobs:
        for name,ref in [("BaTiO3-40",-28663.36790575735),("BaTiO3-40-dist",-28662.6086992875)]:
            path=Path(f"{job}-{name}")
            if not path.exists():
                continue
            data=(path/"stdout").read_text()
            if prefix!="raw3c":
                samples=re.findall(r"FINE atom=(\d+) start=(\d+) points=\d+ err=(\S+)",data)
                assert {(int(a),int(k)) for a,k,_ in samples}=={(a,k) for a in range(40) for k in (0,163840)}
                assert max(float(e) for _,_,e in samples)<1e-8
            spec=re.findall(r"RAWH min=(\S+) neg=(\d+)",data)
            updates=re.findall(r"POLARON spins=1 seconds=(\S+) raw_Ry=(\S+)",data)
            for i,(a,b,block) in enumerate(zip(spec,updates,data.split("RAWH min=")[1:])):
                delta=re.findall(r"deltaE .*outer loop:\s+(\S+)",block)
                gv=re.findall(r"^\s*GV\d+\s+(.+)$",block,re.M)
                euler=re.findall(r"EULER (\S+)",block)
                steps.writerow([job,name,i+1,*a,*b,delta[-1] if delta else "",
                                gv[-1].split()[-2] if gv else "", euler[0] if euler else ""])
            if not updates:
                continue
            metrics=re.findall(r"METRIC [VM] min=(\S+) max=(\S+) dropped=(\d+)",data)
            if prefix=="adaptive":
                metrics=[[""]*3,[""]*3]
                assert len(spec)==len(updates)
            elif prefix!="raw3c":
                assert len(metrics)==2 and all(float(t[0])>0 and int(t[2])==0 for t in metrics)
                assert len(spec)==len(updates)
            times=re.findall(r"RAWBUILD rank=\d seconds=(\S+)",data)
            log=(path/"OUT.ABACUS/running_scf.log").read_text()
            energy=re.findall(r"!FINAL_ETOT_IS\s+(\S+)",log)
            last=re.findall(r"^\s*GV(\d+)\s+(.+)$",data,re.M)
            good=energy and len(updates)<100 and last[-1][0]=="1" and float(last[-1][1].split()[-2])<1e-8
            out.writerow([job,mode,alpha,name,max(map(float,times)),sum(float(t) for t,_ in updates)/len(updates),
                          min(float(e) for e,_ in spec),max(int(k) for _,k in spec),
                          energy[-1] if good else "",(float(energy[-1])-ref)*25/27.211386 if good else "",
                          *metrics[0],*metrics[1]])
