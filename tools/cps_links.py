#!/usr/bin/env python3
# Links CPS2 characters' animations to attack rows by reading the decrypted 68000 code (linear sweep from
# MAME's opcode dump, disassembled to .asm): each call of the character-set routine (d0 = group*2, d1 = anim*2)
# is paired with the latest attack-number write (atck_no) before it in the same routine. Values may depend on
# the move's strength byte; tables read with (pc, dn.w) are looked up in the data dump.
# usage: cps_links.py GAME ASM PROG ATCK_OFS STRENGTH_OFS ENTRY_TBL NCHARS CHARSET_ADDRS... > out.txt
import re, sys, struct, json
game, asmf, progf = sys.argv[1:4]
atck_ofs, str_ofs = int(sys.argv[4], 0), int(sys.argv[5], 0)
entry_tbl, nchars = int(sys.argv[6], 0), int(sys.argv[7])
cs_addrs = {int(x, 0) for x in sys.argv[8:]}
prog = open(progf, 'rb').read()
S = (0, 2, 4)

def w16(a): return struct.unpack('>h', prog[a:a + 2])[0]
entries = [struct.unpack('>I', prog[entry_tbl + 4 * i:entry_tbl + 4 * i + 4])[0] & 0xffffff for i in range(nchars)]
bounds = sorted(set(entries))
def owner(a):
    best = None
    for i, e in enumerate(entries):
        if e <= a and (best is None or e > entries[best]): best = i
    # the last character's range ends at the next higher entry of any kind
    if best is None: return None
    nxt = [b for b in bounds if b > entries[best]]
    if nxt and a >= nxt[0]: return None
    if a - entries[best] > 0x8000: return None
    return [i for i, e in enumerate(entries) if e == entries[best]]

lines = []
for l in open(asmf):
    m = re.match(r'([0-9a-f]{6}): (\S+)\s*(.*)$', l.rstrip())
    if m: lines.append((int(m.group(1), 16), m.group(2), m.group(3).strip()))

def imm(t):
    m = re.match(r'#(-?)\$([0-9a-f]+)$', t)
    if m: return (-1 if m.group(1) else 1) * int(m.group(2), 16)
    m = re.match(r'#(-?\d+)$', t)
    return int(m.group(1)) if m else None

STR = '$%x(a6)' % str_ofs
ATK = '$%x(a6)' % atck_ofs
out = []
regs = {}          # 'd0' -> tuple of values by strength, or None
atk = None; atk_at = 0; since = 0
for addr, mn, ops in lines:
    since += 1
    if mn in ('rts', 'rte') or (mn in ('jmp', 'bra.w', 'bra.b', 'bra.s') and not ops.startswith('(')):
        # end of a straight run; keep the attack write only until the routine ends
        if mn in ('rts', 'rte'): atk = None
        regs = {}
        continue
    o = [x.strip() for x in re.split(r',\s*(?![^()]*\))', ops)] if ops else []
    dst = o[-1] if o else ''
    def val(src):
        v = imm(src)
        if v is not None: return tuple([v] * 3)
        if src == STR: return S
        if re.match(r'd[0-7]$', src): return regs.get(src)
        return None
    if mn in ('jsr', 'jmp', 'bsr.w', 'bsr.b') and o:
        m = re.match(r'\$([0-9a-f]+)(?:\.l|\.w)?$', o[0])
        if m and int(m.group(1), 16) in cs_addrs:
            g, n = regs.get('d0'), regs.get('d1')
            if g and n and len(set(g)) == 1 and since < 400:
                rows = atk if atk and addr - atk_at < 0x200 else None
                pairs = set()
                for i in range(3):
                    if n[i] is None or n[i] % 2: continue
                    pairs.add((g[0] // 2, n[i] // 2, rows[i] if rows else -1))
                own = owner(addr)
                if own is not None:
                    for ch in own:
                        for gg, nn, rr in pairs: out.append((ch, gg, nn, rr, addr))
        if mn.startswith('jsr') or mn.startswith('bsr'): regs.pop('d0', None); regs.pop('d1', None)
        continue
    if not re.match(r'd[0-7]$', dst) and dst != ATK: continue
    if dst == ATK and mn.startswith('move.b'):
        v = val(o[0])
        atk = tuple(x & 0x7f if x is not None else None for x in v) if v else None
        atk_at = addr; since = 0
        continue
    if dst == ATK: continue
    if mn == 'moveq' or mn.startswith('move.') and not mn.startswith('movea'):
        src = o[0]
        m = re.match(r'\$([0-9a-f]+)\(pc, (d[0-7])\.w\)$', src)
        if m:
            base, idx = int(m.group(1), 16), regs.get(m.group(2))
            regs[dst] = tuple(w16(base + i) if i is not None else None for i in idx) if idx else None
        else:
            v = val(src)
            if mn.startswith('move.b') and v and dst in regs and regs[dst] == (0, 0, 0): pass
            regs[dst] = v
    elif mn in ('add.b', 'add.w', 'addi.w', 'addi.b', 'addq.w', 'addq.b', 'addq.l', 'add.l'):
        a, b = val(o[0]), regs.get(dst)
        regs[dst] = tuple(x + y if x is not None and y is not None else None for x, y in zip(a, b)) if a and b else None
    elif mn in ('lsl.w', 'asl.w', 'add.w') and o[0] == '#$1':
        b = regs.get(dst); regs[dst] = tuple(x * 2 if x is not None else None for x in b) if b else None
    elif mn in ('ext.w', 'ext.l', 'tst.b', 'tst.w', 'cmpi.b', 'cmpi.w', 'cmp.b', 'cmp.w'): pass
    else: regs[dst] = None

links = {}
for ch, g, n, r, a in out:
    e = links.setdefault((ch, g, n), set())
    if r >= 0: e.add(r)
json.dump({'%d,%d,%d' % k: sorted(v) for k, v in sorted(links.items())}, sys.stdout)
sys.stderr.write('%s: %d calls, %d animations, %d with rows\n' % (game, len(out), len(links), sum(1 for v in links.values() if v)))
