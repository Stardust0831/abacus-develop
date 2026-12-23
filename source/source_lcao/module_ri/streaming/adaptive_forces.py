"""Compare the converged Ti displacement pair and native BTO40 forces."""
import csv
import re
import sys
from pathlib import Path
from math import sqrt


def log(job):
    folder = directory(job)
    return (folder / "OUT.ABACUS/running_scf.log").read_text()


def directory(job):
    return Path(f"{job}-BaTiO3-40-dist" if job.isdigit() else job)


def forces(job):
    block = log(job).rsplit("#TOTAL-FORCE (eV/Angstrom)#", 1)[1]
    values = {}
    for line in block.splitlines()[4:]:
        row = line.split()
        if len(row)!=4 or not re.fullmatch(r"(Ba|Ti|O)\d+",row[0]):
            break
        for axis, value in zip("xyz",row[1:]):
            values[row[0]+axis] = float(value)
    assert len(values)==120
    return values


def energy(job):
    return float(re.findall(r"!FINAL_ETOT_IS\s+(\S+)",log(job))[-1])


def ti(job):
    lines = Path(f"{job}-BaTiO3-40-dist/STRU").read_text().splitlines()
    return float(lines[lines.index("Ti")+3].split()[0])*15.1*.529177210903


center, plus, minus = sys.argv[1:4]
assert abs(ti(plus)+ti(minus)-2*ti(center))<1e-12
step = (ti(plus)-ti(minus))/2
assert step>0
fd = (energy(minus)-energy(plus))/(2*step)
fit = forces(center)
print("Ti1x",fit["Ti1x"],fd,fit["Ti1x"]-fd)
with open("adaptive_fd.csv","w",newline="") as f:
    out=csv.writer(f)
    out.writerow("job step_A minus_eV plus_eV analytic FD error".split())
    out.writerow([center,step,energy(minus),energy(plus),fit["Ti1x"],fd,fit["Ti1x"]-fd])
if abs(fit["Ti1x"]-fd)>=1e-3:
    raise SystemExit("Ti1x difference exceeds gate")
native=forces("3840100")
errors=[fit[k]-native[k] for k in native]
print("native max RMS",max(map(abs,errors)),sqrt(sum(d*d for d in errors)/len(errors)))
with open("adaptive_forces.csv","w",newline="") as f:
    out=csv.writer(f)
    out.writerow("component native_eV_A fit_eV_A error_eV_A".split())
    out.writerows((k,native[k],fit[k],fit[k]-native[k]) for k in native)
if max(map(abs,errors)) > .02 or sum(d*d for d in errors)/120 > .01**2:
    raise SystemExit("Native force comparison exceeds gate")


def positions(job):
    lines = (directory(job)/"STRU").read_text().splitlines()
    assert lines[lines.index("ATOMIC_POSITIONS")+1]=="Direct"
    for element in ("Ba","Ti","O"):
        start = lines.index(element)+3
        for line in lines[start:start+int(lines[start-1])]:
            yield [float(v)*15.1*.529177210903 for v in line.split()[:3]]


if len(sys.argv)>4:
    translated = sys.argv[4]
    original, moved = list(positions(center)), list(positions(translated))
    assert len(original)==len(moved)==40
    for a,b in zip(original,moved):
        assert all(abs(y-x-d)<1e-12 for x,y,d in zip(a,b,(.023,0,0)))
    shifted = forces(translated)
    drift = [shifted[k]-fit[k] for k in fit]
    print("translation dE, force max RMS",energy(translated)-energy(center),
          max(map(abs,drift)),sqrt(sum(d*d for d in drift)/120))
    with open("adaptive_translation.csv","w",newline="") as f:
        out = csv.writer(f)
        out.writerow("component center_eV_A translated_eV_A drift_eV_A".split())
        out.writerows((k,fit[k],shifted[k],shifted[k]-fit[k]) for k in fit)
    with open("adaptive_checks.csv","w",newline="") as f:
        out = csv.writer(f)
        out.writerow("job total_eV net_x_eV_A net_y_eV_A net_z_eV_A".split())
        for job in [center,translated]+[j for j in sys.argv[5:6] if j!="-"]:
            values = forces(job)
            out.writerow([job,energy(job)]+[sum(v for k,v in values.items() if k.endswith(axis))
                                            for axis in "xyz"])


def exx(job):
    return float(re.findall(r"^\s*E_exx\s+\S+\s+(\S+)",log(job),re.M)[-1])


def checked_input(job):
    text = log(job)
    assert "#SCF IS CONVERGED#" in text, job
    assert re.search(r"FFT grid for charge/potential\s*= \[ 100, 100, 100 \]",text), job
    lines = (directory(job)/"INPUT").read_text().splitlines()
    params = dict(line.split(maxsplit=1) for line in lines[1:] if line.strip())
    assert params.pop("cal_stress","0")=="0"
    return params


if len(sys.argv)>6:
    pairs = [("adaptive",center,translated),("default","3840100",sys.argv[6])]
    if len(sys.argv)>8:
        pairs.append(("long",sys.argv[7],sys.argv[8]))
    ref = checked_input(center)
    differences = {}
    with open("adaptive_translation_energy.csv","w",newline="") as f:
        out = csv.writer(f)
        out.writerow("method original translated total0_eV total1_eV exx0_eV exx1_eV dtotal_meV dexx_meV max_eV_A RMS_eV_A residual_total_meV residual_exx_meV residual_max_eV_A residual_RMS_eV_A".split())
        for name, before, after in pairs:
            for job,coords in [(before,original),(after,moved)]:
                assert list(positions(job))==coords, job
                params = checked_input(job)
                params.setdefault("exx_ccp_rmesh_times","1.5")
                assert params==dict(ref,exx_ccp_rmesh_times="1.5" if name=="default" else "4.2"), job
            a,b = forces(before),forces(after)
            change = {k:b[k]-a[k] for k in fit}
            differences[name] = change
            de,dx = (energy(after)-energy(before))*1000,(exx(after)-exx(before))*1000
            if name=="adaptive":
                fit_e,fit_x = de,dx
            residual = {k:differences["adaptive"][k]-change[k] for k in fit}
            def stats(d):
                return max(map(abs,d.values())),sqrt(sum(x*x for x in d.values())/120)
            out.writerow([name,before,after,energy(before),energy(after),exx(before),exx(after),
                          de,dx,*stats(change),fit_e-de,fit_x-dx,*stats(residual)])
    with open("adaptive_translation_residual.csv","w",newline="") as f:
        out = csv.writer(f)
        names = list(differences)
        out.writerow(["component"]+[name+"_eV_A" for name in names]+
                     ["adaptive_minus_"+name+"_eV_A" for name in names[1:]])
        for k in fit:
            values = [differences[name][k] for name in names]
            out.writerow([k]+values+[values[0]-x for x in values[1:]])
