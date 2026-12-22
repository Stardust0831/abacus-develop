"""Exchange grid coordinates in memory with the rank-zero cluster fits."""
import os
import secrets
import socket
import struct
import subprocess
from pathlib import Path
import numpy as np
from scipy.optimize import minimize

def optimize(conn, atom, saved):
    def read(n):
        data=conn.recv(n,socket.MSG_WAITALL)
        if len(data)!=n:
            raise EOFError("cluster objective disconnected")
        return data
    n=struct.unpack("i",read(4))[0]
    start=np.frombuffer(read(24*n),dtype=np.float64)
    def objective(x):
        conn.sendall(struct.pack("i",1)+x.tobytes())
        value=struct.unpack("d",read(8))[0]
        return value,np.frombuffer(read(24*n),dtype=np.float64).copy()
    if atom not in saved:
        direction=np.cos(np.arange(start.size))
        direction/=np.linalg.norm(direction)
        initial,gradient=objective(start)
        eps=1e-5
        fd=(objective(start+eps*direction)[0]-objective(start-eps*direction)[0])/(2*eps)
        analytic=gradient@direction
        if not np.isclose(fd,analytic,atol=2e-6,rtol=.002):
            raise ValueError((atom,fd,analytic))
        result=minimize(objective,start,method="L-BFGS-B",jac=True,
                        bounds=list(zip(start-.25,start+.25)),
                        options={"maxiter":25,"ftol":1e-12,"gtol":1e-8})
        if not np.isfinite(result.fun) or result.fun>initial:
            raise ValueError(result.message)
        saved[atom]=result.x
        print("CLUSTER",atom,n,initial,result.fun,fd,analytic,result.nit,flush=True)
    assert start.size==saved[atom].size
    conn.sendall(struct.pack("i",0)+saved[atom].tobytes())

root=Path.cwd()
with socket.socket(socket.AF_UNIX) as server:
    key=secrets.token_hex(16)
    server.bind("\0"+key)
    server.listen(1)
    server.settimeout(5)
    saved={}
    env=dict(os.environ,RIRS_LBFGS=key,FORCE="0",STRESS="0",BINARY="build/abacus_std_gpu")
    runner=root/"source/source_lcao/module_ri/streaming/polaron.sbatch"
    for case in ("BaTiO3-40","BaTiO3-40-dist"):
        with subprocess.Popen(["bash",str(runner),env["METHOD"],case],env=env) as proc:
            for atom in ("Ba","Ti","O"):
                while True:
                    try:
                        conn,_=server.accept()
                        break
                    except socket.timeout:
                        if proc.poll() is not None:
                            raise RuntimeError("SCF exited before grid optimization")
                with conn:
                    optimize(conn,atom,saved)
            if proc.wait():
                raise RuntimeError("SCF failed")
