# static pass over one CPS2 game's code: per routine, animations started, attack rows set, sounds asked for
import pickle,re,sys,json,struct,bisect,collections
cfg=json.loads(sys.argv[1])
ins=pickle.load(open(cfg['ins'],'rb'))
ks=sorted(ins)
ANIM=set(int(x,16) for x in cfg['anim']); SND=set(int(x,16) for x in cfg['snd'])
ROWO=cfg['rowo']
PROG=open(cfg['prog'],'rb').read() if 'prog' in cfg else b''
IDX={int(k,16):v for k,v in cfg.get('idx',{}).items()}; SNDREG=cfg.get('sndreg','d1')
starts=cfg['starts']  # list of [addr, [ids]]
sa=[s[0] for s in starts]
def owner(a):
    i=bisect.bisect_right(sa,a)-1
    return starts[i][1] if i>=0 else []
imm=re.compile(r'^#\$([0-9a-f]+), (d[0-7])$')
res=collections.defaultdict(lambda:{'anims':[],'rows':[],'snds':[]})
seg=None; regs={}; alt={}; last_bcc=False
lo,hi=cfg['lo'],cfg['hi']
out=[]
def flush():
    if seg and seg['anims'] and (seg['rows'] or seg['snds']): out.append(seg)
for a in ks:
    if a<lo or a>=hi: continue
    s,m,o=ins[a]
    if seg is None: seg={'start':a,'anims':[],'rows':[],'snds':[]}; regs={}; alt={}; last_bcc=False
    mm=imm.match(o)
    if m in('moveq','move.w','move.l','move.b') and mm:
        rg=mm.group(2); v=int(mm.group(1),16)
        # a second constant right after a conditional branch: either value can be the one used
        if rg in regs and last_bcc and alt.get(rg) is not None: alt[rg]=alt[rg]+[v]
        else: alt[rg]=[v]
        regs[rg]=v
    elif m in('addi.b','addi.w','addq.b','addq.w') and re.match(r'^#\$([0-9a-f]+), (d[0-7])$',o):
        t2=re.match(r'^#\$([0-9a-f]+), (d[0-7])$',o); rg=t2.group(2)
        if rg not in regs: alt[rg]=[int(t2.group(1),16)+k for k in range(3)]; regs[rg]=alt[rg][0]   # base + strength (0-2)
        else: regs[rg]+=int(t2.group(1),16); alt[rg]=[regs[rg]]
    elif m in('move.w','move.b') and re.match(r'^\$([0-9a-f]+)\(pc, d[0-7]\.w\), (d[0-7])$',o):
        t2=re.match(r'^\$([0-9a-f]+)\(pc, d[0-7]\.w\), (d[0-7])$',o); tb=int(t2.group(1),16); rg=t2.group(2)
        sz=2 if m=='move.w' else 1
        vals=[PROG[tb+sz*k+sz-1] for k in range(0,6,2 if sz==1 else 1)][:3] if tb+8<len(PROG) else []
        if sz==2: vals=[struct.unpack('>H',PROG[tb+2*k:tb+2*k+2])[0] for k in range(3)] if tb+8<len(PROG) else []
        regs.pop(rg,None); alt[rg]=vals or None
    elif m.startswith(('move','lsr','lsl','add','sub','and','or','ext','clr')) and re.search(r', (d[0-7])$',o):
        rg=re.search(r', (d[0-7])$',o).group(1)
        if not (m.startswith(('lsr','lsl','ext')) and rg not in regs): regs.pop(rg,None)
        if m.startswith('move'): alt[rg]=None
    last_bcc = m.startswith('b') and m[:3] in ('beq','bne','bcc','bcs','bpl','bmi','bge','blt','bgt','ble','bhi','bls') or (last_bcc and m in('moveq',))
    tgt=None
    t=re.match(r'^\$([0-9a-f]+)(\.l|\.w)?$',o)
    if t: tgt=int(t.group(1),16)
    if m in('jsr','jmp','bsr.w','bsr.b','bra.w','bra.b') and tgt in ANIM and 'd0' in regs and 'd1' in regs:
        seg['anims'].append((regs['d0']//2,regs['d1']//2))
    if m in('jsr','jmp','bsr.w','bsr.b','bra.w','bra.b') and tgt in SND and SNDREG in regs:
        seg['snds'].append(regs[SNDREG]&0xffff)
    if m in('jsr','jmp','bsr.w','bsr.b','bra.w','bra.b') and tgt in IDX and 'd0' in regs:
        tb,sz=IDX[tgt]; tb=int(tb,16); a2=tb+sz*regs['d0']
        if a2+sz<=len(PROG): seg['snds'].append(struct.unpack('>H',PROG[a2+sz-2:a2+sz])[0])
    r=re.match(r'^(#\$([0-9a-f]+)|(d[0-7])), \$%x\(a6\)$'%ROWO,o)
    if m=='move.b' and r:
        if r.group(2): seg['rows'].append(int(r.group(2),16)&0xff)
        else:
            vs=alt.get(r.group(3)) or ([regs[r.group(3)]] if r.group(3) in regs else [])
            for v in vs: seg['rows'].append(v&0xff)
    if m in('rts','rte','jmp'):
        seg['own']=owner(seg['start']); flush(); seg=None
links=[]
for sg in out:
    for ch in sg['own']:
        links.append({'ch':ch,'anims':sg['anims'],'rows':sorted(set(sg['rows'])),'snds':sg['snds'],'at':hex(sg['start'])})
json.dump(links,open(cfg['out'],'w'))
print(len(out),'routines;',sum(1 for l in links if l['rows']),'with rows;',sum(1 for l in links if l['snds']),'with sounds')
