"""Archive charged-run traces, including unconverged controls, in CSV."""
import csv
from contextlib import ExitStack
import re
import sys
from pathlib import Path

from charged_results import checked_structure, update_trace, status, table


def archive(path):
    job = path.name.split("-")[0]
    log = (path/"OUT.ABACUS/running_scf.log").read_text()
    text = (path/"stdout").read_text()
    inputs = dict(line.split(maxsplit=1) for line in (path/"INPUT").read_text().splitlines()
                  if line.strip() and len(line.split())>=2)
    steps,limit = update_trace(log,text,inputs)
    stage = "single" if inputs.get("exx_separate_loop")=="0" else "separate"
    if "init_exx" in inputs or stage=="single":
        initial = text.partition("Entering 2nd SCF" if stage=="single" else "Updating EXX")[0]
        for i,step in enumerate(re.findall(r"^ GV\d+\s+(.*)$",initial,re.M),1):
            mag,absmag,energy,change,residual,seconds = step.split()
            trace.writerow([job,"frozen" if "init_exx" in inputs else "semilocal",
                            i,residual,1,residual,abs(float(change)),mag,absmag,""])
    _,labels,ne = checked_structure(path,log)
    state = status(steps,limit,float(inputs["scf_thr"]))
    for s in steps:
        trace.writerow([job,stage]+[s.get(k,"") for k in trace_fields])
    if "!FINAL_ETOT_IS" not in log:
        systems.writerow([job,len(labels),ne,inputs["exx_ccp_rmesh_times"],inputs.get("smearing_sigma",".015"),
                          len(steps),"interrupted","","","","",""])
        return
    for row in (path/"OUT.ABACUS/eig_occ.txt").read_text().splitlines():
        if row.strip().startswith("spin="):
            spin = int(row.split()[0].split("=")[1])
        elif re.match(r"^\s*\d+\s+",row):
            band,en,f = row.split()
            bands.writerow([job,spin,band,en,f])
    moments = table(log,"Total Magnetism (uB)",labels,1)
    for label,value in moments.items():
        magnetic.writerow([job,label,value,state])
    t = [float(x) for x in re.findall(r"POLARON spins=2 seconds=(\S+)",text)]
    energy, = re.findall(r"!FINAL_ETOT_IS\s+(\S+)\s+eV",log)
    systems.writerow([job,len(labels),ne,inputs["exx_ccp_rmesh_times"],inputs.get("smearing_sigma",".015"),
                      len(steps),state,energy,sum(moments.values()),moments["Ti1"],
                      max(abs(v) for k,v in moments.items() if k.startswith("Ti") and k!="Ti1"),
                      sum(t)/len(t) if t else ""])
    if "first_step_converged"==state:
        for label,v in table(log,"#TOTAL-FORCE (eV/Angstrom)#",labels,3).items():
            forces.writerow([job,label,v])


if __name__=="__main__":
    with ExitStack() as files:
        def output(name,cols):
            out = csv.writer(files.enter_context(open(f"charged_{name}.csv","w",newline="")))
            out.writerow(cols.split())
            return out
        trace_fields = "outer first_drho inner last_drho delta_eV total_muB absolute_muB operator".split()
        trace = output("trace","job phase "+" ".join(trace_fields))
        bands = output("bands","job spin band eV occupation")
        magnetic = output("moments","job atom mulliken_muB status")
        forces = output("forces","job component eV_per_A")
        systems = output("summary","job atoms nelec extent sigma_Ry updates status eV net_muB Ti1_muB other_Ti_max_muB mean_update_s")
        for arg in sys.argv[1:]:
            archive(Path(arg))
