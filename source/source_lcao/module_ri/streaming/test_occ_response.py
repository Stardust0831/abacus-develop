"""Directional check for the density dependence of the occupied fit."""
import numpy as np

rng = np.random.default_rng(3851724)
x = rng.normal(size=(5, 7))
phi = rng.normal(size=(19, 7))
potential = rng.normal(size=(19, 4))
c = np.linalg.qr(rng.normal(size=(7, 3)))[0]
dc = (np.eye(7)-c@c.T)@rng.normal(size=c.shape)
d = c@c.T
dd = dc@c.T+c@dc.T

def system(d):
    a, b = x@d@x.T, x@d@phi.T
    return a*a+1e-8*np.diag(np.diag(a)**2), (b*b)@potential, a

def energy(d, fixed=None):
    g, y, a = system(d)
    z = np.linalg.solve(g,y) if fixed is None else fixed
    return -0.5*np.sum((a*a@z)*z)

g, y, a = system(d)
z = np.linalg.solve(g,y)
dg = 2*a*(x@dd@x.T)
dy = (2*(x@d@phi.T)*(x@dd@phi.T))@potential
dz = np.linalg.solve(g,dy-(dg+1e-8*np.diag(np.diag(dg)))@z)
frozen = -0.5*np.sum((dg@z)*z)
adapted = frozen-np.sum((a*a@z)*dz)
for fixed, ref in [(z,frozen),(None,adapted)]:
    h = 1e-6
    fd = (energy(d+h*dd,fixed)-energy(d-h*dd,fixed))/(2*h)
    print(ref,fd,abs(ref-fd))
    assert np.isclose(fd,ref,rtol=1e-7,atol=1e-7)
assert abs(adapted-frozen)>1e-2
