import sys, numpy as np
d = np.fromfile(sys.argv[1], dtype=np.uint8)
n = int(np.frombuffer(d[80:84].tobytes(), np.uint32)[0])
rec = np.dtype([('n','<f4',3),('v','<f4',(3,3)),('a','<u2')])
t = np.frombuffer(d[84:84+n*50].tobytes(), rec)
v = t['v'].reshape(-1,3)
print('tris', n, 'min', v.min(0), 'max', v.max(0))
# kaynak: köşeleri kaynakla, bağlı bileşenler
q = np.round(v/1e-4).astype(np.int64)
_, inv = np.unique(q, axis=0, return_inverse=True)
inv = inv.reshape(-1,3)
nv = inv.max()+1
par = np.arange(nv)
def find(x):
    while par[x]!=x:
        par[x]=par[par[x]]; x=par[x]
    return x
# vektörel birleşim: tekrarlı etiket yayma
lab = np.arange(nv)
e = np.concatenate([inv[:,[0,1]], inv[:,[1,2]]])
for it in range(200):
    m = np.minimum(lab[e[:,0]], lab[e[:,1]])
    old = lab.copy()
    np.minimum.at(lab, e[:,0], m); np.minimum.at(lab, e[:,1], m)
    lab = lab[lab]
    if (lab==old).all(): break
tl = lab[inv[:,0]]
u, cnt = np.unique(tl, return_counts=True)
print('components', len(u), 'iters', it)
order = np.argsort(-cnt)
for k in order[:40]:
    sel = tl==u[k]; p = t['v'][sel].reshape(-1,3)
    print(cnt[k], np.round(p.min(0),2), np.round(p.max(0),2))
np.save(sys.argv[2], tl)
