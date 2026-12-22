"""Audit BTO input geometry, central differences and translation support."""
import csv
import itertools
import math
from pathlib import Path

def cell(name):
    lines=(Path("cases")/name/"STRU").read_text().splitlines()
    length=float(lines[lines.index("LATTICE_CONSTANT")+1])
    start=lines.index("LATTICE_VECTORS")+1
    sides=[float(lines[start+i].split()[i])*length for i in range(3)]
    atoms=[]
    for element,width in (("Ba",27),("Ti",27),("O",13)):
        pos=lines.index(element)+3
        for line in lines[pos:pos+int(lines[pos-1])]:
            atoms.append((width,tuple(float(v)*s for v,s in zip(line.split(),sides))))
    return sides,atoms

sides,atoms=cell("BaTiO3-135-dist")
assert len(atoms)==135 and sum(w for w,_ in atoms)==2511
assert all(math.isclose(s,22.65) for s in sides)
counts={}
for t in itertools.product((-1,0,1),repeat=3):
    shift=tuple(v*s for v,s in zip(t,sides))
    pairs=orbitals=0
    for w,(x,y,z) in atoms:
        a=x+shift[0],y+shift[1],z+shift[2]
        for v,b in atoms:
            if math.dist(a,b)<20:
                pairs+=1
                orbitals+=w*v
    counts[t]=pairs,orbitals
    assert 0<=pairs<=135**2
assert all(counts[tuple(-i for i in t)]==v for t,v in counts.items())
with open("polaron_translations.csv","w",newline="") as f:
    writer=csv.writer(f)
    writer.writerow("rx ry rz atom_pairs_20bohr ao_pairs_20bohr".split())
    writer.writerows((*t,*v) for t,v in counts.items())
print("active translations",sum(p>0 for p,_ in counts.values()))
print("totals",*[sum(v) for v in zip(*counts.values())])
print("central",counts[0,0,0])

base,reference=cell("BaTiO3-40-dist")
with open("polaron_scf.csv") as f:
    energy={r["case"]:float(r["energy_eV"]) for r in csv.DictReader(f) if r["energy_eV"]}
with open("polaron_fd.csv") as f:
    fd=list(csv.DictReader(f))
errors=[]
with open("polaron_endpoints.csv","w",newline="") as f:
    writer=csv.writer(f)
    writer.writerow("component step unit Eminus_eV Eplus_eV analytic numeric error".split())
    for row,(name,index,axis,step) in zip(fd,[("Ti",8,0,.001),("O",16,2,.001),("strain",0,0,.0001)]):
        values=[]
        for sign,suffix in ((-1,"m"),(1,"p")):
            size,points=cell(name+suffix)
            strain=name=="strain"
            for i,(_,pos) in enumerate(points):
                for j,v in enumerate(pos):
                    orig=reference[i][1][j]
                    expected=orig*(1+sign*step*(j==0)) if strain else orig+sign*step/.529177210903*(i==index and j==axis)
                    assert abs(v-expected)<1e-10
                    assert round(v/3.775)==round(orig/3.775)
            if strain:
                assert math.isclose(size[0]/base[0]-1,sign*step)
            values.append(energy[("3840154-" if strain else "3840140-")+name+suffix])
        numeric=(values[0]-values[1])/(2*step)
        if strain:
            numeric*=1602.176634/(math.prod(base)*.529177210903**3)
        assert abs(numeric-float(row["numeric"]))<1e-8
        err=float(row["analytic"])-numeric
        if not strain:
            errors.append(err)
        writer.writerow([row["component"],step,"strain" if strain else "Angstrom",*values,row["analytic"],numeric,err])
print("two-force RMS",math.sqrt(sum(e*e for e in errors)/2))
