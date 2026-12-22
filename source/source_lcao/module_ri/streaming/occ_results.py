"""Run inside the downloaded fixed-density job directory."""
import csv
import math
from pathlib import Path

lines = Path("stdout").read_text().splitlines()
lines += Path("../3852508-fixed/stdout").read_text().splitlines()
assert not any(line.strip().startswith("GV") for line in lines)
def rows(tag):
    return [r[1:] for r in csv.reader(lines) if r and r[0] == tag]

def write(name, header, data):
    with open(name+".csv", "w", newline="") as f:
        out = csv.writer(f)
        out.writerow(header.split())
        out.writerows(data)

with open("../3852161-fixed/norm.csv") as f:
    old = {r["alpha"]: r for r in csv.DictReader(f) if float(r["lambda"]) == 1e-8}
summary = []
points = rows("POINT")
assert len(points) == 8 and all(int(r[2]) > 0 and float(r[3])<1e-13 for r in points)
write("points", "n folded outside max_abs", points)
write("top", "alpha occ m n P atom element l exact fit delta packed_abs", rows("TOP"))
write("pairs", "alpha occ offdiag base_Ry cross_Ry quadratic_Ry shift_Ry cross_eV quadratic_eV shift_eV",
      [r+[float(v)*13.605693 for v in r[4:]] for r in rows("PAIR")])
for alpha, mode, peak, rel in rows("BNORM"):
    top = [r for r in rows("TOP") if r[:2] == [alpha, mode]]
    assert len(top)==10 and float(top[0][-1])==float(peak)
    assert all(float(a[-1])>=float(b[-1]) for a,b in zip(top,top[1:]))
    for r in top:
        assert 0<=int(r[3])<=int(r[2])<160 and 0<=int(r[4])<4504
        scale = 1 if r[2]==r[3] else math.sqrt(2)
        assert abs((float(r[9])-float(r[8]))*scale-float(r[10])*scale)<1e-12
        assert abs(abs(float(r[10]))*scale-float(r[-1]))<1e-12
    if mode=="0":
        assert abs(float(old[alpha]["B_max_abs"])-float(peak))<1e-9
        assert abs(float(old[alpha]["B_rel_F"])-float(rel))<1e-9
    parts=[r for r in rows("PAIR") if r[:2]==[alpha,mode]]
    assert {r[2] for r in parts}=={"0","1"}
    cross,quad,shift=[sum(float(r[i]) for r in parts) for i in (4,5,6)]
    assert abs(cross+quad-shift)<1e-12
    summary.append([alpha,mode,peak,rel,float(parts[0][3])+shift,cross,quad,shift,
                    cross*13.605693,quad*13.605693,shift*13.605693])
assert len(summary)==6
write("occ", "alpha occ max_packed rel_F fit_Ry cross_Ry quadratic_Ry shift_Ry cross_eV quadratic_eV shift_eV",summary)
