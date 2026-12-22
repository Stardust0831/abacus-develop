"""Check ideal BTO40 first-density diagnostics from the job directory."""
import csv
from pathlib import Path

lines=Path("stdout").read_text().splitlines()
data=[line.split() for line in lines if line.startswith("FIXED ")]
assert [row[1] for row in data]==["native","residual","V","SVS","RS10","RS12"]
assert Path("Dspin.bin").stat().st_size==8*744**2
assert Path("Cocc.bin").stat().st_size==8*744*160
_,_,res,_,orth,_,ne=data[1]
assert float(res)<1e-6 and float(orth)<1e-6 and abs(float(ne)-320)<1e-5
energies={row[1]:float(row[2]) for row in data if len(row)==3}
with open("pbe_fixed.csv","w",newline="") as f:
    out=csv.writer(f)
    out.writerow("method raw_Ry mixed_Ry mixed_mHa_atom vs_native_eV vs_native_mHa_atom vs_V_eV".split())
    for key,val in energies.items():
        diff=(val-energies["native"])*.25
        out.writerow([key,val,val*.25,val*.25*12.5,diff*13.605693,diff*12.5,
                      (val-energies["V"])*.25*13.605693])
