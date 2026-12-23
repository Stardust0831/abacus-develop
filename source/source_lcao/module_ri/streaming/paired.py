"""Carry the ideal grid in memory across two independent native SCFs."""
import os
from pathlib import Path
import secrets
import shutil
import socket
import subprocess
import threading


def copy_diagnostic(stream, log, window, reached):
    # Include three complete KS iterations after the last requested exchange.
    exchanges = 0
    for line in stream:
        log.write(line)
        log.flush()
        if line.startswith("POLARON spins="):
            exchanges += 1
        if exchanges == window and line.split()[:1] in (["GV3"], ["CM3"], ["EL3"]):
            reached.set()


root = Path.cwd()
system = "BaTiO3-"+os.environ.get("RIRS_NAT","40")
key = "rirs-" + secrets.token_hex(16)
grid = bytearray()
checkpoint = os.environ.get("RIRS_TEST_CASE") == "spin-restart"
stages = ["write","both","charge"] if checkpoint else ["dist"]
with socket.socket(socket.AF_UNIX) as listener:
    listener.bind("\0" + key)
    listener.listen(1)
    listener.settimeout(5)
    for stage in ["ideal"] + stages:
        ideal = stage == "ideal"
        case = system if ideal else system+"-dist"
        name = case if ideal or not checkpoint else stage
        folder = root / (os.environ["SLURM_JOB_ID"] + "-" + name)
        reference = root / "cases" / case
        if ideal and system=="BaTiO3-135" and not reference.is_dir():
            shutil.copytree(root / "cases" / (case+"-dist"), folder)
            path = folder / "STRU"
            lines = path.read_text().splitlines()
            assert lines[lines.index("ATOMIC_POSITIONS")+1]=="Direct"
            for species in ("Ba","Ti","O"):
                start = lines.index(species)+3
                for i in range(start,start+int(lines[start-1])):
                    row = lines[i].split()
                    row[:3] = [str(round(float(v)*6)/6) for v in row[:3]]
                    lines[i] = " ".join(row)
            path.write_text("\n".join(lines)+"\n")
        else:
            shutil.copytree(reference, folder)
        if not ideal and "RIRS_TEST_CASE" in os.environ:
            test=os.environ["RIRS_TEST_CASE"]
            if checkpoint:
                with (folder/"INPUT").open("a") as f:
                    f.write("\nnspin 2\nnupdown 2\nexx_hybrid_step 1\nexx_mixing_beta 0.8\n")
                    if stage=="write":
                        snapshot = folder/"OUT.ABACUS"
                        f.write("out_mat_exx 1 17\nout_app_flag 0\n")
                    else:
                        f.write(f"init_chg file\nread_file_dir {snapshot}/\n")
                        if stage=="both":
                            f.write("init_exx file\n")
            if test in ("plus","minus","translate","offplus","offminus"):
                path=folder/"STRU"
                lines=path.read_text().splitlines()
                for species in (["Ba","Ti","O"] if test=="translate" else ["Ti"]):
                    start=lines.index(species)+3
                    for i in range(start,start+(int(lines[start-1]) if test=="translate" else 1)):
                        row=lines[i].split()
                        delta={"plus":.001,"minus":-.001,"translate":.023,
                               "offplus":.001,"offminus":-.001}[test]
                        side=float(lines[lines.index("LATTICE_CONSTANT")+1])*float(lines[lines.index("LATTICE_VECTORS")+1].split()[0])
                        axes = 3 if test.startswith("off") else 1
                        for axis in range(axes):
                            row[axis]=str(float(row[axis])+delta/(axes**.5*side*.529177210903))
                        lines[i]=" ".join(row)
                path.write_text("\n".join(lines)+"\n")
            if test in ("force","translate","spin"):
                with (folder/"INPUT").open("a") as f:
                    f.write("\ncal_force 1\n")
                    if test=="spin":
                        f.write("nspin 2\nnupdown 2\n")
                        if "RIRS_SPIN_SOURCE" in os.environ:
                            snapshot = root / os.environ["RIRS_SPIN_SOURCE"] / "OUT.ABACUS"
                            for file in ("ABACUS-CHARGE-DENSITY.restart", "hrs1_exx.csr", "hrs2_exx.csr"):
                                if not (snapshot/file).is_file():
                                    raise FileNotFoundError(snapshot/file)
                            f.write(f"init_chg file\ninit_exx file\nread_file_dir {snapshot}/\n")
                            f.write("exx_separate_loop 0\nout_mat_exx 1 17\nout_app_flag 0\n")
                        if "RIRS_EXX_BETA" in os.environ:
                            f.write("exx_mixing_beta "+os.environ["RIRS_EXX_BETA"]+"\n")
        if "RIRS_EXTENT" in os.environ:
            with (folder / "INPUT").open("a") as f:
                f.write("\nexx_ccp_rmesh_times "+os.environ["RIRS_EXTENT"]+"\n")
                if not ideal and "RIRS_PAIR_FORCE" in os.environ:
                    f.write("cal_force 1\n")
        env = dict(os.environ, RIRS_GRID_SOCKET=key, ABACUS_RIRS_SCREEN="1")
        if "RIRS_RAW" in env:
            env.pop("ABACUS_RIRS_SCREEN")
            env["ABACUS_POLARON"]="bilateral"
        env.pop("RIRS_IDEAL", None)
        if ideal:
            env["RIRS_IDEAL"] = "1"
        cmd = ["mpirun", "-np", env["SLURM_NTASKS"], "--map-by", env["MAP_OPT"],
               str(root / "build" / "abacus_std_gpu")]
        window = 0 if ideal else int(env.get("KS_WINDOW", "0"))
        with (folder / "stdout").open("w") as log, subprocess.Popen(
            cmd, cwd=folder, env=env, stdout=subprocess.PIPE if window else log, text=True
        ) as proc:
            if window:
                reached = threading.Event()
                reader = threading.Thread(target=copy_diagnostic, args=(proc.stdout, log, window, reached))
                reader.start()
            while True:
                try:
                    conn, _ = listener.accept()
                    break
                except socket.timeout:
                    if proc.poll() is not None:
                        raise RuntimeError(f"{case} exited before grid transfer")
            with conn:
                if ideal:
                    while True:
                        data = conn.recv(65536)
                        if not data:
                            break
                        grid.extend(data)
                    if not grid or len(grid) % 24:
                        raise ValueError("invalid grid coordinates")
                else:
                    conn.sendall(grid)
            print(case, "offsets", len(grid) // 24, flush=True)
            if window:
                while proc.poll() is None and not reached.wait(5):
                    pass
                if reached.is_set():
                    proc.terminate()
                code = proc.wait()
                reader.join()
                if not reached.is_set():
                    raise RuntimeError(f"{case} exited before KS comparison finished")
                print("KS_WINDOW_COMPLETE", case, window, code, flush=True)
                continue
            if proc.wait():
                raise RuntimeError(f"{case} failed")
        if "RIRS_RAW" in env:
            continue
        rows = [line for line in (folder / "stdout").read_text().splitlines()
                if line.startswith("SWEEP ")]
        if len(rows) != 4 or any(f"total_pts={len(grid)//24} " not in line for line in rows):
            raise ValueError("grid or sweep incomplete")
        print(*rows, sep="\n", flush=True)
