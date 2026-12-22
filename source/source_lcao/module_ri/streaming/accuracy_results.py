"""Extract exchange updates including unfinished outer iterations."""
from pathlib import Path
import csv
import re
import sys

with open("accuracy_outer.csv","w",newline="") as f:
    out=csv.writer(f)
    out.writerow("case iteration raw_Ry seconds outer_eV".split())
    for job in sys.argv[1:]:
        for path in sorted(Path(".").glob(job+"-*/stdout")):
            rows=[]
            for block in path.read_text().split("Updating EXX POLARON ")[1:]:
                fields=dict(field.split("=") for field in block.splitlines()[0].split())
                change=re.search(r"deltaE .*outer loop:\s+(\S+)",block)
                rows.append([path.parent.name,len(rows)+1,fields["raw_Ry"],fields["seconds"],
                             float(change[1]) if change else ""])
            out.writerows(rows)
            if rows:
                print(path.parent.name,min((r[-1],r[1]) for r in rows if r[-1]!=""),rows[-1])
