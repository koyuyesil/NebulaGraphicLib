# NebulaGraphicLib bağımlılık analizi: #include grafiği → modül grafiği, döngüler, katman ihlalleri, dış bağımlılıklar.
# Kullanım: python bagimlilik_analizi.py <proje/src klasörü> <çıktı klasörü>
import os, re, sys, json, collections

src = os.path.abspath(sys.argv[1] if len(sys.argv) > 1 else '../../NebulaGraphicLib/src')
out = os.path.abspath(sys.argv[2] if len(sys.argv) > 2 else '.')
INC = re.compile(r'^\s*#\s*include\s*([<"])([^>"]+)[>"]', re.M)

files = {}
for root, _, names in os.walk(src):
    for n in names:
        if n.endswith(('.cpp', '.h', '.hpp')):
            p = os.path.join(root, n)
            files[os.path.relpath(p, src).replace('\\', '/')] = open(p, encoding='utf-8', errors='replace').read()

def module_of(rel):
    parts = rel.split('/')
    if parts[0] == 'Engine':
        if parts[1] == 'Graphics' and len(parts) > 3: return 'Engine/Graphics/' + parts[2]
        return 'Engine/' + parts[1] if len(parts) > 2 else 'Engine'
    if parts[0] == 'Game.Runtime':
        return 'Game.Runtime/' + parts[1] if len(parts) > 2 else 'Game.Runtime (kök)'
    return parts[0]

# Dış bağımlılık sınıflandırması
EXTERNAL = [
    ('Win32 API', re.compile(r'^(windows|windowsx|shellapi|shlobj|commdlg|dbghelp|shobjidl|wrl.*|objbase|dwmapi)\.h$', re.I)),
    ('Direct3D 11 / DXGI / HLSL derleyici', re.compile(r'^(d3d11.*|dxgi.*|d3dcompiler)\.h$', re.I)),
    ('OpenGL (glad, WGL)', re.compile(r'^(glad/.*|GL/.*|KHR/.*|wglext\.h)$')),
    ('Dear ImGui', re.compile(r'^(imgui.*|backends/imgui.*)\.h$')),
    ('ImGuizmo', re.compile(r'^ImGuizmo\.h$')),
    ('cgltf', re.compile(r'^cgltf.*\.h$')),
    ('stb_image', re.compile(r'^stb_.*\.h$')),
]
STD = re.compile(r'^[a-z_0-9]+$|^c[a-z]+$')

mod_files = collections.defaultdict(list)
mod_lines = collections.Counter()
edges = collections.defaultdict(set)          # modül → modül
edge_files = collections.defaultdict(set)
external = collections.defaultdict(set)       # dış kütüphane → modüller
unresolved = []
std_headers = collections.Counter()

for rel, text in files.items():
    m = module_of(rel)
    mod_files[m].append(rel)
    mod_lines[m] += text.count('\n') + 1
    for kind, name in INC.findall(text):
        target = None
        if kind == '"':
            cand = os.path.normpath(os.path.join(os.path.dirname(rel), name)).replace('\\', '/')
            if cand in files: target = cand
            elif name in files: target = name
        if target:
            tm = module_of(target)
            if tm != m:
                edges[m].add(tm)
                edge_files[(m, tm)].add(rel)
            continue
        base = name.split('/')[-1] if not name.startswith(('glad/', 'GL/', 'KHR/')) else name
        for label, rx in EXTERNAL:
            if rx.match(base) or rx.match(name):
                external[label].add(m)
                break
        else:
            if STD.match(name): std_headers[name] += 1
            elif name == 'NebulaScript.h': external['Betik SDK (include/NebulaScript.h)'].add(m)
            else: unresolved.append((rel, name))

# Döngüler: Tarjan'ın güçlü bağlı bileşenleri
index, low, stack, on, sccs, counter = {}, {}, [], set(), [], [0]
def strong(v):
    index[v] = low[v] = counter[0]; counter[0] += 1
    stack.append(v); on.add(v)
    for w in edges.get(v, ()):
        if w not in index: strong(w); low[v] = min(low[v], low[w])
        elif w in on: low[v] = min(low[v], index[w])
    if low[v] == index[v]:
        comp = []
        while True:
            w = stack.pop(); on.discard(w); comp.append(w)
            if w == v: break
        if len(comp) > 1: sccs.append(sorted(comp))
sys.setrecursionlimit(10000)
for v in list(mod_files):
    if v not in index: strong(v)

# Katman kuralı: Engine/* hiçbir zaman Game.Runtime/*'a bağlanmamalı.
violations = [(a, b, sorted(edge_files[(a, b)])) for a in edges for b in edges[a] if a.startswith('Engine') and b.startswith('Game.Runtime')]

# Katman derinliği (döngüsüzse): yaprak = 0
depth = {}
def d(v, seen=()):
    if v in depth: return depth[v]
    if v in seen: return 0
    depth[v] = 1 + max((d(w, seen + (v,)) for w in edges.get(v, ())), default=-1)
    return depth[v]
for v in mod_files: d(v)

result = {
    'kaynak': src, 'dosya_sayisi': len(files), 'satir_toplam': sum(mod_lines.values()),
    'moduller': {m: {'dosya': len(mod_files[m]), 'satir': mod_lines[m], 'katman': depth[m], 'bagimli_oldugu': sorted(edges.get(m, ())),
                     'dis': sorted(k for k, v in external.items() if m in v)} for m in sorted(mod_files)},
    'donguler': sccs, 'katman_ihlalleri': violations,
    'dis_bagimliliklar': {k: sorted(v) for k, v in external.items()},
    'cozulemeyen_include': unresolved, 'std_basliklari': dict(std_headers.most_common()),
}
os.makedirs(out, exist_ok=True)
json.dump(result, open(os.path.join(out, 'bagimlilik.json'), 'w', encoding='utf-8'), ensure_ascii=False, indent=1)

# Mermaid grafiği
def nid(m): return re.sub(r'[^A-Za-z0-9]', '_', m)
lines = ['graph TD']
for m in sorted(mod_files): lines.append(f'  {nid(m)}["{m}<br/>{mod_lines[m]} satır"]')
for a in sorted(edges):
    for b in sorted(edges[a]):
        style = ' -.->|İHLAL| ' if (a, b, sorted(edge_files[(a, b)])) in violations else ' --> '
        lines.append(f'  {nid(a)}{style}{nid(b)}')
open(os.path.join(out, 'moduller.mmd'), 'w', encoding='utf-8').write('\n'.join(lines) + '\n')

# Konsol özeti
print(f'{len(files)} dosya, {result["satir_toplam"]} satır, {len(mod_files)} modül')
for m in sorted(mod_files, key=lambda m: (depth[m], m)):
    print(f'  [katman {depth[m]}] {m:34s} {mod_lines[m]:6d} satır  → {", ".join(sorted(edges.get(m, ()))) or "-"}')
print('Döngüler:', sccs or 'yok')
print('Katman ihlalleri (Engine → Game.Runtime):')
for a, b, f in violations: print(f'  {a} → {b}: {", ".join(f)}')
print('Dış bağımlılıklar:')
for k, v in sorted(external.items()): print(f'  {k}: {", ".join(sorted(v))}')
if unresolved: print('Çözülemeyen include:', unresolved[:20])
