"""Process the four-rank BTO production runs in a directory of archived logs."""
import argparse
import csv
from collections import Counter
from pathlib import Path
import re
from statistics import fmean
from math import isclose, sqrt
from bto_force_symmetry import read_scf, read_stru, symmetry_errors


def load(job, count, dist):
    root = Path(f"{job}-BaTiO3-{count}"+("-dist" if dist else ""))
    text = (root/"OUT.ABACUS/running_scf.log").read_text()
    stdout = (root/"stdout").read_text()
    if "#SCF IS CONVERGED#" not in text:
        raise ValueError(f"{root} is not converged")
    energy = float(re.findall(r"!FINAL_ETOT_IS\s+(\S+)",text)[-1])
    return energy,text,stdout


def forces(text, count):
    block = text.split("#TOTAL-FORCE (eV/Angstrom)#")[-1]
    f = {}
    for line in block.splitlines()[4:]:
        row = line.split()
        if len(row)!=4 or not re.fullmatch(r"(Ba|Ti|O)\d+",row[0]):
            break
        for axis,value in zip("xyz",row[1:]):
            f[row[0]+axis] = float(value)
    if len(f)!=3*count:
        raise ValueError("incomplete force table")
    return f


def updates(stdout):
    return [float(x) for x in re.findall(r"POLARON spins=1 seconds=([\d.]+)",stdout)]


def convergence(job,dist,stdout):
    times = updates(stdout)
    outer = re.findall(r"deltaE \(eV\) from outer loop:\s+(\S+)",stdout)
    if not outer or len(outer)!=len(times):
        raise ValueError((job,dist,len(outer),len(times)))
    last = stdout.split("deltaE (eV) from outer loop:")[-2]
    cycles = re.findall(r"^\s*GV(\d+)\s+\S+\s+\S+\s+(\S+)",last,re.M)
    if not cycles or cycles[-1][0]!="1" or not float(cycles[-1][1])<1e-8:
        raise ValueError((job,dist,cycles[-1:]))
    return times,outer,float(cycles[-1][1])


def check_fd(center,plus,minus):
    grid = next(case.split(",")[1] for case in args.cases if case.split(",")[0]==center)
    ref = read_stru(Path(f"{center}-BaTiO3-135-dist/STRU"))
    scale = ref["lat"]["const"]*ref["lat"]["vec"][0][0]*.529177210903
    _,log,_ = load(center,135,True)
    total = forces(log,135)
    projected = sum(total["Ti1"+axis] for axis in "xyz")/sqrt(3)
    energies = []
    for job,sign in ((plus,1),(minus,-1)):
        geom = read_stru(Path(f"{job}-BaTiO3-135-dist/STRU"))
        if str(geom["lat"])!=str(ref["lat"]):
            raise ValueError("finite difference cell differs")
        for src,dst in zip(ref["species"],geom["species"],strict=True):
            if src["symbol"]!=dst["symbol"]:
                raise ValueError("finite difference species differs")
            for j,(a,b) in enumerate(zip(src["atom"],dst["atom"],strict=True)):
                expected = sign*.001/sqrt(3) if src["symbol"]=="Ti" and j==0 else 0.
                for x,y in zip(a["coord"],b["coord"],strict=True):
                    if not isclose((y-x)*scale,expected,abs_tol=1e-10):
                        raise ValueError("unexpected displacement")
        e,_,out = load(job,135,True)
        times,outer,_ = convergence(job,True,out)
        coverage(job,grid,135,True,out,len(times),force=False)
        for step,t in enumerate(times):
            steps.writerow([job,grid,135,1,step+1,t,outer[step]])
        energies.append(e)
    fd = (energies[1]-energies[0])/.002
    print("Ti1 [111]",projected,fd,projected-fd)
    return [center,plus,minus,.001,*energies,projected,fd,projected-fd]


def coverage(job,grid,count,dist,stdout,nsteps,force=None):
    if force is None:
        force = dist
    counts = Counter()
    owners = re.findall(r"FIT_OWNER,(\d+),(\d+),(\d+)",stdout)
    if owners and sorted(owners)!=[(str(i),"1",str(int(i==0))) for i in range(4)]:
        raise ValueError((job,dist,"unexpected global fit ownership",owners))
    comparison = re.findall(r"SUPPORT_CHECK,([^\s]+)",stdout)
    for record in comparison:
        support.writerow([job,grid,count,int(dist),*record.split(",")])
    for match in re.finditer(r"RIRS_IO,(\w+),(\d+),([\d.e+-]+),(\d+)",stdout):
        phase,rank,seconds,written = match.groups()
        counts[phase,int(rank)] += 1
        io.writerow([job,grid,count,int(dist),phase,rank,counts[phase,int(rank)],seconds,written])
    if counts:
        expected = {"exchange":nsteps, "grid":nsteps+len(comparison)+int(force),
                    "reverse_grid":nsteps+len(comparison)+int(force)}
        if force:
            expected.update(force=1,ionic_grid=1)
        if counts!={(phase,r):amount for phase,amount in expected.items() for r in range(4)}:
            raise ValueError((job,dist,"incomplete rank or phase",counts))
    selected = re.findall(r"SUPPORT,(\d+),(\d+),(\d+)",stdout)
    if selected:
        for rank in range(4):
            values = [(int(active),int(all_ao)) for r,active,all_ao in selected if int(r)==rank]
            if len(values)!=2*nsteps+3*int(force):
                raise ValueError((job,dist,"incomplete support trace",rank))
            keep,total = map(sum,zip(*values))
            columns.writerow([job,grid,count,int(dist),rank,keep,total,keep/total])
    screened = re.findall(r"AUX_COVERAGE,(\w+),(\d+),(\d+),(\d+),(\d+),(\d+)",stdout)
    if owners or screened:
        for rank in range(4):
            for phase,amount in (("grid",nsteps+int(force)),("reverse_grid",nsteps+int(force)),
                                 ("ionic_grid",int(force))):
                if not amount:
                    continue
                rows = [[int(x) for x in record] for name,r,*record in screened
                        if name==phase and int(r)==rank]
                if len(rows)!=amount:
                    raise ValueError((job,phase,rank,"incomplete auxiliary trace"))
                kept,all_aux,images,all_images = map(sum,zip(*rows))
                auxiliary.writerow([job,grid,count,int(dist),phase,rank,kept,all_aux,kept/all_aux,
                                    images,all_images,images/all_images])
    return len(comparison)


def summary(job, grid, count):
    rows = []
    for dist in ([True] if count==135 else [False,True]):
        energy,log,stdout = load(job,count,dist)
        times,outer,density = convergence(job,dist,stdout)
        checks = coverage(job,grid,count,dist,stdout,len(times))
        baseline = updates(load("3853790",40,dist)[2])
        mean = fmean(times)
        warm = fmean(times[1:])
        speed = fmean(baseline)/mean if count==40 else ""
        speed_warm = fmean(baseline[1:])/warm if count==40 else ""
        native = load("3837789",40,dist)[0] if count==40 else None
        delta = (energy-native)*1000 if native is not None else None
        rows.append([job,grid,count,int(dist),energy,delta,len(times),float(outer[-1]),
                     density,mean,warm,speed,speed_warm,checks])
        print(rows[-1])
        for step,t in enumerate(times):
            steps.writerow([job,grid,count,int(dist),step+1,t,outer[step]])
    stru = read_stru(Path(f"{job}-BaTiO3-{count}-dist/STRU"))
    sym.writerow([job,grid,count,*symmetry_errors(*read_scf(stru,log))])
    calculated = forces(log,count)
    native = forces(load("3840100",40,True)[1],40) if count==40 else {}
    for component,x in calculated.items():
        components.writerow([job,component,x,native.get(component,""),x-native[component] if native else ""])
    if native:
        errors = [calculated[k]-native[k] for k in native]
        change = rows[1][5]-rows[0][5]
        maximum = max(map(abs,errors))
        rms = sqrt(fmean(x*x for x in errors))
        print("change_meV max RMS",change,maximum,rms)
        rows[1].extend([change,maximum,rms])
    results.writerows(r+[""]*(17-len(r)) for r in rows)


if __name__=="__main__":
    parser = argparse.ArgumentParser()
    parser.add_argument("cases",nargs="+",help="job,grid,nat")
    parser.add_argument("--fd",nargs=3,metavar=("CENTER","PLUS","MINUS"))
    args = parser.parse_args()
    from contextlib import ExitStack
    with ExitStack() as files:
        def table(name,header):
            writer = csv.writer(files.enter_context(open("production_"+name+".csv","w",newline="")))
            writer.writerow(header.split())
            return writer
        results = table("scf","job grid atoms distorted eV error_meV steps last_delta_eV first_density mean_s warm_s speedup warm_speedup extra_dense_checks change_error_meV force_max force_rms")
        components = table("forces","job component force_eV_A native_eV_A delta_eV_A")
        steps = table("steps","job grid atoms distorted step s outer_delta_eV")
        io = table("io","job grid atoms distorted phase rank occurrence s write_bytes")
        sym = table("symmetry","job grid atoms rms_eV_A max_eV_A spread_eV_A")
        columns = table("columns","job grid atoms distorted rank active total fraction")
        auxiliary = table("auxiliary","job grid atoms distorted phase rank columns total_columns column_fraction images total_images image_fraction")
        support = table("support","job grid atoms distorted dense_Ry compact_Ry difference_Ry max_h")
        for case in args.cases:
            job,grid,count = case.split(",")
            summary(job,grid,int(count))
        if args.fd:
            table("fd","center plus minus step_A plus_eV minus_eV analytic_eV_A numerical_eV_A difference_eV_A").writerow(check_fd(*args.fd))
