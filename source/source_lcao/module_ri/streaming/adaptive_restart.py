"""Check two spin channels at a single frozen exchange update."""
import csv
from pathlib import Path
import re
import sys


def read_stage(job, stage):
    folder = Path(f"{job}-{stage}")
    log = (folder / "OUT.ABACUS/running_scf.log").read_text()
    stdout = (folder / "stdout").read_text()
    inputs = (folder / "INPUT").read_text().splitlines()
    params = dict(line.split(maxsplit=1) for line in inputs[1:] if line.strip())
    assert params["nspin"]=="2" and params["nupdown"]=="2"
    assert float(params["scf_thr"])==1e-8 and params["exx_hybrid_step"]=="1"
    assert ("Read electron density from file:" in log)==(stage!="write")
    for channel in (1,2):
        loaded = re.search(r"Read HexxR from .*hrs%d_exx.csr" % channel,stdout+log)
        assert bool(loaded)==(stage=="both")
    step = int(stage=="write")
    bands = [{},{}]
    for line in stdout.splitlines():
        if line.startswith(f"SPIN_BAND,{step},"):
            _,_,spin,ib,energy,weight = line.split(",")
            bands[int(spin)][int(ib)] = (float(energy),float(weight))
    block = re.split(r"^\s*E_exx\s+",log,flags=re.M)
    energies = re.findall(r"^\s*E_KohnSham\s+\S+\s+(\S+)",block[step],re.M)
    residuals = re.findall(r"Electron density deviation\s*=\s+(\S+)",block[step])
    return (bands,float(energies[-1]),float(block[step+1].split()[1]),
            len(residuals),float(residuals[0]),float(residuals[-1]))


job = sys.argv[1]
source,total,exchange,*_ = read_stage(job,"write")
with open("adaptive_restart.csv","w",newline="") as f:
    out = csv.writer(f)
    out.writerow("job stage spin bands electrons total_eV mixed_exx_eV delta_total_eV delta_exx_eV max_band_eV max_occupation inner first_residual final_residual".split())
    for stage in ("write","both","charge"):
        bands,etot,exx,*stats = read_stage(job,stage)
        for spin,rows in enumerate(bands):
            assert rows and rows.keys()==source[spin].keys()
            count = sum(w for _,w in rows.values())
            assert abs(count-[161,159][spin])<1e-5
            errors = [max(abs(row[j]-source[spin][ib][j]) for ib,row in rows.items())
                      for j in (0,1)]
            out.writerow([job,stage,spin,len(rows),count,etot,exx,etot-total,exx-exchange,*errors,*stats])
