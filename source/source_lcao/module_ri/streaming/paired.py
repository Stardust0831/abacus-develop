"""Carry the ideal grid in memory across two independent native SCFs."""
import os
from pathlib import Path
import secrets
import shutil
import socket
import subprocess

root = Path.cwd()
key = "rirs-" + secrets.token_hex(16)
grid = bytearray()
with socket.socket(socket.AF_UNIX) as listener:
    listener.bind("\0" + key)
    listener.listen(1)
    listener.settimeout(5)
    for ideal, case in [(True, "BaTiO3-40"), (False, "BaTiO3-40-dist")]:
        folder = root / (os.environ["SLURM_JOB_ID"] + "-" + case)
        shutil.copytree(root / "cases" / case, folder)
        if "RIRS_EXTENT" in os.environ:
            with (folder / "INPUT").open("a") as f:
                f.write("\nexx_ccp_rmesh_times "+os.environ["RIRS_EXTENT"]+"\n")
        env = dict(os.environ, RIRS_GRID_SOCKET=key, ABACUS_RIRS_SCREEN="1")
        if "RIRS_RAW" in env:
            env.pop("ABACUS_RIRS_SCREEN")
            env["ABACUS_POLARON"]="bilateral"
        env.pop("RIRS_IDEAL", None)
        if ideal:
            env["RIRS_IDEAL"] = "1"
        cmd = ["mpirun", "-np", "4", "--map-by", env["MAP_OPT"],
               str(root / "build" / "abacus_std_gpu")]
        with (folder / "stdout").open("w") as log, subprocess.Popen(
            cmd, cwd=folder, env=env, stdout=log
        ) as proc:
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
            if proc.wait():
                raise RuntimeError(f"{case} failed")
        if "RIRS_RAW" in env:
            continue
        rows = [line for line in (folder / "stdout").read_text().splitlines()
                if line.startswith("SWEEP ")]
        if len(rows) != 4 or any(f"total_pts={len(grid)//24} " not in line for line in rows):
            raise ValueError("grid or sweep incomplete")
        print(*rows, sep="\n", flush=True)
