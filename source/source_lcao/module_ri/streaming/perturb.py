"""Generate central differences in Angstrom or dimensionless strain."""
from pathlib import Path
import shutil

root = Path("cases")
base = root / "BaTiO3-40-dist"
small=root/"BTO5"
shutil.copytree(root/"BaTiO3-40",small,dirs_exist_ok=True)
header=(base/"STRU").read_text().split("LATTICE_VECTORS")[0]
(small/"STRU").write_text(header+"""LATTICE_VECTORS
1 0 0
0 1 0
0 0 1

ATOMIC_POSITIONS
Direct
Ba
0
1
0 0 0 1 1 1
Ti
0
1
0.5 0.5 0.5 1 1 1
O
0
3
0.5 0.5 0 1 1 1
0.5 0 0.5 1 1 1
0 0.5 0.5 1 1 1
""")
for mode in ("Ti","O","strain","translate","spin"):
    for sign in ((1,) if mode in ("translate","spin") else (-1,1)):
        path = root / (mode + ("p" if sign>0 else "m"))
        shutil.copytree(base,path,dirs_exist_ok=True)
        lines=(base/"STRU").read_text().splitlines()
        if mode in ("Ti","O","translate"):
            for species in ("Ba","Ti","O"):
                if mode not in (species,"translate"):
                    continue
                start=lines.index(species)+3
                for i in range(start,start+(int(lines[start-1]) if mode=="translate" else 1)):
                    row=lines[i].split()
                    axis=2 if mode=="O" else 0
                    row[axis]=str(float(row[axis])+sign*(0.023 if mode=="translate" else 0.001)/(15.1*0.529177210903))
                    lines[i]=" ".join(row)
        if mode=="strain":
            lines[lines.index("LATTICE_VECTORS")+1]=f"{2*(1+sign*0.0001)} 0 0"
        if mode=="spin":
            with (path/"INPUT").open("a") as f:
                f.write("\nnspin 2\n")
        (path/"STRU").write_text("\n".join(lines)+"\n")
