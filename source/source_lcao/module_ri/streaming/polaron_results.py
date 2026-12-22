"""Extract raw Gamma SCF observables and compare BTO40 derivatives."""
import csv
import re
import sys
from pathlib import Path
from math import sqrt

def write(name, header, rows):
    with open("polaron_"+name+".csv","w",newline="") as f:
        out=csv.writer(f)
        out.writerow(header.split())
        out.writerows(rows)

energies={}
forces={}
stress={}
steps=[]
ionic=[]
large={}
rows=[]
for job in sys.argv[1:]:
    for path in sorted(Path(".").glob(job+"-*/stdout")):
        case=path.parent.name
        log=path.parent/"OUT.ABACUS/running_scf.log"
        stdout=path.read_text()
        for step,part in enumerate(re.split(r"Ionic_Step:\s*\d+",stdout)[1:],1):
            for line in part.splitlines():
                if "POLARON " in line:
                    tag,*fields=line.split("POLARON ",1)[1].split()
                    if "=" in tag:
                        fields.insert(0,tag)
                        tag="exchange"
                    attrs=dict(item.split("=",1) for item in fields if "=" in item)
                    ionic.append([case,step,tag,*[attrs.get(key,"") for key in
                                  ("rank","atoms","reuse","seconds","bytes","raw_Ry")]])
        if "135-dist" in case:
            source=log if log.exists() else log.with_name("running_relax.log")
            for i,block in enumerate(source.read_text().split("#TOTAL-FORCE")[1:],1):
                values=[float(v) for line in block.splitlines()[4:139] for v in line.split()[1:]]
                assert len(values)==405
                large[case+"_"+str(i)]=values
        if not log.exists():
            continue
        data=log.read_text()
        for i,entry in enumerate(re.findall(r"POLARON spins=(\d+) seconds=(\S+) raw_Ry=(\S+)",stdout)):
            steps.append([case,i+1,*entry])
        scf=re.findall(r"^\s*GV(\d+)\s+(.*)$",stdout,re.M)
        final=re.findall(r"!FINAL_ETOT_IS\s+(\S+)",data)
        if not scf:
            continue
        if final:
            energies[case]=float(final[-1])
        outer=re.findall(r"deltaE \(eV\) from outer loop:\s+(\S+)",stdout)
        rows.append([case,final[-1] if final else "",scf[-1][0],scf[-1][1].split()[-2],
                     stdout.count("POLARON build rank=0"),stdout.count("Updating EXX"),
                     outer[-1] if outer else ""])
        if "#TOTAL-FORCE" in data:
            forces[case]={}
            for line in data.rsplit("#TOTAL-FORCE",1)[1].splitlines()[4:]:
                fields=line.split()
                if len(fields)!=4 or not re.fullmatch(r"(Ba|Ti|O)\d+",fields[0]):
                    break
                for axis,value in zip("xyz",fields[1:]):
                    forces[case][fields[0]+axis]=float(value)
        if "#TOTAL-STRESS" in data:
            stress[case]=[float(v) for line in data.rsplit("#TOTAL-STRESS",1)[1].splitlines()[4:7]
                          for v in line.split()]
write("scf","case energy_eV last_iter last_drho builds updates last_printed_outer_dE_eV",rows)
write("steps","case iteration spins seconds raw_Ry",steps)
write("ionic","case step phase rank atoms reuse seconds bytes raw_Ry",ionic)
if large:
    write("135_forces","component "+" ".join(large),([i,*row] for i,row in enumerate(zip(*large.values()))))
    if len(large)>1:
        first,second,*_=large.values()
        print("135 first-step max difference",max(abs(x-y) for x,y in zip(first,second)))
write("stress","case xx xy xz yx yy yz zx zy zz",([k,*v] for k,v in stress.items()))
ref="3840100-BaTiO3-40-dist"
fit="3840386-BaTiO3-40-dist"
assert len(forces[ref])==len(forces[fit])==120
diff=[]
for key,v in forces[fit].items():
    native=forces[ref][key]
    diff.append([key,native,v,v-native])
write("forces","component native_eV_A bilateral_eV_A error_eV_A",diff)
print("max RMS",max(abs(x[-1]) for x in diff),sqrt(sum(x[-1]**2 for x in diff)/120))
def fd(prefix,step):
    return (energies[prefix+"m"]-energies[prefix+"p"])/(2*step)
checks=[(key,forces[fit][key],fd("3840140-"+key[:-2],.001)) for key in ("Ti1x","O1z")]
checks.append(("xx_kbar",stress[fit][0],fd("3840154-strain",.0001)*1602.176634/(15.1*.529177210903)**3))
write("fd","component analytic numeric difference",([k,a,b,a-b] for k,a,b in checks))
print(checks)
