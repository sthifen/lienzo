# Convierte los datos de PatchTemplate.cs (NXThemes) a C++, igual que hace "NxThemeTool cppgen".
import re, sys
src = open(sys.argv[1], encoding='utf-8-sig').read()
outdir = sys.argv[2]
PARTS = {'PartHome':'home','PartLock':'lock','PartApps':'apps','PartSet':'set','PartNews':'news','PartUser':'user','PartPlayerSelect':'psl'}
src = re.sub(r'/\*.*?\*/', '', src, flags=re.S)
src = re.sub(r'//[^\n]*', '', src)

def cstr(s): return '"' + s.replace('\\','\\\\').replace('"','\\"') + '"'

def split_top(s):
    """Divide por comas de nivel superior."""
    out, depth, cur, q = [], 0, '', False
    i = 0
    while i < len(s):
        c = s[i]
        if c == '"' : q = not q
        if not q:
            if c in '{(': depth += 1
            elif c in '})': depth -= 1
            elif c == ',' and depth == 0:
                out.append(cur.strip()); cur = ''; i += 1; continue
        cur += c; i += 1
    if cur.strip(): out.append(cur.strip())
    return out

def block(s, start):
    """Devuelve el contenido entre llaves que empieza en s[start]=='{'."""
    depth, q = 0, False
    for i in range(start, len(s)):
        c = s[i]
        if c == '"': q = not q
        if q: continue
        if c == '{': depth += 1
        elif c == '}':
            depth -= 1
            if depth == 0: return s[start+1:i], i
    raise Exception('llave sin cerrar')

def value(v):
    v = v.strip()
    m = re.fullmatch(r'@?"(.*)"', v, re.S)
    if m: return cstr(m.group(1))
    if v in ('true','false'): return v
    m = re.fullmatch(r'CommonInfo\.(\w+)', v)
    if m: return cstr(PARTS[m.group(1)])
    m = re.fullmatch(r'new\s+string\s*\[\s*\]\s*\{(.*)\}', v, re.S) or re.fullmatch(r'new\s*\[\s*\]\s*\{(.*)\}', v, re.S)
    if m: return '{' + ', '.join(value(x) for x in split_top(m.group(1))) + '}'
    raise Exception('valor desconocido: ' + v)

# ── PatchTemplates ──
order = ['TemplateName','SzsName','TitleId','FirmName','FnameIdentifier','FnameNotIdentifier','MainLayoutName',
         'MaintextureName','PatchIdentifier','targetPanels','SecondaryTexReplace','NXThemeName','DirectPatchPane',
         'NoRemovePanel','RequiresCodePatch']
i = src.index('public static readonly PatchTemplate[] Templates')
body, _ = block(src, src.index('{', i))
temps = []
for m in re.finditer(r'new\s+PatchTemplate\s*\(\s*\)\s*\{', body):
    inner, _ = block(body, m.end()-1)
    kv = {}
    for item in split_top(inner):
        k, v = item.split('=', 1)
        kv[k.strip()] = value(v)
    temps.append('\t{ ' + ', '.join('.%s = %s' % (k, kv[k]) for k in order if k in kv) + ' }')
hdr = '#include "../Layouts/Patches.hpp"\n#include "../Common.hpp"\n#include <string>\n#include <vector>\n#include <unordered_map>\n\nusing namespace std;\n\n'
open(outdir + '/PatchTemplates.g.cpp', 'w').write(hdr + 'vector<PatchTemplate> Patches::DefaultTemplates = {\n' + ',\n'.join(temps) + '\n};\n')
print(len(temps), 'plantillas')

# ── LayoutFilePatch con PanePatch ──
def vec(v):
    m = re.fullmatch(r'new\s+(Vector2|Vector3)\s*\(([^)]*)\)', v.strip())
    nums = [x.strip() for x in m.group(2).split(',')]
    return m.group(1) + '{ ' + ', '.join((n + '.0f') if '.' not in n else (n + 'f') for n in nums) + ' }'

def usd(v):
    m = re.fullmatch(r'new\s+List<UsdPatch>\s*\(\s*\)\s*\{(.*)\}', v.strip(), re.S)
    items = []
    for u in re.finditer(r'new\s+UsdPatch\s*\(\s*\)\s*\{', m.group(1)):
        inner, _ = block(m.group(1), u.end()-1)
        kv = {}
        for it in split_top(inner):
            k, val = it.split('=', 1)
            kv[k.strip()] = val.strip()
        items.append('UsdPatch{ .PropName = %s, .PropValues = %s, .type = %s }' % (value(kv['PropName']), value(kv['PropValues']), kv['type']))
    return '{ ' + ', '.join(items) + ' }'

pane_order = ['PaneName','Position','Rotation','Scale','Size','Visible','UsdPatches']
patches = {}
for m in re.finditer(r'readonly\s+static\s+LayoutFilePatch\s+(\w+)\s*=\s*new\s+LayoutFilePatch\s*\(\s*\)\s*\{', src):
    name = m.group(1)
    inner, _ = block(src, m.end()-1)
    fname = re.search(r'FileName\s*=\s*"([^"]*)"', inner).group(1)
    ppos = inner.index('Patches')
    pbody, _ = block(inner, inner.index('{', ppos))
    panes = []
    for pm in re.finditer(r'new\s+PanePatch\s*\{', pbody):
        pin, _ = block(pbody, pm.end()-1)
        kv = {}
        for it in split_top(pin):
            k, v = it.split('=', 1)
            k = k.strip(); v = v.strip()
            if k == 'PaneName': kv[k] = value(v)
            elif k in ('Position','Rotation','Scale','Size'): kv[k] = vec(v)
            elif k == 'Visible': kv[k] = v
            elif k == 'UsdPatches': kv[k] = usd(v)
            else: raise Exception('campo de panel desconocido: ' + k)
        panes.append('PanePatch{ ' + ', '.join('.%s = %s' % (k, kv[k]) for k in pane_order if k in kv) + ' }')
    patches[name] = 'LayoutFilePatch{ .FileName = %s, .Patches = {\n\t\t\t%s\n\t\t} }' % (cstr(fname), ',\n\t\t\t'.join(panes))
print(len(patches), 'parches')

# ── TextureReplacement ──
news = re.search(r'newsTextures\s*=\s*new\s*\[\s*\]\s*\{([^}]*)\}', src).group(1)
def trlist(listname):
    i = src.index('List<TextureReplacement> ' + listname)
    body, _ = block(src, src.index('{', i))
    out = []
    for m in re.finditer(r'new\s+TextureReplacement\s*\(', body):
        j = m.end(); depth = 1
        while depth:
            if body[j] == '(': depth += 1
            elif body[j] == ')': depth -= 1
            j += 1
        args = split_top(body[m.end():j-1])
        bntx = '{' + ', '.join(value(x) for x in split_top(news)) + '}' if args[1] == 'newsTextures' else value(args[1])
        fw = 'ConsoleFirmware::' + args[8].split('.')[1] if len(args) > 8 else 'ConsoleFirmware::Invariant'
        out.append('\t\t{ .NxThemeName = %s, .BntxNames = %s, .NewColorFlags = %s, .FileName = %s, .PaneName = %s, .W = %s, .H = %s,\n\t\t  .Patch = %s,\n\t\t  .MinFirmware = %s }'
                   % (value(args[0]), bntx, args[2], value(args[3]), value(args[4]), args[5], args[6], patches[args[7]], fw))
    return out
res = trlist('ResidentMenu'); ent = trlist('Entrance')
print(len(res), 'íconos HOME,', len(ent), 'bloqueo')
txt = hdr + 'unordered_map<string, vector<TextureReplacement>> Patches::textureReplacement::NxNameToList = {\n'
txt += '\t{ "home", {\n' + ',\n'.join(res) + '\n\t} },\n'
txt += '\t{ "lock", {\n' + ',\n'.join(ent) + '\n\t} }\n};\n'
open(outdir + '/TextureReplacement.g.cpp', 'w').write(txt)
