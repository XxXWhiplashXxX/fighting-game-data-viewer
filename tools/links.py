#!/usr/bin/env python3
# Reads the MvC2 decompilation (mod source) and links each character's animations to the
# attack rows the code sets with them, plus row names from plXX_def.h and chain tables.
# Writes a C++ header for the viewer. Usage: links.py SRCROOT OUT.h
import re, sys, os, json

root = sys.argv[1]
inc, src = os.path.join(root, 'include'), os.path.join(root, 'src')

def strip_comments(s):
    return re.sub(r'/\*.*?\*/', lambda m: ' ' * len(m.group(0)) if '\n' not in m.group(0) else '\n' * m.group(0).count('\n'), s, flags=re.S)

def defines(path):
    d, com = {}, {}
    if not os.path.exists(path): return d, com
    for line in open(path, errors='replace'):
        m = re.match(r'\s*#define\s+(\w+)\s+([^/\n]+?)\s*(?:/\*\s*(.*?)\s*\*/)?\s*$', line)
        if m:
            d[m.group(1)] = m.group(2).strip()
            if m.group(3): com[m.group(1)] = m.group(3)
    return d, com

common, common_com = defines(os.path.join(inc, 'pl_def.h'))

def ev(expr, D, L=0):
    e = expr.strip()
    def sub(m):
        w = m.group(0)
        if w == 'L': return w
        for _ in range(5):
            if w in D and D[w] != w: w = D[w]
            elif w in common: w = common[w]
            else: break
        return '(' + w + ')' if w != m.group(0) else w
    for _ in range(4):
        e = re.sub(r'\w+_med\s*\(\s*pl_w\s*\)', '0', e)       # mediums mod helpers: original MvC2 = mediums off
        e = re.sub(r'wolv_level\s*\(\s*pl_w\s*\)', 'L', e)
        e = e.replace('pl_w->atck_level', 'L').replace('pl_w->sw_level', 'L')
        e = re.sub(r'(?<![\w>])[A-Za-z_]\w*', sub, e)
    toks = re.findall(r'0x[0-9a-fA-F]+|\d+|==|!=|<=|>=|<<|>>|&&|\|\||[-+*/&|?:()<>!]|L|\S', e)
    try:
        v, i = cexpr(toks, 0, L)
        return v if i == len(toks) else None
    except Exception: return None

BIN = [('||',), ('&&',), ('|',), ('&',), ('==', '!='), ('<', '>', '<=', '>='), ('<<', '>>'), ('+', '-'), ('*', '/')]
def cexpr(t, i, L):
    c, i = cbin(t, i, L, 0)
    if i < len(t) and t[i] == '?':
        a, i = cexpr(t, i + 1, L)
        assert t[i] == ':'
        b, i = cexpr(t, i + 1, L)
        return (a if c else b), i
    return c, i
def cbin(t, i, L, lvl):
    if lvl == len(BIN): return cun(t, i, L)
    v, i = cbin(t, i, L, lvl + 1)
    while i < len(t) and t[i] in BIN[lvl]:
        op = t[i]; w, i = cbin(t, i + 1, L, lvl + 1)
        v = {'||': lambda: int(bool(v or w)), '&&': lambda: int(bool(v and w)), '|': lambda: v | w, '&': lambda: v & w, '==': lambda: int(v == w), '!=': lambda: int(v != w),
             '<': lambda: int(v < w), '>': lambda: int(v > w), '<=': lambda: int(v <= w), '>=': lambda: int(v >= w), '<<': lambda: v << w, '>>': lambda: v >> w,
             '+': lambda: v + w, '-': lambda: v - w, '*': lambda: v * w, '/': lambda: v // w}[op]()
    return v, i
def cun(t, i, L):
    x = t[i]
    if x == '(':
        v, i = cexpr(t, i + 1, L); assert t[i] == ')'; return v, i + 1
    if x == '-': v, i = cun(t, i + 1, L); return -v, i
    if x == '!': v, i = cun(t, i + 1, L); return int(not v), i
    if x == 'L': return L, i + 1
    return int(x, 0), i + 1

def tern(e):
    m = re.match(r'^(.*?)\?(.*?):(.*)$', e)
    if not m: return e
    return '((%s) if (%s) else (%s))' % (m.group(2), m.group(1), tern(m.group(3)))

def functions(text):
    out = []
    for m in re.finditer(r'\n(?:static\s+)?(?:void|Uint8|int|Sint8|Sint32|Uint32)\s+(\w+)\s*\([^;{]*\)\s*\{', text):
        i = m.end(); depth = 1
        while depth and i < len(text):
            c = text[i]
            if c == '{': depth += 1
            elif c == '}': depth -= 1
            i += 1
        out.append((m.group(1), m.start(), text[m.end():i]))
    return out

result = {}
for t in range(59):
    path = os.path.join(src, 's_pl%02x.c' % t)
    if not os.path.exists(path): continue
    D, com = defines(os.path.join(inc, 'pl%02x_def.h' % t))
    raw = open(path, errors='replace').read()
    text = strip_comments(raw)
    # chain tables: static Sint8 name[4] = { a, b, c, d } ;
    tbls = {m.group(1): [int(x.strip(),0) for x in m.group(2).split(',') if x.strip()] for m in re.finditer(r'static\s+Sint8\s+(\w+)\s*\[4\]\s*=\s*\{([^}]*)\}', text)}
    links, chains = {}, {}
    sib_ats = {}
    for fname, _, body in functions(text):
        FD0 = dict(D)
        for m in re.finditer(r'\b(?:int|Sint\d+|Uint\d+)\s+(\w+)\s*=\s*([^;]+);', body): FD0[m.group(1)] = m.group(2)
        prefix = fname.rsplit('_', 1)[0] if '_' in fname else fname
        for m in re.finditer(r'(?<![\w.>]dm_)(?<!dm_)atck_no\s*=(?!=)\s*([^;]+);', body): sib_ats.setdefault(prefix, []).append(('AT', 0, m.group(1), FD0))
    for fname, _, body in functions(text):
        lines = body.split('\n')
        evs = []
        for ln, l in enumerate(lines):
            for m in re.finditer(r'char_no\.b\.no\s*=\s*([^;]+);', l): evs.append(('CN', ln, m.group(1)))
            for m in re.finditer(r'(?<![\w.>]dm_)(?<!dm_)atck_no\s*=(?!=)\s*([^;]+);', l): evs.append(('AT', ln, m.group(1)))
            for m in re.finditer(r'pl_char_set2?\s*\(\s*pl_w\s*,\s*([^,]+),\s*([^,)]+(?:\([^)]*\))?[^,)]*)', l): evs.append(('CS', ln, (m.group(1).strip(), m.group(2).strip())))
            for m in re.finditer(r'chain_tbl\s*=\s*(\w+)\s*;', l): evs.append(('CT', ln, m.group(1)))
        ats = [e for e in evs if e[0] == 'AT']; cns = [e for e in evs if e[0] == 'CN']; css = [e for e in evs if e[0] == 'CS']
        # local variables (int lv = ... ;) folded into the defines for this function
        FD = dict(D)
        for m in re.finditer(r'\b(?:int|Sint\d+|Uint\d+)\s+(\w+)\s*=\s*([^;]+);', body): FD[m.group(1)] = m.group(2)
        prefix = fname.rsplit('_', 1)[0] if '_' in fname else fname
        def cands(ln):
            near = [a for a in ats if abs(a[1] - ln) <= 4]
            if near: return [min(near, key=lambda a: abs(a[1] - ln))]
            before = [a for a in ats if a[1] <= ln]
            if before: return before[-1:]
            if ats: return ats[:1]
            sib = sib_ats.get(prefix, [])
            return sib if len(set(x[2] for x in sib)) <= 2 else []
        def pairs_for(anim_expr, ln):
            out = []
            for L in (0, 1):
                a = ev(anim_expr, FD, L)
                if a is None: continue
                rs = set()
                for at in cands(ln):
                    v = ev(at[2], at[3] if len(at) > 3 else FD, L)
                    if v is not None: rs.add(v & 0x7f)
                out.append((a, rs))
            return out
        for kind, ln, (g, n) in css:
            grp = ev(g, FD)
            if grp is None: continue
            pairs = []
            if 'char_no.b.no' in n:
                for c in cns: pairs += pairs_for(c[2], c[1])
            else: pairs = pairs_for(n, ln)
            for a, rs in pairs:
                k = (grp, a)
                e = links.setdefault(k, {'rows': set(), 'funcs': []})
                e['rows'] |= rs
                if fname not in e['funcs']: e['funcs'].append(fname)
        for kind, ln, name in [e for e in evs if e[0] == 'CT']:
            if name not in tbls: continue
            at = None
            for a in ats:
                if a[1] <= ln: at = a
            if at:
                v = ev(at[2], D)
                if v is not None: chains.setdefault(v & 0x7f, tbls[name])
    rownames = {}
    for k, v in D.items():
        if re.match(r'pl%02x_at_' % t, k):
            r = ev(v, D)
            if r is not None and k in com: rownames.setdefault(r, com[k])
    for k, v in common.items():
        if k.startswith('ATCK_') and k not in ('ATCK_H', 'ATCK_NO_MASK', 'ATCK_DIR'):
            r = ev(v, {})
            if r is not None and r < 0x12: rownames.setdefault(r, k[5:].replace('_', ' ').title().replace('Lp', 'LP').replace('Mp', 'MP').replace('Hp', 'HP').replace('Lk', 'LK').replace('Mk', 'MK').replace('Hk', 'HK'))
    result[t] = {'links': links, 'chains': chains, 'rownames': rownames}

def cstr(s): return '"' + s.replace('\\', '\\\\').replace('"', '\\"') + '"'
o = ['// generated by links.py from the MvC2 decompilation (mvc2-mediums-mod src/s_plXX.c, include/plXX_def.h)',
     '#pragma once', 'namespace mvc2lk {',
     'struct Link { int ch, group, anim; const char *rows; const char *funcs; };',
     'struct RowName { int ch, row; const char *name; };',
     'struct Chain { int ch, row; int lp, hp, lk, hk; };']
L, R, C = [], [], []
nl = 0
for t, r in sorted(result.items()):
    for (g, a), e in sorted(r['links'].items()):
        L.append('{%d,%d,%d,%s,%s}' % (t, g, a, cstr(','.join('%d' % x for x in sorted(e['rows']))), cstr(' '.join(e['funcs']))))
    for row, n in sorted(r['rownames'].items()): R.append('{%d,%d,%s}' % (t, row, cstr(n)))
    for row, c in sorted(r['chains'].items()): C.append('{%d,%d,%d,%d,%d,%d}' % (t, row, *c))
o.append('static const Link links[] = {\n' + ',\n'.join(L) + '\n};')
o.append('static const RowName row_names[] = {\n' + ',\n'.join(R) + '\n};')
o.append('static const Chain chains[] = {\n' + ',\n'.join(C) + '\n};')
o.append('}')
open(sys.argv[2], 'w').write('\n'.join(o) + '\n')
print('links', len(L), 'row names', len(R), 'chains', len(C))
c = result[0x1b]
for (g, a), e in sorted(c['links'].items()): print('chun', g, a, sorted(e['rows']), e['funcs'][:3])
print(c['chains'])
