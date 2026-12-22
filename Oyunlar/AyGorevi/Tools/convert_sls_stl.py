# CSA/NASA SLS STL -> parça başına glb (kalkış sahnesinin varlık merkezlerine göre, metre, +Y yukarı).
# Seyreltme: köşe kümeleme (Rossignac & Borrel 1993), normal kovasıyla kenar koruyan köşe bölme.
import sys, json, struct, numpy as np
stl, labp, outdir = sys.argv[1], sys.argv[2], sys.argv[3]
d = np.fromfile(stl, dtype=np.uint8)
n = int(np.frombuffer(d[80:84].tobytes(), np.uint32)[0])
rec = np.dtype([('n','<f4',3),('v','<f4',(3,3)),('a','<u2')])
T = np.frombuffer(d[84:84+n*50].tobytes(), rec)['v'].astype(np.float64)
lab = np.load(labp)
S, Y0, CX, XB = 98.1/19.98, -4.37, -0.4725, 1.2925
P = np.empty_like(T)
P[...,0] = (T[...,0]-CX)*S; P[...,1] = (T[...,1]-Y0)*S; P[...,2] = T[...,2]*S
# bileşen merkezi x: yan roketler
u, inv = np.unique(lab, return_inverse=True)
cxs = np.zeros(len(u)); cnt = np.bincount(inv)
np.add.at(cxs, inv, P[:,:,0].mean(1)); cxs /= cnt
compx = cxs[inv]
side = XB*S
h = P[:,:,1].mean(1)
part = np.full(n, -1)
part[np.abs(compx-side) < 3.0] = 0     # SRB sağ (+x)
part[np.abs(compx+side) < 3.0] = 1     # SRB sol (−x)
rest = part < 0
part[rest & (h < 64.65)] = 2           # çekirdek
part[rest & (h >= 64.65) & (h < 78.3)] = 3  # ICPS + LVSA
part[rest & (h >= 78.3) & (h < 82.3)] = 4   # Orion (SM)
part[rest & (h >= 82.3)] = 5           # LAS
# Orion mürettebat modülü: baskı modelinde kaçış kulesi örtüsünün (BPC) içinde yok; kule atılınca görünsün diye kesik koni
# eklenir (taban çapı 5,02 m, yükseklik 3,3 m; NASA Orion Reference Guide). Servis modülünün üstüne, 82,3 m'den.
K = 64; ang = np.linspace(0, 2*np.pi, K+1)
r0, r1, h0, h1 = 2.51, 0.95, 82.3, 85.6
cone = []
for i in range(K):
    a0, a1 = ang[i], ang[i+1]
    p00 = [r0*np.cos(a0), h0, r0*np.sin(a0)]; p01 = [r0*np.cos(a1), h0, r0*np.sin(a1)]
    p10 = [r1*np.cos(a0), h1, r1*np.sin(a0)]; p11 = [r1*np.cos(a1), h1, r1*np.sin(a1)]
    cone += [[p00, p10, p01], [p01, p10, p11], [[0, h1, 0], p11, p10], [[0, h0, 0], p00, p01]]
cone = np.array(cone)
P = np.concatenate([P, cone]); part = np.concatenate([part, np.full(len(cone), 4)]); h = np.concatenate([h, cone[:,:,1].mean(1)])
n = len(P)
names = ["SLS_SRB_sag", "SLS_SRB_sol", "SLS_cekirdek", "SLS_ICPS", "SLS_Orion", "SLS_LAS"]
centers = [(side,27.0), (-side,27.0), (0,32.3), (0,71.45), (0,80.3), (0,90.2)]
def lin(c): return [((x/12.92) if x <= 0.04045 else ((x+0.055)/1.055)**2.4) for x in c]
# malzemeler: ad, sRGB renk, metallik, pürüzlülük
MAT = {"foam": ("Yalıtım köpüğü", lin([0.86,0.47,0.18]), 0.0, 0.85), "white": ("Beyaz boya", lin([0.92,0.92,0.90]), 0.0, 0.55),
       "grey": ("Motor bölümü", lin([0.62,0.62,0.62]), 0.0, 0.6), "nozzle": ("Lüle", lin([0.25,0.24,0.23]), 0.8, 0.4)}
def material_of(p, hh, cx):
    m = np.full(len(hh), "white", dtype=object)
    if p == 2:
        m[:] = "foam"; m[hh < 6.5] = "grey"; m[hh < 3.2] = "nozzle"
    if p in (0,1): m[hh < 1.5] = "nozzle"
    return m
cell = 0.03
for p in range(6):
    sel = part == p
    tri = P[sel]
    if len(tri) == 0: continue
    fn = np.cross(tri[:,1]-tri[:,0], tri[:,2]-tri[:,0]); area = np.linalg.norm(fn, axis=1)
    ok = area > 1e-12; tri, fn, area = tri[ok], fn[ok], area[ok]
    nu = fn/area[:,None]
    q = np.floor(tri.reshape(-1,3)/cell).astype(np.int64)
    _, cid = np.unique(q, axis=0, return_inverse=True); cid = cid.reshape(-1,3)
    keep = (cid[:,0]!=cid[:,1]) & (cid[:,1]!=cid[:,2]) & (cid[:,0]!=cid[:,2])
    tri, nu, area, cid = tri[keep], nu[keep], area[keep], cid[keep]
    nc = cid.max()+1
    cpos = np.zeros((nc,3)); ccnt = np.zeros(nc)
    np.add.at(cpos, cid.ravel(), tri.reshape(-1,3)); np.add.at(ccnt, cid.ravel(), 1); cpos /= ccnt[:,None]
    nb = np.round(nu*1.6).astype(np.int64)                     # normal kovası (~35°)
    key = np.stack([cid, np.repeat(nb[:,None,0],3,1), np.repeat(nb[:,None,1],3,1), np.repeat(nb[:,None,2],3,1)], -1).reshape(-1,4)
    _, vid = np.unique(key, axis=0, return_inverse=True); vid = vid.reshape(-1,3)
    nvx = vid.max()+1
    vn = np.zeros((nvx,3)); np.add.at(vn, vid.ravel(), np.repeat(nu*area[:,None],3,0))
    vn /= np.maximum(np.linalg.norm(vn,axis=1),1e-20)[:,None]
    vp = np.zeros((nvx,3)); vp[vid.ravel()] = cpos[cid.ravel()]
    # yinelenen üçgenleri at
    srt = np.sort(vid,1); _, first = np.unique(srt, axis=0, return_index=True); first.sort()
    vid, tri = vid[first], tri[first]
    cx0, cy0 = centers[p]
    vp = vp - np.array([cx0, cy0, 0.0])
    mats = material_of(p, tri[:,:,1].mean(1), None)
    # glb
    buf = bytearray(); views=[]; accs=[]; prims=[]; gmats=[]
    def add(arr, target, comp, typ, mn=None, mx=None):
        off = len(buf); b = arr.tobytes(); buf.extend(b)
        while len(buf)%4: buf.append(0)
        views.append({"buffer":0,"byteOffset":off,"byteLength":len(b),"target":target})
        a = {"bufferView":len(views)-1,"componentType":comp,"count":len(arr),"type":typ}
        if mn is not None: a["min"]=mn; a["max"]=mx
        accs.append(a); return len(accs)-1
    ip = add(vp.astype(np.float32), 34962, 5126, "VEC3", vp.min(0).tolist(), vp.max(0).tolist())
    inn = add(vn.astype(np.float32), 34962, 5126, "VEC3")
    for mk in ["foam","white","grey","nozzle"]:
        s = mats == mk
        if not s.any(): continue
        name, col, met, rough = MAT[mk]
        gmats.append({"name":name,"pbrMetallicRoughness":{"baseColorFactor":col+[1.0],"metallicFactor":met,"roughnessFactor":rough}})
        ii = add(vid[s].astype(np.uint32).ravel(), 34963, 5125, "SCALAR")
        prims.append({"attributes":{"POSITION":ip,"NORMAL":inn},"indices":ii,"material":len(gmats)-1})
    g = {"asset":{"version":"2.0","generator":"NebulaGraphicLib stl_to_glb (CSA/NASA SLS STL)","copyright":"NASA (Canadian Space Agency 3D print model)"},
         "scene":0,"scenes":[{"nodes":[0]}],"nodes":[{"mesh":0,"name":names[p]}],"meshes":[{"primitives":prims,"name":names[p]}],
         "materials":gmats,"accessors":accs,"bufferViews":views,"buffers":[{"byteLength":len(buf)}]}
    js = json.dumps(g, separators=(',',':')).encode()
    while len(js)%4: js += b' '
    out = struct.pack('<III',0x46546C67,2,12+8+len(js)+8+len(buf)) + struct.pack('<II',len(js),0x4E4F534A) + js + struct.pack('<II',len(buf),0x004E4942) + bytes(buf)
    open(f"{outdir}/{names[p]}.glb","wb").write(out)
    print(names[p], "tris", sel.sum(), "->", len(vid), "verts", nvx, "bytes", len(out), "bbox", np.round(vp.min(0),2), np.round(vp.max(0),2))
