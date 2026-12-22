"""Check raw Open-SAI diagnostics from the BTO40 runs directory."""
import csv
from pathlib import Path


def rows(job, tag):
    with Path(f"probe_{job}.csv").open() as f:
        return [row[1:] for row in csv.reader(f) if row[0] == tag]


for job in (3845915, 3845964, 3846133, 3846326):
    spectra = rows(job, "SPECTRUM")
    assert len(spectra) == 1 + 2*len(rows(job, "FOURIER"))
    for label, low, high, negatives, rank in spectra[1:]:
        assert 0 < float(low) < float(high) and int(rank) == 4504
        assert int(negatives) == 0
assert float(rows(3846133,"FOURIER")[-1][4]) < float(rows(3845964,"FOURIER")[-1][4])
errors = rows(3846196,"DIAG")
sizes = []
for species in range(3):
    subset = [abs(float(e)) for _,t,_,e in errors if int(t) == species]
    sizes.append(len(subset))
    print(species,len(subset),max(subset))
assert 8*(sizes[0]+sizes[1]+3*sizes[2]) == 4504
assert len(rows(3846196,"GRID")) == 51
assert max(abs(float(e)) for _,_,_,e in errors) < 1e-6
assert int(rows(3845964,"SPECTRUM")[0][3]) == 310
assert int(rows(3846133,"SPECTRUM")[0][3]) == 16
high = rows(3846326, "FOURIER")
assert [int(r[0]) for r in high] == [80,100,120]
assert float(high[-1][2]) < 4e-9 and float(high[-1][3]) < 1e-11
blocks = rows(3846313, "ALL")
assert {(int(r[0]),int(r[1])) for r in blocks} == {(i,j) for i in range(3) for j in range(3)}
for t,mode,count,bad,i,j,peak in blocks:
    p=sizes[int(t)]
    assert int(count)==p*(351 if int(mode) else p)
    assert int(bad)==0 and float(peak)<1e-6
cell = rows(3846432, "CELL_M")
assert [int(r[0]) for r in cell] == [0,1,2]
assert all(int(bad)==0 and float(peak)<1e-6 for _,bad,peak in cell)
for job,extent in [(3847625,35.02),(3849840,42.04)]:
    v=rows(job,"CELL_V")
    assert [int(r[0]) for r in v]==[0,1,2]
    assert all(abs(float(r[1])-extent)<1e-8 for r in rows(job,"BOUNDARY"))
    peak=max(float(r[-1]) for r in v)
    assert (peak<1e-4)==(job==3849840)
